/* [acct2-bro] 2026-11-29 xplat/subhost/subhost.c: the host of the sub-process system (owner 04:05: "a sub-process
 * system so we don't have to re-load the windows on level change"; 04:07: "every title should adhere to this").
 *
 *   subhost [--title TEXT] [--width W] [--height H] [--fullscreen] [--background] [--log FILE] -- PROGRAM ARGS...
 *
 * Owns one top-level window for the whole session and runs the game in it as a child process: the game's own window
 * goes inside this one (xplat/subhost/subhost_child.h: X11 reparenting, a Win32 child window), so when the game
 * restarts itself (a level, the campaign <-> multiplayer switch) the window the player sees stays: its place, its
 * size, fullscreen, the taskbar entry and the focus. Nothing is copied per frame: the game presents into its own
 * window as before. Between two programs the window shows black.
 *
 * The child gets SUBHOST_WINDOW (this window: X11 window number or HWND, decimal) and its channel (Linux: SUBHOST_FD,
 * one end of a socket pair; Windows: SUBHOST_PIPE="IN,OUT", two inherited pipe handles). It sends lines:
 *   embed ID          its window is inside ours (we keep it sized to ours and give it the focus)
 *   spawn N\n<N bytes> the next program: entries "E" KEY=VALUE "\0" (environment additions; a bare KEY removes it)
 *                     and "A" ARG "\0" (the first A is the program's path), started here once this child has ended
 *   fullscreen 0|1    our window fullscreen or not
 * and gets "close\n" when our window is closed (the game then saves and ends; after 10 s it is ended).
 * Ends with the last child's exit code. Log lines (stderr, and --log FILE) carry times in ms since the host started,
 * so the gap between two programs can be read off. */
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <io.h>
#else
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
extern char **environ;
#endif

static FILE *g_log = NULL;
static const char *g_log_path = NULL; /* Windows: the children's output goes here when the host has none */
static Uint64 g_t0 = 0;

static void say(const char *fmt, ...) {
  char text[1024];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(text, sizeof text, fmt, ap);
  va_end(ap);
  const double ms = (double)(SDL_GetTicksNS() - g_t0) / 1e6;
  fprintf(stderr, "subhost %9.1f ms: %s\n", ms, text);
  if (g_log) {
    fprintf(g_log, "subhost %9.1f ms: %s\n", ms, text);
    fflush(g_log);
  }
}

/* ---- the program to start: argv and environment additions ---- */
typedef struct {
  int argc, n_env;
  char **argv, **env;
} Program;

static void program_free(Program *p) {
  for (int i = 0; i < p->argc; ++i) free(p->argv[i]);
  for (int i = 0; i < p->n_env; ++i) free(p->env[i]);
  free(p->argv);
  free(p->env);
  memset(p, 0, sizeof *p);
}

static int program_add(char ***list, int *n, const char *s) {
  char **grown = (char **)realloc(*list, sizeof(char *) * (size_t)(*n + 2));
  if (!grown) return -1;
  *list = grown;
  grown[*n] = SDL_strdup(s);
  grown[*n + 1] = NULL;
  return grown[(*n)++] ? 0 : -1;
}

/* "E" KEY=VALUE "\0" and "A" ARG "\0" entries */
static int program_parse(Program *p, const char *data, size_t size) {
  memset(p, 0, sizeof *p);
  size_t i = 0;
  while (i < size) {
    const char kind = data[i++];
    const char *s = data + i;
    const char *end = (const char *)memchr(s, 0, size - i);
    if (!end) return -1;
    if (kind == 'A' ? program_add(&p->argv, &p->argc, s) : kind == 'E' ? program_add(&p->env, &p->n_env, s) : -1)
      return -1;
    i = (size_t)(end - data) + 1;
  }
  return p->argc > 0 ? 0 : -1;
}

