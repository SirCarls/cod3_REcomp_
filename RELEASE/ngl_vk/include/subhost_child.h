/* [acct2-bro] 2026-11-29 ngl_vk/include/subhost_child.h: the game's side of the sub-process system (owner 04:05: "a
 * sub-process system so we don't have to re-load the windows on level change"; 04:07: "every title should adhere to
 * this sub-process system"). The host is xplat/subhost/subhost.c; the design is the claude.ai project's
 * claude/acct2-bro/SUBPROCESS-2026-11-29.md. It sits in ngl_vk/include because that folder is on the include path of
 * every title that builds ngl_vk (xplat_find_ngl_vk links it), so a source includes <subhost_child.h> wherever its
 * folder was copied to.
 *
 * A game started by the host (`subhost [options] -- PROGRAM ARGS...`) finds SUBHOST_WINDOW (the host's window: an X11
 * window number or an HWND, decimal) and its channel to the host (Linux: SUBHOST_FD, a socket; Windows:
 * SUBHOST_PIPE="IN,OUT", two pipe handles) in its environment. Without them every function here does nothing and
 * returns -1 or 0, so a game started the usual way behaves exactly as before.
 *
 *   subhost_child_hosted()        1 when started by the host
 *   subhost_child_tick()          every frame on the thread that runs the window's events: finds this process's own
 *                                 top-level window once it is shown and puts it inside the host's window (X11:
 *                                 reparented; Win32: made a child window of it), and turns the host's "close" into
 *                                 the window's own close request (WM_DELETE_WINDOW / WM_CLOSE), so the game saves and
 *                                 ends as when its own close button is pressed. 1 once the window is inside.
 *   subhost_child_spawn(...)      hands the next program's command line (and environment additions) to the host,
 *                                 which starts it in the same window once this process has ended; the caller then
 *                                 ends this process as it would after starting the program itself
 *   subhost_child_fullscreen(on)  asks the host to make its window fullscreen or not
 *
 * Header only, and independent of the game's window library (the window is found by its process id), so any title
 * can use it without a build change: one source file defines SUBHOST_CHILD_IMPLEMENTATION before including it.
 * X11 is reached through dlopen("libX11.so.6") on a connection of its own; nothing new is linked. */
#ifndef XPLAT_SUBHOST_CHILD_H
#define XPLAT_SUBHOST_CHILD_H

#ifdef __cplusplus
extern "C" {
#endif

int subhost_child_hosted(void);
int subhost_child_tick(void);
/* argv[0] is the program's path; env holds "KEY=VALUE" additions for it, or a bare "KEY" to remove one (may be 0
 * with n_env 0). UTF-8. */
int subhost_child_spawn(int argc, const char *const *argv, int n_env, const char *const *env);
int subhost_child_fullscreen(int on);

#ifdef __cplusplus
}
#endif

#ifdef SUBHOST_CHILD_IMPLEMENTATION

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#include <errno.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

static int subhost_child_state_ = -1; /* -1 not read yet, 0 not hosted, 1 hosted */
static uint64_t subhost_child_host_ = 0;
static uint64_t subhost_child_window_ = 0; /* this process's window, once inside the host's */
static int subhost_child_tries_ = 0;
static int subhost_child_close_sent_ = 0;
static char subhost_child_in_[256];
static size_t subhost_child_in_len_ = 0;
#if defined(_WIN32)
static HANDLE subhost_child_rd_ = NULL, subhost_child_wr_ = NULL;
#else
static int subhost_child_fd_ = -1;
#endif

int subhost_child_hosted(void) {
  if (subhost_child_state_ >= 0) return subhost_child_state_;
  subhost_child_state_ = 0;
  const char *win = getenv("SUBHOST_WINDOW");
  if (!win || !*win) return 0;
  subhost_child_host_ = strtoull(win, NULL, 10);
  if (!subhost_child_host_) return 0;
#if defined(_WIN32)
  const char *pipe = getenv("SUBHOST_PIPE");
  unsigned long long in = 0, out = 0;
  if (!pipe || sscanf(pipe, "%llu,%llu", &in, &out) != 2 || !in || !out) return 0;
  subhost_child_rd_ = (HANDLE)(uintptr_t)in;
  subhost_child_wr_ = (HANDLE)(uintptr_t)out;
#else
  const char *fd = getenv("SUBHOST_FD");
  if (!fd || !*fd) return 0;
  subhost_child_fd_ = atoi(fd);
  if (subhost_child_fd_ < 3) return 0;
#endif
  subhost_child_state_ = 1;
  return 1;
}