/* ---- the child ---- */
typedef struct {
  int running;
  uint64_t window; /* its embedded window (X11 window number or HWND), 0 until it says */
#if defined(_WIN32)
  HANDLE process, rd, wr; /* rd: what it sends; wr: what we send */
#else
  pid_t pid;
  int fd;
#endif
  char line[256];
  size_t line_len;
  size_t spawn_left; /* bytes of a spawn message still to come */
  char *spawn_data;
  size_t spawn_size, spawn_got;
} Child;

static Program g_next;   /* the program to start when the child ends */
static int g_have_next = 0;
static uint64_t g_host_window = 0;
static SDL_Window *g_window = NULL;

#if !defined(_WIN32)
typedef int (*x_resize_t)(void *, unsigned long, unsigned int, unsigned int);
typedef int (*x_focus_t)(void *, unsigned long, int, unsigned long);
typedef int (*x_flush_t)(void *);
typedef int (*x_background_t)(void *, unsigned long, unsigned long);
typedef int (*x_clear_t)(void *, unsigned long);
typedef unsigned long (*x_atom_t)(void *, const char *, int);
typedef int (*x_prop_t)(void *, unsigned long, unsigned long, unsigned long, int, int, const unsigned char *, int);
static x_atom_t x_atom;
static x_prop_t x_prop;
static x_resize_t x_resize;
static x_focus_t x_focus;
static x_flush_t x_flush;
static x_background_t x_background;
static x_clear_t x_clear;
static void *g_display = NULL;

static void x11_load(void) {
  void *x11 = dlopen("libX11.so.6", RTLD_NOW | RTLD_NOLOAD);
  if (!x11) x11 = dlopen("libX11.so.6", RTLD_NOW);
  if (!x11) return;
  x_resize = (x_resize_t)dlsym(x11, "XResizeWindow");
  x_focus = (x_focus_t)dlsym(x11, "XSetInputFocus");
  x_flush = (x_flush_t)dlsym(x11, "XFlush");
  x_background = (x_background_t)dlsym(x11, "XSetWindowBackground");
  x_clear = (x_clear_t)dlsym(x11, "XClearWindow");
  x_atom = (x_atom_t)dlsym(x11, "XInternAtom");
  x_prop = (x_prop_t)dlsym(x11, "XChangeProperty");
}
#endif

static void child_fit(const Child *c) {
  if (!c->running || !c->window) return;
  int w = 0, h = 0;
  SDL_GetWindowSizeInPixels(g_window, &w, &h);
  if (w <= 0 || h <= 0) return;
#if defined(_WIN32)
  SetWindowPos((HWND)(uintptr_t)c->window, NULL, 0, 0, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
#else
  if (g_display && x_resize && x_flush) {
    x_resize(g_display, (unsigned long)c->window, (unsigned)w, (unsigned)h);
    x_flush(g_display);
  }
#endif
}

/* The keyboard to the program's window, while the host's window has the focus (it keeps it while a window inside it
 * has the keyboard: the focus moved to an inferior). */
static void child_focus(const Child *c) {
  if (!c->running || !c->window || !(SDL_GetWindowFlags(g_window) & SDL_WINDOW_INPUT_FOCUS)) return;
#if defined(_WIN32)
  SetFocus((HWND)(uintptr_t)c->window);
#else
  if (g_display && x_focus && x_flush) {
    x_focus(g_display, (unsigned long)c->window, 2 /* RevertToParent */, 0 /* CurrentTime */);
    x_flush(g_display);
  }
#endif
}

static void child_send(Child *c, const char *text) {
  if (!c->running) return;
  const size_t n = strlen(text);
#if defined(_WIN32)
  DWORD done = 0;
  WriteFile(c->wr, text, (DWORD)n, &done, NULL);
#else
  if (send(c->fd, text, n, MSG_NOSIGNAL | MSG_DONTWAIT) < 0) say("couldn't tell the program '%s'", text);
#endif
}

static void child_message(Child *c, const char *line) {
  unsigned long long id = 0;
  size_t n = 0;
  int on = 0;
  if (sscanf(line, "embed %llu", &id) == 1) {
    c->window = id;
    say("the program's window %llu is inside the host's window", id);
    child_fit(c);
    child_focus(c);
  } else if (sscanf(line, "spawn %zu", &n) == 1 && n > 0 && n < (1u << 20)) {
    free(c->spawn_data);
    c->spawn_data = (char *)malloc(n);
    c->spawn_size = n;
    c->spawn_got = 0;
    c->spawn_left = c->spawn_data ? n : 0;
  } else if (sscanf(line, "fullscreen %d", &on) == 1) {
    say("fullscreen %s (asked by the program)", on ? "on" : "off");
    SDL_SetWindowFullscreen(g_window, on != 0);
  } else {
    say("unknown line from the program: %.60s", line);
  }
}

static void child_take(Child *c, const char *buf, size_t n) {
  for (size_t i = 0; i < n; ++i) {
    if (c->spawn_left) {
      c->spawn_data[c->spawn_got++] = buf[i];
      if (--c->spawn_left == 0) {
        if (g_have_next) program_free(&g_next);
        g_have_next = program_parse(&g_next, c->spawn_data, c->spawn_size) == 0;
        say(g_have_next ? "next program: %s (%d arguments), when this one ends" : "a spawn line that didn't parse",
            g_have_next ? g_next.argv[0] : "", g_have_next ? g_next.argc - 1 : 0);
        free(c->spawn_data);
        c->spawn_data = NULL;
      }
      continue;
    }
    if (buf[i] == '\n') {
      c->line[c->line_len] = 0;
      child_message(c, c->line);
      c->line_len = 0;
    } else if (c->line_len + 1 < sizeof c->line) {
      c->line[c->line_len++] = buf[i];
    }
  }
}

static void child_read(Child *c) {
  if (!c->running) return;
  char buf[4096];
  for (;;) {
#if defined(_WIN32)
    DWORD avail = 0, got = 0;
    if (!PeekNamedPipe(c->rd, NULL, 0, NULL, &avail, NULL) || !avail) return;
    if (!ReadFile(c->rd, buf, avail < sizeof buf ? avail : (DWORD)sizeof buf, &got, NULL) || !got) return;
    child_take(c, buf, got);
#else
    const ssize_t got = recv(c->fd, buf, sizeof buf, MSG_DONTWAIT);
    if (got <= 0) return;
    child_take(c, buf, (size_t)got);
#endif
  }
}

#if defined(_WIN32)
/* One argument quoted the way CommandLineToArgvW reads it back (UTF-16). */
static void quote_append(wchar_t **cmd, size_t *len, size_t *cap, const wchar_t *arg) {
  size_t need = *len + wcslen(arg) * 2 + 4;
  if (need > *cap) {
    *cap = need * 2;
    *cmd = (wchar_t *)realloc(*cmd, *cap * sizeof(wchar_t));
  }
  wchar_t *out = *cmd + *len;
  if (*len) *out++ = L' ';
  const int plain = *arg && !wcspbrk(arg, L" \t\"");
  if (plain) {
    wcscpy(out, arg);
    *len = (size_t)(out - *cmd) + wcslen(arg);
    return;
  }
  *out++ = L'"';
  size_t slashes = 0;
  for (const wchar_t *p = arg; *p; ++p) {
    if (*p == L'\\') {
      ++slashes;
      continue;
    }
    for (size_t k = 0; k < (*p == L'"' ? slashes * 2 + 1 : slashes); ++k) *out++ = L'\\';
    slashes = 0;
    *out++ = *p;
  }
  for (size_t k = 0; k < slashes * 2; ++k) *out++ = L'\\';
  *out++ = L'"';
  *out = 0;
  *len = (size_t)(out - *cmd);
}

static wchar_t *wide(const char *s) {
  const int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
  wchar_t *w = (wchar_t *)malloc(sizeof(wchar_t) * (size_t)(n > 0 ? n : 1));
  if (w) MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n > 0 ? n : 1);
  return w;
}
#endif