static int subhost_child_write_(const void *data, size_t size) {
  const char *p = (const char *)data;
  while (size) {
#if defined(_WIN32)
    DWORD done = 0;
    if (!WriteFile(subhost_child_wr_, p, (DWORD)(size > 65536 ? 65536 : size), &done, NULL) || !done) return -1;
#else
    const ssize_t done = send(subhost_child_fd_, p, size, MSG_NOSIGNAL);
    if (done < 0 && errno == EINTR) continue;
    if (done <= 0) return -1;
#endif
    p += done;
    size -= (size_t)done;
  }
  return 0;
}

static int subhost_child_line_(const char *line) {
  if (!subhost_child_hosted()) return -1;
  return subhost_child_write_(line, strlen(line));
}

#if defined(_WIN32)
static BOOL CALLBACK subhost_child_find_(HWND hwnd, LPARAM out) {
  DWORD pid = 0;
  GetWindowThreadProcessId(hwnd, &pid);
  if (pid != GetCurrentProcessId() || !IsWindowVisible(hwnd) || GetWindow(hwnd, GW_OWNER)) return TRUE;
  *(HWND *)out = hwnd;
  return FALSE;
}

static uint64_t subhost_child_embed_(void) {
  HWND hwnd = NULL;
  HWND host = (HWND)(uintptr_t)subhost_child_host_;
  EnumWindows(subhost_child_find_, (LPARAM)&hwnd);
  if (!hwnd || !IsWindow(host)) return 0;
  LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
  style &= ~(LONG_PTR)(WS_POPUP | WS_CAPTION | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU);
  SetWindowLongPtrW(hwnd, GWL_STYLE, style | WS_CHILD | WS_CLIPSIBLINGS);
  const LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
  SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ex & ~(LONG_PTR)(WS_EX_APPWINDOW | WS_EX_WINDOWEDGE | WS_EX_DLGMODALFRAME));
  SetParent(hwnd, host);
  RECT r;
  GetClientRect(host, &r);
  SetWindowPos(hwnd, HWND_TOP, 0, 0, r.right - r.left, r.bottom - r.top, SWP_FRAMECHANGED | SWP_SHOWWINDOW);
  SetFocus(hwnd);
  return (uint64_t)(uintptr_t)hwnd;
}

static void subhost_child_close_window_(void) {
  if (subhost_child_window_) PostMessageW((HWND)(uintptr_t)subhost_child_window_, WM_CLOSE, 0, 0);
}
#else
/* Xlib through dlopen: the few calls used here, with the types they take (Display* and XEvent* as opaque bytes) */
typedef struct {
  void *lib;
  void *(*open)(const char *);
  int (*close)(void *);
  unsigned long (*intern)(void *, const char *, int);
  int (*query)(void *, unsigned long, unsigned long *, unsigned long *, unsigned long **, unsigned int *);
  int (*prop)(void *, unsigned long, unsigned long, long, long, int, unsigned long, unsigned long *, int *,
              unsigned long *, unsigned long *, unsigned char **);
  int (*free_)(void *);
  int (*reparent)(void *, unsigned long, unsigned long, int, int);
  int (*resize)(void *, unsigned long, unsigned int, unsigned int);
  int (*map)(void *, unsigned long);
  int (*sync)(void *, int);
  int (*geometry)(void *, unsigned long, unsigned long *, int *, int *, unsigned int *, unsigned int *,
                  unsigned int *, unsigned int *);
  int (*send)(void *, unsigned long, int, long, void *);
  unsigned long (*root)(void *);
  int (*withdraw)(void *, unsigned long, int);
  int (*screen)(void *);
} subhost_x11_;

static int subhost_x11_load_(subhost_x11_ *x) {
  memset(x, 0, sizeof *x);
  x->lib = dlopen("libX11.so.6", RTLD_NOW | RTLD_NOLOAD);
  if (!x->lib) x->lib = dlopen("libX11.so.6", RTLD_NOW);
  if (!x->lib) return -1;
#define SUBHOST_SYM_(field, name) *(void **)&x->field = dlsym(x->lib, name)
  SUBHOST_SYM_(open, "XOpenDisplay");
  SUBHOST_SYM_(close, "XCloseDisplay");
  SUBHOST_SYM_(intern, "XInternAtom");
  SUBHOST_SYM_(query, "XQueryTree");
  SUBHOST_SYM_(prop, "XGetWindowProperty");
  SUBHOST_SYM_(free_, "XFree");
  SUBHOST_SYM_(reparent, "XReparentWindow");
  SUBHOST_SYM_(resize, "XResizeWindow");
  SUBHOST_SYM_(map, "XMapRaised");
  SUBHOST_SYM_(sync, "XSync");
  SUBHOST_SYM_(geometry, "XGetGeometry");
  SUBHOST_SYM_(send, "XSendEvent");
  SUBHOST_SYM_(root, "XDefaultRootWindow");
  SUBHOST_SYM_(withdraw, "XWithdrawWindow");
  SUBHOST_SYM_(screen, "XDefaultScreen");
#undef SUBHOST_SYM_
  return x->open && x->close && x->intern && x->query && x->prop && x->free_ && x->reparent && x->resize &&
                 x->map && x->sync && x->geometry && x->send && x->root && x->withdraw && x->screen
             ? 0
             : -1;
}

/* the 32-bit property's first value (0: none) */
static unsigned long subhost_x11_card_(subhost_x11_ *x, void *d, unsigned long w, unsigned long atom,
                                       unsigned long type) {
  unsigned long got_type = 0, count = 0, after = 0, value = 0;
  int format = 0;
  unsigned char *data = NULL;
  if (x->prop(d, w, atom, 0, 1, 0, type, &got_type, &format, &count, &after, &data) == 0 && data && count &&
      format == 32)
    value = *(unsigned long *)data;
  if (data) x->free_(data);
  return value;
}

static int subhost_x11_has_(subhost_x11_ *x, void *d, unsigned long w, unsigned long atom) {
  unsigned long got_type = 0, count = 0, after = 0;
  int format = 0;
  unsigned char *data = NULL;
  const int ok = x->prop(d, w, atom, 0, 1, 0, 0 /* AnyPropertyType */, &got_type, &format, &count, &after, &data) ==
                     0 &&
                 got_type != 0;
  if (data) x->free_(data);
  return ok;
}

/* this process's managed top-level window (_NET_WM_PID ours, and WM_STATE: the window manager shows it), searched
 * among the root's children and their children (the window manager's frames) */
static unsigned long subhost_x11_find_(subhost_x11_ *x, void *d) {
  const unsigned long pid_atom = x->intern(d, "_NET_WM_PID", 1), state_atom = x->intern(d, "WM_STATE", 1);
  if (!pid_atom || !state_atom) return 0;
  const unsigned long me = (unsigned long)getpid();
  unsigned long root_ret = 0, parent = 0, *top = NULL, found = 0;
  unsigned int n_top = 0;
  if (!x->query(d, x->root(d), &root_ret, &parent, &top, &n_top)) return 0;
  for (unsigned int i = 0; i < n_top && !found; ++i) {
    if (subhost_x11_card_(x, d, top[i], pid_atom, 6 /* XA_CARDINAL */) == me &&
        subhost_x11_has_(x, d, top[i], state_atom)) {
      found = top[i];
      break;
    }
    unsigned long *kids = NULL;
    unsigned int n_kids = 0;
    if (!x->query(d, top[i], &root_ret, &parent, &kids, &n_kids)) continue;
    for (unsigned int k = 0; k < n_kids && !found; ++k)
      if (subhost_x11_card_(x, d, kids[k], pid_atom, 6) == me && subhost_x11_has_(x, d, kids[k], state_atom))
        found = kids[k];
    if (kids) x->free_(kids);
  }
  if (top) x->free_(top);
  return found;
}