static int child_start(Child *c, const Program *p) {
  memset(c, 0, sizeof *c);
  char window_env[64];
  snprintf(window_env, sizeof window_env, "%llu", (unsigned long long)g_host_window);
#if defined(_WIN32)
  SECURITY_ATTRIBUTES sa = {sizeof sa, NULL, TRUE};
  HANDLE to_child_rd, to_child_wr, from_child_rd, from_child_wr;
  if (!CreatePipe(&to_child_rd, &to_child_wr, &sa, 0)) return -1;
  if (!CreatePipe(&from_child_rd, &from_child_wr, &sa, 0)) return -1;
  SetHandleInformation(to_child_wr, HANDLE_FLAG_INHERIT, 0);
  SetHandleInformation(from_child_rd, HANDLE_FLAG_INHERIT, 0);
  char pipe_env[96];
  snprintf(pipe_env, sizeof pipe_env, "%llu,%llu", (unsigned long long)(uintptr_t)to_child_rd,
           (unsigned long long)(uintptr_t)from_child_wr);
  SetEnvironmentVariableA("SUBHOST_WINDOW", window_env);
  SetEnvironmentVariableA("SUBHOST_PIPE", pipe_env);
  for (int i = 0; i < p->n_env; ++i) {
    char *kv = SDL_strdup(p->env[i]);
    char *eq = kv ? strchr(kv, '=') : NULL;
    if (eq) *eq = 0;
    if (kv) {
      wchar_t *k = wide(kv), *v = eq ? wide(eq + 1) : NULL;
      SetEnvironmentVariableW(k, v); /* a bare KEY: removed */
      free(k);
      free(v);
    }
    SDL_free(kv);
  }
  wchar_t *cmd = NULL;
  size_t len = 0, cap = 0;
  for (int i = 0; i < p->argc; ++i) {
    wchar_t *a = wide(p->argv[i]);
    quote_append(&cmd, &len, &cap, a);
    free(a);
  }
  wchar_t *exe = wide(p->argv[0]);
  /* [win-builds] 2026-11-30 the child's stdin/stdout/stderr. PROC_THREAD_ATTRIBUTE_HANDLE_LIST lets only the listed
   * handles be inherited, so without STARTF_USESTDHANDLES and these in the list the game's output went nowhere on
   * Windows. The child gets inheritable copies of the host's own std handles; where the host has none (a GUI program
   * started from Explorer), its stdout/stderr go to --log FILE, opened for appending so host and child lines don't
   * overwrite each other. */
  HANDLE inherit[5] = {to_child_rd, from_child_wr, NULL, NULL, NULL};
  int n_inherit = 2;
  HANDLE std_h[3] = {NULL, NULL, NULL};
  HANDLE log_h = INVALID_HANDLE_VALUE;
  static const DWORD which[3] = {STD_INPUT_HANDLE, STD_OUTPUT_HANDLE, STD_ERROR_HANDLE};
  for (int i = 0; i < 3; ++i) {
    HANDLE h = GetStdHandle(which[i]);
    if (h != NULL && h != INVALID_HANDLE_VALUE &&
        DuplicateHandle(GetCurrentProcess(), h, GetCurrentProcess(), &std_h[i], 0, TRUE, DUPLICATE_SAME_ACCESS)) {
      inherit[n_inherit++] = std_h[i];
      continue;
    }
    std_h[i] = NULL;
    if (i == 0 || !g_log_path) continue;
    if (log_h == INVALID_HANDLE_VALUE) {
      wchar_t *wpath = wide(g_log_path);
      if (wpath)
        log_h = CreateFileW(wpath, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, &sa,
                            OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
      free(wpath);
      if (log_h == INVALID_HANDLE_VALUE) continue;
      inherit[n_inherit++] = log_h;
    }
    std_h[i] = log_h;
  }
  SIZE_T attr_size = 0;
  InitializeProcThreadAttributeList(NULL, 1, 0, &attr_size);
  LPPROC_THREAD_ATTRIBUTE_LIST attrs = (LPPROC_THREAD_ATTRIBUTE_LIST)malloc(attr_size);
  STARTUPINFOEXW si;
  memset(&si, 0, sizeof si);
  si.StartupInfo.cb = sizeof si;
  int ok = attrs && InitializeProcThreadAttributeList(attrs, 1, 0, &attr_size) &&
           UpdateProcThreadAttribute(attrs, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherit,
                                     sizeof(HANDLE) * (size_t)n_inherit, NULL, NULL);
  si.lpAttributeList = attrs;
  si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
  si.StartupInfo.hStdInput = std_h[0];
  si.StartupInfo.hStdOutput = std_h[1];
  si.StartupInfo.hStdError = std_h[2];
  PROCESS_INFORMATION pi;
  memset(&pi, 0, sizeof pi);
  ok = ok && CreateProcessW(exe, cmd, NULL, NULL, TRUE, EXTENDED_STARTUPINFO_PRESENT, NULL, NULL, &si.StartupInfo,
                            &pi);
  if (attrs) {
    DeleteProcThreadAttributeList(attrs);
    free(attrs);
  }
  free(cmd);
  free(exe);
  CloseHandle(to_child_rd);
  CloseHandle(from_child_wr);
  for (int i = 2; i < n_inherit; ++i) CloseHandle(inherit[i]); /* the child has its own copies now */
  if (!ok) {
    CloseHandle(to_child_wr);
    CloseHandle(from_child_rd);
    return -1;
  }
  CloseHandle(pi.hThread);
  c->process = pi.hProcess;
  c->rd = from_child_rd;
  c->wr = to_child_wr;
#else
  int pair[2];
  if (socketpair(AF_UNIX, SOCK_STREAM, 0, pair) != 0) return -1;
  fcntl(pair[0], F_SETFD, FD_CLOEXEC); /* ours; the child's end is inherited (closed here right after the start) */
  char fd_env[32];
  snprintf(fd_env, sizeof fd_env, "%d", pair[1]);
  /* the environment: ours, without old SUBHOST_ lines and the program's own keys, then theirs and ours */
  int n = 0;
  while (environ[n]) ++n;
  char **envp = (char **)calloc((size_t)(n + p->n_env + 4), sizeof(char *));
  if (!envp) return -1;
  int k = 0;
  for (int i = 0; i < n; ++i) {
    if (!strncmp(environ[i], "SUBHOST_", 8)) continue;
    int replaced = 0;
    for (int j = 0; j < p->n_env && !replaced; ++j) {
      const char *eq = strchr(p->env[j], '=');
      const size_t kl = eq ? (size_t)(eq - p->env[j]) : strlen(p->env[j]);
      replaced = !strncmp(environ[i], p->env[j], kl) && environ[i][kl] == '=';
    }
    if (!replaced) envp[k++] = environ[i];
  }
  for (int j = 0; j < p->n_env; ++j)
    if (strchr(p->env[j], '=')) envp[k++] = p->env[j]; /* a bare KEY only removes it */
  /* the game's window on X11 too (a Wayland window can't be put inside another program's), unless set already */
  static char x11_kv[] = "SDL_VIDEO_DRIVER=x11";
  if (!getenv("SDL_VIDEO_DRIVER")) envp[k++] = x11_kv;
  char window_kv[96], fd_kv[64];
  snprintf(window_kv, sizeof window_kv, "SUBHOST_WINDOW=%s", window_env);
  snprintf(fd_kv, sizeof fd_kv, "SUBHOST_FD=%s", fd_env);
  envp[k++] = window_kv;
  envp[k++] = fd_kv;
  envp[k] = NULL;
  pid_t pid = 0;
  const int rc = posix_spawn(&pid, p->argv[0], NULL, NULL, p->argv, envp);
  free(envp);
  close(pair[1]);
  if (rc != 0) {
    close(pair[0]);
    errno = rc;
    return -1;
  }
  c->pid = pid;
  c->fd = pair[0];
#endif
  c->running = 1;
  return 0;
}

/* 1 once the child has ended (*code: its exit code) */
static int child_ended(Child *c, int *code) {
  if (!c->running) return 1;
#if defined(_WIN32)
  if (WaitForSingleObject(c->process, 0) != WAIT_OBJECT_0) return 0;
  child_read(c); /* a spawn line sent just before it ended */
  DWORD ec = 0;
  GetExitCodeProcess(c->process, &ec);
  *code = (int)ec;
  CloseHandle(c->process);
  CloseHandle(c->rd);
  CloseHandle(c->wr);
#else
  int status = 0;
  const pid_t r = waitpid(c->pid, &status, WNOHANG);
  if (r == 0 || (r < 0 && errno == EINTR)) return 0;
  child_read(c); /* a spawn line sent just before it ended */
  *code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + (WIFSIGNALED(status) ? WTERMSIG(status) : 0);
  close(c->fd);
#endif
  c->running = 0;
  c->window = 0;
  return 1;
}

static void child_kill(Child *c) {
  if (!c->running) return;
#if defined(_WIN32)
  TerminateProcess(c->process, 1);
#else
  kill(c->pid, SIGKILL);
#endif
}

#if !defined(_WIN32)
static volatile sig_atomic_t g_term = 0;
static void on_term(int sig) {
  (void)sig;
  g_term = 1;
}
#endif

int main(int argc, char **argv) {
  g_t0 = SDL_GetTicksNS();
  const char *title = "Game";
  int width = 1280, height = 720, fullscreen = 0, background = 0, i = 1;
  for (; i < argc; ++i) {
    if (!strcmp(argv[i], "--")) {
      ++i;
      break;
    }
    if (!strcmp(argv[i], "--title") && i + 1 < argc) title = argv[++i];
    else if (!strcmp(argv[i], "--width") && i + 1 < argc) width = atoi(argv[++i]);
    else if (!strcmp(argv[i], "--height") && i + 1 < argc) height = atoi(argv[++i]);
    else if (!strcmp(argv[i], "--fullscreen")) fullscreen = 1;
    else if (!strcmp(argv[i], "--background")) background = 1; /* opens behind the window in use, without its focus */
    else if (!strcmp(argv[i], "--log") && i + 1 < argc) { g_log_path = argv[++i]; g_log = fopen(g_log_path, "a"); }
    else {
      fprintf(stderr, "subhost: unknown option %s\nsubhost [--title T] [--width W] [--height H] [--fullscreen] "
                      "[--background] [--log FILE] -- PROGRAM ARGS...\n", argv[i]);
      return 2;
    }
  }
  if (i >= argc) {
    fprintf(stderr, "subhost: no program given (after --)\n");
    return 2;
  }
#if !defined(_WIN32)
  signal(SIGTERM, on_term);
  signal(SIGINT, on_term);
  signal(SIGPIPE, SIG_IGN);
  /* X11 for the games' windows (reparenting needs both sides on the same server; Wayland can't) */
  if (!getenv("SDL_VIDEO_DRIVER")) SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "x11");
#endif
  if (!SDL_Init(SDL_INIT_VIDEO)) {
    say("SDL_Init failed: %s", SDL_GetError());
    return 1;
  }
  g_window = SDL_CreateWindow(title, width > 0 ? width : 1280, height > 0 ? height : 720,
                              SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIDDEN | (fullscreen ? SDL_WINDOW_FULLSCREEN : 0));
  if (!g_window) {
    say("SDL_CreateWindow failed: %s", SDL_GetError());
    return 1;
  }
  const SDL_PropertiesID props = SDL_GetWindowProperties(g_window);
#if defined(_WIN32)
  HWND hwnd = (HWND)SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL);
  g_host_window = (uint64_t)(uintptr_t)hwnd;
  if (hwnd) {
    SetClassLongPtrW(hwnd, GCLP_HBRBACKGROUND, (LONG_PTR)GetStockObject(BLACK_BRUSH));
    SetWindowLongPtrW(hwnd, GWL_STYLE, GetWindowLongPtrW(hwnd, GWL_STYLE) | WS_CLIPCHILDREN);
  }