/* The window's parent now (0: unknown) */
static unsigned long subhost_x11_parent_(subhost_x11_ *x, void *d, unsigned long w) {
  unsigned long root_ret = 0, parent = 0, *kids = NULL;
  unsigned int n = 0;
  if (!x->query(d, w, &root_ret, &parent, &kids, &n)) return 0;
  if (kids) x->free_(kids);
  return parent;
}

/* [acct2-bro] 2026-11-29 Inside the host's window in two steps, over frames, as an embedded window must be
 * (ICCCM 4.1.4; XEmbed does the same). First the window is withdrawn, so the window manager lets it go: it takes it
 * out of its frame, back to the root, and drops WM_STATE. Then it is reparented into the host's window and mapped
 * there, where no window manager acts. Reparenting a window the manager still held (the first test, bt1 05:14) left
 * it in the manager's frame. One Xlib connection lives while this goes on; none once the window is inside. Returns
 * the window once it is inside. */
static subhost_x11_ subhost_x11_lib_;
static void *subhost_x11_d_ = NULL;
static unsigned long subhost_x11_pending_ = 0; /* withdrawn, not yet inside */
static int subhost_x11_waited_ = 0;

static void subhost_x11_done_(void) {
  if (subhost_x11_d_) subhost_x11_lib_.close(subhost_x11_d_);
  subhost_x11_d_ = NULL;
}

static uint64_t subhost_child_embed_(void) {
  subhost_x11_ *x = &subhost_x11_lib_;
  if (!subhost_x11_d_) {
    if (subhost_x11_load_(x) != 0) return 0;
    subhost_x11_d_ = x->open(NULL);
    if (!subhost_x11_d_) return 0;
  }
  void *d = subhost_x11_d_;
  const unsigned long host = (unsigned long)subhost_child_host_;
  if (!subhost_x11_pending_) {
    const unsigned long w = subhost_x11_find_(x, d);
    if (!w) return 0;
    x->withdraw(d, w, x->screen(d)); /* unmapped, and the window manager told (a synthetic UnmapNotify) */
    x->sync(d, 0);
    subhost_x11_pending_ = w;
    subhost_x11_waited_ = 0;
    return 0;
  }
  const unsigned long w = subhost_x11_pending_;
  /* let go: WM_STATE gone, or WithdrawnState (0) as ICCCM 4.1.3.1 lets the manager leave it. The first test (back
   * at the root and no WM_STATE at all) waited its whole 2 s each time in bt2 (05:23), then the reparent worked. */
  const unsigned long state_atom = x->intern(d, "WM_STATE", 1);
  const int released = !state_atom || subhost_x11_card_(x, d, w, state_atom, 0 /* AnyPropertyType */) == 0;
  if (!released && ++subhost_x11_waited_ < 120) return 0; /* the manager hasn't let it go yet (at most ~2 s) */
  unsigned long r = 0;
  int gx = 0, gy = 0;
  unsigned int gw = 0, gh = 0, border = 0, depth = 0;
  if (!x->geometry(d, host, &r, &gx, &gy, &gw, &gh, &border, &depth)) return 0;
  x->reparent(d, w, host, 0, 0);
  if (gw && gh) x->resize(d, w, gw, gh);
  x->map(d, w);
  x->sync(d, 0);
  if (subhost_x11_parent_(x, d, w) != host) return 0; /* tried again next frame */
  subhost_x11_pending_ = 0;
  subhost_x11_done_();
  return w;
}

/* WM_DELETE_WINDOW to our own window: the game's close button, as the window manager would send it */
static void subhost_child_close_window_(void) {
  subhost_x11_ x;
  if (!subhost_child_window_ || subhost_x11_load_(&x) != 0) return;
  void *d = x.open(NULL);
  if (!d) return;
  long ev[24]; /* an XEvent: 24 longs, here an XClientMessageEvent (Xlib's own member order and types) */
  memset(ev, 0, sizeof ev);
  typedef struct {
    int type;
    unsigned long serial;
    int send_event;
    void *display;
    unsigned long window, message_type;
    int format;
    long data[5];
  } subhost_client_message_;
  subhost_client_message_ *cm = (subhost_client_message_ *)(void *)ev;
  cm->type = 33; /* ClientMessage */
  cm->send_event = 1;
  cm->display = d;
  cm->window = (unsigned long)subhost_child_window_;
  cm->message_type = x.intern(d, "WM_PROTOCOLS", 0);
  cm->format = 32;
  cm->data[0] = (long)x.intern(d, "WM_DELETE_WINDOW", 0);
  cm->data[1] = 0; /* CurrentTime */
  x.send(d, (unsigned long)subhost_child_window_, 0, 0, ev);
  x.sync(d, 0);
  x.close(d);
}
#endif

/* what the host sent, without waiting: 1 once it asked to close (or went away) */
static int subhost_child_read_close_(void) {
  int closed = 0;
  for (;;) {
    char buf[128];
    size_t n = 0;
#if defined(_WIN32)
    DWORD avail = 0, got = 0;
    if (!PeekNamedPipe(subhost_child_rd_, NULL, 0, NULL, &avail, NULL)) return 1; /* the host is gone */
    if (!avail) break;
    if (!ReadFile(subhost_child_rd_, buf, avail < sizeof buf ? avail : (DWORD)sizeof buf, &got, NULL) || !got) break;
    n = got;
#else
    const ssize_t got = recv(subhost_child_fd_, buf, sizeof buf, MSG_DONTWAIT);
    if (got == 0) return 1; /* the host is gone */
    if (got < 0) break;
    n = (size_t)got;
#endif
    for (size_t i = 0; i < n; ++i) {
      if (buf[i] == '\n') {
        subhost_child_in_[subhost_child_in_len_] = 0;
        if (strcmp(subhost_child_in_, "close") == 0) closed = 1;
        subhost_child_in_len_ = 0;
      } else if (subhost_child_in_len_ + 1 < sizeof subhost_child_in_) {
        subhost_child_in_[subhost_child_in_len_++] = buf[i];
      }
    }
  }
  return closed;
}

int subhost_child_tick(void) {
  if (!subhost_child_hosted()) return 0;
  /* the window: tried every frame for the first ~600 frames (the window manager shows it a moment after it opens) */
  if (!subhost_child_window_ && subhost_child_tries_ < 600) {
    ++subhost_child_tries_;
    subhost_child_window_ = subhost_child_embed_();
#if !defined(_WIN32)
    if (!subhost_child_window_ && subhost_child_tries_ == 600) subhost_x11_done_();
#endif
    if (subhost_child_window_) {
      char line[64];
      snprintf(line, sizeof line, "embed %llu\n", (unsigned long long)subhost_child_window_);
      subhost_child_line_(line);
    }
  }
  if (!subhost_child_close_sent_ && subhost_child_read_close_()) {
    subhost_child_close_sent_ = 1;
    subhost_child_close_window_();
  }
  return subhost_child_window_ != 0;
}

int subhost_child_spawn(int argc, const char *const *argv, int n_env, const char *const *env) {
  if (!subhost_child_hosted() || argc < 1 || !argv || !argv[0]) return -1;
  size_t size = 0;
  for (int i = 0; i < n_env; ++i) size += strlen(env[i]) + 2;
  for (int i = 0; i < argc; ++i) size += strlen(argv[i]) + 2;
  char *payload = (char *)malloc(size ? size : 1);
  if (!payload) return -1;
  char *p = payload;
  for (int i = 0; i < n_env; ++i) {
    const size_t n = strlen(env[i]);
    *p++ = 'E';
    memcpy(p, env[i], n + 1);
    p += n + 1;
  }
  for (int i = 0; i < argc; ++i) {
    const size_t n = strlen(argv[i]);
    *p++ = 'A';
    memcpy(p, argv[i], n + 1);
    p += n + 1;
  }
  char head[48];
  snprintf(head, sizeof head, "spawn %llu\n", (unsigned long long)size);
  const int rc = subhost_child_line_(head) == 0 && subhost_child_write_(payload, size) == 0 ? 0 : -1;
  free(payload);
  return rc;
}

int subhost_child_fullscreen(int on) { return subhost_child_line_(on ? "fullscreen 1\n" : "fullscreen 0\n"); }

#ifdef __cplusplus
}
#endif

#endif /* SUBHOST_CHILD_IMPLEMENTATION */
#endif /* XPLAT_SUBHOST_CHILD_H */