#else
  x11_load();
  g_display = SDL_GetPointerProperty(props, SDL_PROP_WINDOW_X11_DISPLAY_POINTER, NULL);
  g_host_window = (uint64_t)SDL_GetNumberProperty(props, SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0);
  if (g_display && x_background && x_clear && x_flush) {
    x_background(g_display, (unsigned long)g_host_window, 0); /* black on the usual visuals */
    x_clear(g_display, (unsigned long)g_host_window);
    x_flush(g_display);
  }
  if (background && g_display && x_atom && x_prop && x_flush) {
    /* EWMH: a user time of 0 before the window is mapped asks the window manager not to focus it */
    const long zero = 0;
    const unsigned long t = x_atom(g_display, "_NET_WM_USER_TIME", 0);
    if (t)
      x_prop(g_display, (unsigned long)g_host_window, t, 6 /* XA_CARDINAL */, 32, 0 /* replace */,
             (const unsigned char *)&zero, 1);
    x_flush(g_display);
  }
#endif
  if (background) SDL_SetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN, "0");
  SDL_ShowWindow(g_window);
  if (background) SDL_ResetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN);
  if (!g_host_window) {
    say("no X11 or Win32 window here (Wayland?): the sub-process system needs one");
    return 1;
  }
  say("window %llu (%dx%d%s%s) for %s", (unsigned long long)g_host_window, width, height,
      fullscreen ? ", fullscreen" : "", background ? ", in the background" : "", argv[i]);

  Program first;
  memset(&first, 0, sizeof first);
  for (int k = i; k < argc; ++k) program_add(&first.argv, &first.argc, argv[k]);
  Child child;
  if (child_start(&child, &first) != 0) {
    say("couldn't start %s", argv[i]);
    return 1;
  }
  say("started %s", first.argv[0]);
  program_free(&first);
  int code = 0, closing = 0, programs = 1;
  Uint64 close_at = 0, ended_at = 0;
  for (;;) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
      if (e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED || e.type == SDL_EVENT_QUIT) {
        if (!closing) {
          say("the window was closed: asking the program to save and end");
          child_send(&child, "close\n");
          closing = 1;
          close_at = SDL_GetTicksNS();
          if (g_have_next) program_free(&g_next);
          g_have_next = 0;
        }
      } else if (e.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED || e.type == SDL_EVENT_WINDOW_RESIZED) {
        child_fit(&child);
      } else if (e.type == SDL_EVENT_WINDOW_FOCUS_GAINED) {
        child_focus(&child);
      }
    }
#if !defined(_WIN32)
    if (g_term && !closing) {
      say("asked to stop: asking the program to save and end");
      child_send(&child, "close\n");
      closing = 1;
      close_at = SDL_GetTicksNS();
      g_have_next = 0;
    }
#endif
    child_read(&child);
    if (closing && SDL_GetTicksNS() - close_at > 10ull * 1000000000ull) {
      say("the program didn't end in 10 s: ending it");
      child_kill(&child);
      close_at = SDL_GetTicksNS();
    }
    if (child_ended(&child, &code)) {
      ended_at = SDL_GetTicksNS();
      say("the program ended (exit code %d)", code);
      if (!g_have_next || closing) break;
      Program next = g_next;
      g_have_next = 0;
      if (child_start(&child, &next) != 0) {
        say("couldn't start the next program %s", next.argv[0]);
        program_free(&next);
        break;
      }
      ++programs;
      say("started %s in the same window, %.1f ms after the last one ended", next.argv[0],
          (double)(SDL_GetTicksNS() - ended_at) / 1e6);
      program_free(&next);
    }
    SDL_Delay(10);
  }
  say("done after %d programs", programs);
  SDL_DestroyWindow(g_window);
  SDL_Quit();
  if (g_log) fclose(g_log);
  return code;
}
