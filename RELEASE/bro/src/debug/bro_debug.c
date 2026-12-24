/* Big Red One port: crash reports and write guards, for finding what breaks a run.
 *
 * A crash (SIGSEGV, SIGBUS, SIGILL, SIGFPE) is reported before the program dies: what was touched (as a guest
 * address when it is guest memory), the host instruction as an offset into the program (`addr2line -f -e bro
 * OFFSET`, or nm), the guest registers, the last indirect-call targets, and a host backtrace. The default action
 * then runs, so a core is still written.
 *
 * Write guards make guest memory read-only, report each write that lands there, and let that write through:
 *   BRO_WRITE_GUARD=ADDR[,ADDR...]  the 4 KB page holding each guest address, in RAM and in each of its 28 mirrors
 *                                   (a write through a mirror changes the same bytes, so it is guarded too)
 *   BRO_GUARD_MIRRORS=1             all 28 RAM mirrors (guest 64 MB and up): nothing the game does should land there
 * A guarded page reports its first write and is then opened, so the run goes on as it would have. At most 64
 * reports. Guards are set once the game's image is loaded, before it starts.
 *
 * Where the game is, for a run that hangs or stalls:
 *   BRO_WHERE=SECONDS[,SECONDS...]  at each time (seconds since the start), the game's thread (the one that called
 *                                   bro_debug_init) stops for a moment and reports what a crash would: the host
 *                                   instruction and backtrace (`nm -n bro` names the recompiled functions, sub_<guest
 *                                   address>), the guest registers, the stack top and the last indirect calls
 * BRO_FAULT_REPORT=0 turns all of this off.
 *
 * Linux x86-64 only; elsewhere bro_debug_init() does nothing. */
#if defined(__linux__) && defined(__x86_64__)
#define _GNU_SOURCE
#include <dlfcn.h>
#include <execinfo.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <ucontext.h>
#include <unistd.h>

#include "bro_log.h"
#include "recomp_types.h"
#include "xbox_memory_layout.h"
#include "bro_debug.h"

enum { MAX_GUARDS = 256, MAX_REPORTS = 64, PAGE = 4096, MIRRORS = 28, MAX_WHERE = 32 };

struct guard {
    uintptr_t lo, hi;   /* host addresses */
};

static struct guard s_guards[MAX_GUARDS];
static int s_guard_count;
static volatile sig_atomic_t s_reports;
static volatile sig_atomic_t s_crashing;
static struct sigaction s_previous[32];
static uintptr_t s_ram_size;
static pthread_t s_game_thread;
static double s_where_at[MAX_WHERE];
static int s_where_count;
static struct timespec s_start;

static void say(const char *format, ...)
{
    char line[512];
    va_list args;
    int n;

    va_start(args, format);
    n = vsnprintf(line, sizeof line, format, args);
    va_end(args);
    if (n > (int)sizeof line - 1)
        n = (int)sizeof line - 1;
    if (n > 0 && write(2, line, (size_t)n) < 0)
        return;
}

/* A host address as a guest address, when it is one (0 otherwise). */
static uint32_t guest_of(uintptr_t host)
{
    uintptr_t base = (uintptr_t)g_xbox_mem_offset;

    if (host >= base && host - base < 0x100000000ull)
        return (uint32_t)(host - base);
    return 0;
}

static void say_host(const char *what, uintptr_t pc)
{
    Dl_info info;

    if (dladdr((void *)pc, &info) && info.dli_fbase) {
        const char *file = info.dli_fname ? strrchr(info.dli_fname, '/') : NULL;
        say("%s %s+0x%lX", what, file ? file + 1 : (info.dli_fname ? info.dli_fname : "?"),
            (unsigned long)(pc - (uintptr_t)info.dli_fbase));
        if (info.dli_sname)
            say(" (%s+0x%lX)", info.dli_sname, (unsigned long)(pc - (uintptr_t)info.dli_saddr));
    } else {
        say("%s %p", what, (void *)pc);
    }
}

static void say_guest(void)
{
    say("  guest: eax %08X ecx %08X edx %08X ebx %08X esi %08X edi %08X esp %08X ebp %08X", g_eax, g_ecx, g_edx,
        g_ebx, g_esi, g_edi, g_esp, g_ebp);
    if (g_esp >= 0x10000 && g_esp < s_ram_size - 16)
        say("; [esp] %08X %08X %08X %08X", MEM32(g_esp), MEM32(g_esp + 4), MEM32(g_esp + 8), MEM32(g_esp + 12));
    say("\n  indirect call %llu, last targets:", (unsigned long long)g_icall_count);
    for (int i = 0; i < 8; i++)
        say(" %08X", g_icall_trace[(g_icall_trace_idx - 8 + i) & (ICALL_TRACE_SIZE - 1)]);
    say("\n");
}

static void say_backtrace(void)
{
    void *frames[24];
    int n = backtrace(frames, 24);

    say("  host backtrace (offsets into the program):\n");
    for (int i = 0; i < n; i++) {
        say("   ");
        say_host("", (uintptr_t)frames[i]);
        say("\n");
    }
}

static int find_guard(uintptr_t host)
{
    for (int i = 0; i < s_guard_count; i++)
        if (host >= s_guards[i].lo && host < s_guards[i].hi)
            return i;
    return -1;
}

static void on_fault(int sig, siginfo_t *info, void *context)
{
    ucontext_t *uc = context;
    uintptr_t touched = (uintptr_t)info->si_addr;
    uintptr_t pc = (uintptr_t)uc->uc_mcontext.gregs[REG_RIP];
    int wrote = (uc->uc_mcontext.gregs[REG_ERR] & 2) != 0;
    int guard = sig == SIGSEGV ? find_guard(touched) : -1;
    uint32_t guest = guest_of(touched);
    struct sigaction *previous = &s_previous[sig & 31];

    if (guard >= 0 && wrote) {
        uintptr_t page = touched & ~(uintptr_t)(PAGE - 1);

        if (s_reports < MAX_REPORTS) {
            s_reports++;
            say("[guard] write to guest 0x%08X", guest);
            if (guest >= s_ram_size)
                say(" (a mirror of 0x%08X)", (uint32_t)(guest % s_ram_size));
            say_host(" from", pc);
            say("\n");
            say_guest();
            say_backtrace();
        }
        mprotect((void *)page, PAGE, PROT_READ | PROT_WRITE);
        return;     /* the write runs again, now allowed */
    }
    if (xbox_PosixMmioFault(context, touched))
        return;     /* a hardware register xboxrecomp models */
    if (!s_crashing) {
        s_crashing = 1;
        say("[crash] signal %d touching %p", sig, info->si_addr);
        if (guest)
            say(" (guest 0x%08X)", guest);
        say_host(" at", pc);
        say("\n");
        say_guest();
        say_backtrace();
        bro_log_drain();    /* [bro1-native1] 2026-12-15 the lines reach the file before the program ends */
    }
    if (previous->sa_flags & SA_SIGINFO) {
        if (previous->sa_sigaction) {
            previous->sa_sigaction(sig, info, context);
            return;
        }
    } else if (previous->sa_handler != SIG_DFL && previous->sa_handler != SIG_IGN) {
        previous->sa_handler(sig);
        return;
    }
    signal(sig, SIG_DFL);   /* the instruction runs again and the program dies of it, writing a core */
}

static double seconds_since_start(void)
{
    struct timespec now;

    clock_gettime(CLOCK_MONOTONIC, &now);
    return (double)(now.tv_sec - s_start.tv_sec) + (double)(now.tv_nsec - s_start.tv_nsec) / 1e9;
}

/* SIGUSR2, sent to the game's thread by where_timer: where it is now. */
static void on_where(int sig, siginfo_t *info, void *context)
{
    ucontext_t *uc = context;
    double t = seconds_since_start();

    (void)sig;
    (void)info;
    say("[where] %d.%d s in", (int)t, (int)(t * 10) % 10);
    say_host(", at", (uintptr_t)uc->uc_mcontext.gregs[REG_RIP]);
    say("\n");
    say_guest();
    say_backtrace();
}

static void *where_timer(void *unused)
{
    (void)unused;
    for (int i = 0; i < s_where_count; i++) {
        double wait = s_where_at[i] - seconds_since_start();

        if (wait > 0) {
            struct timespec pause = { (time_t)wait, (long)((wait - (double)(time_t)wait) * 1e9) };

            while (nanosleep(&pause, &pause) != 0)
                ;
        }
        pthread_kill(s_game_thread, SIGUSR2);
    }
    return NULL;
}

static void start_where(const char *times)
{
    struct sigaction action;
    pthread_t timer;
    char *rest = (char *)times;

    while (*rest && s_where_count < MAX_WHERE) {
        double t = strtod(rest, &rest);

        if (t > 0)
            s_where_at[s_where_count++] = t;
        while (*rest == ',' || *rest == ' ')
            rest++;
        if (*rest && (*rest < '0' || *rest > '9'))
            break;
    }
    if (!s_where_count)
        return;
    s_game_thread = pthread_self();
    memset(&action, 0, sizeof action);
    action.sa_sigaction = on_where;
    action.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_RESTART;
    sigemptyset(&action.sa_mask);
    sigaction(SIGUSR2, &action, NULL);
    if (pthread_create(&timer, NULL, where_timer, NULL) == 0) {
        pthread_detach(timer);
        say("[where] the game's thread reports where it is at %d time(s), the first at %d s\n", s_where_count,
            (int)s_where_at[0]);
    }
}

static void add_guard(uint32_t guest, uintptr_t size)
{
    uintptr_t host = (uintptr_t)XBOX_PTR(guest);

    if (s_guard_count == MAX_GUARDS)
        return;
    if (mprotect((void *)host, size, PROT_READ) != 0) {
        say("[guard] could not guard guest 0x%08X (+0x%lX)\n", guest, (unsigned long)size);
        return;
    }
    s_guards[s_guard_count].lo = host;
    s_guards[s_guard_count].hi = host + size;
    s_guard_count++;
}

static int env_on(const char *name)
{
    const char *v = getenv(name);
    return v && *v && *v != '0';
}

void bro_debug_init(void)
{
    static char alternate_stack[64 * 1024];
    const char *report = getenv("BRO_FAULT_REPORT");
    const char *pages = getenv("BRO_WRITE_GUARD");
    void *warm[1];
    stack_t stack;
    struct sigaction action;
    static const int signals[] = { SIGSEGV, SIGBUS, SIGILL, SIGFPE };

    if (report && *report == '0')
        return;
    clock_gettime(CLOCK_MONOTONIC, &s_start);
    s_ram_size = xbox_GetMappedSize();
    if (!s_ram_size)
        s_ram_size = g_xbox_total_ram;
    backtrace(warm, 1);     /* loads the unwinder now, not inside the handler */

    stack.ss_sp = alternate_stack;
    stack.ss_size = sizeof alternate_stack;
    stack.ss_flags = 0;
    sigaltstack(&stack, NULL);
    memset(&action, 0, sizeof action);
    action.sa_sigaction = on_fault;
    action.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_NODEFER;
    sigemptyset(&action.sa_mask);
    for (size_t i = 0; i < sizeof signals / sizeof signals[0]; i++)
        sigaction(signals[i], &action, &s_previous[signals[i] & 31]);

    if (pages && *pages) {
        char *rest = (char *)pages;

        while (*rest) {
            uint32_t page = (uint32_t)strtoul(rest, &rest, 0) & ~(uint32_t)(PAGE - 1);

            for (int m = 0; m <= MIRRORS; m++)
                add_guard(page + (uint32_t)(m * s_ram_size), PAGE);
            say("[guard] guest page 0x%08X and its mirrors are read-only\n", page);
            while (*rest == ',' || *rest == ' ')
                rest++;
            if (*rest && (*rest < '0' || *rest > '9'))
                break;
        }
    }
    if (getenv("BRO_WHERE"))
        start_where(getenv("BRO_WHERE"));
    if (env_on("BRO_GUARD_MIRRORS")) {
        for (int m = 1; m <= MIRRORS; m++)
            add_guard((uint32_t)(m * s_ram_size), s_ram_size);
        say("[guard] the RAM mirrors (guest 0x%08X and up) are read-only\n", (uint32_t)s_ram_size);
    }
}

#else
#include "bro_debug.h"

void bro_debug_init(void)
{
}
#endif
/* The stall watchdog (bro_debug.h), on Linux and Windows. A Wine start froze during [waw-decomp/bro1] 2026-12-07
 * troina's load (runs/wfc-on_144, one start in about 20): the main thread stopped inside [waw-decomp/bro1] 2026-12-07
 * a stderr write for 10 s holding the C runtime's stderr lock, the callback stopped [waw-decomp/bro1] 2026-12-07
 * behind it (under the mixer's lock), the sound watcher closed and opened the device [waw-decomp/bro1] 2026-12-07
 * again, and then nothing more was written. This says, from inside the process, where [waw-decomp/bro1] 2026-12-07
 * each part was at such a time. Its own lines never go through the C runtime's stderr [waw-decomp/bro1] 2026-12-07
 * (its lock is what was held): a raw write to the stderr handle (fd 2, or Windows' [waw-decomp/bro1] 2026-12-07
 * STD_ERROR_HANDLE), and with BRO_STALL_LOG=<file> each line also to that file, [waw-decomp/bro1] 2026-12-07
 * fflush'd. The notes the rest of the port makes are plain stores into fixed slots: [waw-decomp/bro1] 2026-12-07
 * nothing is allocated, nothing waits. [waw-decomp/bro1] 2026-12-07 */
#if defined(BRO_HAVE_SDL3)                                                          /* [waw-decomp/bro1] 2026-12-07 */
#include <SDL3/SDL.h>                                                               /* [waw-decomp/bro1] 2026-12-07 */
#endif                                                                              /* [waw-decomp/bro1] 2026-12-07 */
#include <stdarg.h>                                                                 /* [waw-decomp/bro1] 2026-12-07 */
#include <stdio.h>                                                                  /* [waw-decomp/bro1] 2026-12-07 */
#include <stdlib.h>                                                                 /* [waw-decomp/bro1] 2026-12-07 */
#include <string.h>                                                                 /* [waw-decomp/bro1] 2026-12-07 */
#if defined(_WIN32)                                                                 /* [waw-decomp/bro1] 2026-12-07 */
#include <windows.h>                                                                /* [waw-decomp/bro1] 2026-12-07 */
#endif                                                                              /* [waw-decomp/bro1] 2026-12-07 */
#include "bro_settings.h"                                                           /* [waw-decomp/bro1] 2026-12-07 */
#include "bro_path.h"     /* BRO_STALL_LOG: a UTF-8 path */                          /* [waw-decomp/bro1] 2026-12-07 */
#if defined(__linux__)                                                              /* [waw-decomp/bro1] 2026-12-07 */
#include <execinfo.h>                                                               /* [waw-decomp/bro1] 2026-12-07 */
#include <pthread.h>                                                                /* [waw-decomp/bro1] 2026-12-07 */
#include <signal.h>                                                                 /* [waw-decomp/bro1] 2026-12-07 */
#include <unistd.h>                                                                 /* [waw-decomp/bro1] 2026-12-07 */
#endif                                                                              /* [waw-decomp/bro1] 2026-12-07 */
/* the kernel's (as kernel.h declares them; not included here, where its comments warn [waw-decomp/bro1] 2026-12-07
 * under -Wall): the path hook, and the guest CPU lock's owner (RECOMP_GUEST_LOCK) [waw-decomp/bro1] 2026-12-07 */
extern void (*g_xbox_path_hook)(const char *xbox_path);                             /* [waw-decomp/bro1] 2026-12-07 */
int xbox_GuestCpuOn(void);                                                          /* [waw-decomp/bro1] 2026-12-07 */
unsigned long xbox_GuestCpuOwner(void);                                             /* [waw-decomp/bro1] 2026-12-07 */
int bro_stall_on;                                                                   /* [waw-decomp/bro1] 2026-12-07 */
#if defined(BRO_HAVE_SDL3)                                                          /* [waw-decomp/bro1] 2026-12-07 */
/* neither a frame nor a read for longer than STALL_AFTER_MS: a stall; the block again [waw-decomp/bro1] 2026-12-07
 * every STALL_AGAIN_MS while it lasts; STALL_WAITERS threads noted waiting for one lock [waw-decomp/bro1] 2026-12-07
 * at once; STALL_SIGNALLED threads asked for their backtrace (Linux) [waw-decomp/bro1] 2026-12-07 */
#define STALL_AFTER_MS      5000u                                                   /* [waw-decomp/bro1] 2026-12-07 */
#define STALL_AGAIN_MS      30000u                                                  /* [waw-decomp/bro1] 2026-12-07 */
#define STALL_LOOK_MS       250u                                                    /* [waw-decomp/bro1] 2026-12-07 */
#define STALL_WAITERS       6                                                       /* [waw-decomp/bro1] 2026-12-07 */
#define STALL_SIGNALLED     8                                                       /* [waw-decomp/bro1] 2026-12-07 */
struct stall_label {                                                                /* [waw-decomp/bro1] 2026-12-07 */
    const char *volatile what;                                                      /* [waw-decomp/bro1] 2026-12-07 */
    volatile Uint64 since_ms;                                                       /* [waw-decomp/bro1] 2026-12-07 */
    volatile SDL_ThreadID tid;                                                      /* [waw-decomp/bro1] 2026-12-07 */
};                                                                                  /* [waw-decomp/bro1] 2026-12-07 */
/* a waiter's slot (used: taken), or the holder's, which the holder writes while it holds [waw-decomp/bro1] 2026-12-07
 * the lock itself; depth: SDL's mutexes are recursive [waw-decomp/bro1] 2026-12-07 */
struct stall_site {                                                                 /* [waw-decomp/bro1] 2026-12-07 */
    SDL_AtomicInt used;                                                             /* [waw-decomp/bro1] 2026-12-07 */
    volatile SDL_ThreadID tid;                                                      /* [waw-decomp/bro1] 2026-12-07 */
    const char *volatile file;                                                      /* [waw-decomp/bro1] 2026-12-07 */
    volatile int line;                                                              /* [waw-decomp/bro1] 2026-12-07 */
    volatile Uint64 since_ms;                                                       /* [waw-decomp/bro1] 2026-12-07 */
};                                                                                  /* [waw-decomp/bro1] 2026-12-07 */
struct stall_lock {                                                                 /* [waw-decomp/bro1] 2026-12-07 */
    struct stall_site holder;                                                       /* [waw-decomp/bro1] 2026-12-07 */
    volatile int depth;                                                             /* [waw-decomp/bro1] 2026-12-07 */
    volatile unsigned long taken;                                                   /* [waw-decomp/bro1] 2026-12-07 */
    struct stall_site waiters[STALL_WAITERS];                                       /* [waw-decomp/bro1] 2026-12-07 */
};                                                                                  /* [waw-decomp/bro1] 2026-12-07 */
static struct stall_label stall_labels[BRO_STALL_LABELS];                           /* [waw-decomp/bro1] 2026-12-07 */
static const char *const stall_label_names[BRO_STALL_LABELS] = {                    /* [waw-decomp/bro1] 2026-12-07 */
    "main loop",                                                                    /* [waw-decomp/bro1] 2026-12-07 */
    "sound callback (SDL's audio thread)",                                          /* [waw-decomp/bro1] 2026-12-07 */
    "sound device (open, close, the watcher)",                                      /* [waw-decomp/bro1] 2026-12-07 */
    "stream refill",                                                                /* [waw-decomp/bro1] 2026-12-07 */
};                                                                                  /* [waw-decomp/bro1] 2026-12-07 */
static struct stall_lock stall_locks[BRO_LOCKS];                                    /* [waw-decomp/bro1] 2026-12-07 */
static const char *const stall_lock_names[BRO_LOCKS] = {                            /* [waw-decomp/bro1] 2026-12-07 */
    "the mixer's lock (bro_sound.c mix_lock)",                                      /* [waw-decomp/bro1] 2026-12-07 */
    "the sound API lock (bro_sound.c api_lock)",                                    /* [waw-decomp/bro1] 2026-12-07 */
    "the sound watcher's lock (bro_sound.c watch_lock)",                            /* [waw-decomp/bro1] 2026-12-07 */
    "F2's mouse lock (bro_f2.cpp g_mouse_mutex)",                                   /* [waw-decomp/bro1] 2026-12-07 */
};                                                                                  /* [waw-decomp/bro1] 2026-12-07 */
static volatile unsigned long stall_frames, stall_reads, stall_opens;               /* [waw-decomp/bro1] 2026-12-07 */
static struct {                                                                     /* [waw-decomp/bro1] 2026-12-07 */
    const char *volatile what;                                                      /* [waw-decomp/bro1] 2026-12-07 */
    volatile unsigned long long offset;                                             /* [waw-decomp/bro1] 2026-12-07 */
    volatile unsigned asked, got;                                                   /* [waw-decomp/bro1] 2026-12-07 */
    volatile Uint64 at_ms;                                                          /* [waw-decomp/bro1] 2026-12-07 */
    volatile SDL_ThreadID tid;                                                      /* [waw-decomp/bro1] 2026-12-07 */
} stall_last_read;                                                                  /* [waw-decomp/bro1] 2026-12-07 */
/* the last path opened (torn while a guest thread copies a new one: a log line only); [waw-decomp/bro1] 2026-12-07
 * BRO_STALL_LOG's file; the watchdog thread's own line; the slowest raw stderr write of [waw-decomp/bro1] 2026-12-07
 * the blocks so far (seconds) [waw-decomp/bro1] 2026-12-07 */
static char stall_last_open[160];                                                   /* [waw-decomp/bro1] 2026-12-07 */
static volatile Uint64 stall_last_open_ms;                                          /* [waw-decomp/bro1] 2026-12-07 */
static SDL_ThreadID stall_main_tid;                                                 /* [waw-decomp/bro1] 2026-12-07 */
static void (*stall_older_path_hook)(const char *xbox_path);                        /* [waw-decomp/bro1] 2026-12-07 */
static FILE *stall_file;                                                            /* [waw-decomp/bro1] 2026-12-07 */
static char stall_text[1024];                                                       /* [waw-decomp/bro1] 2026-12-07 */
static double stall_slowest_write;                                                  /* [waw-decomp/bro1] 2026-12-07 */
#if defined(__linux__)                                                              /* [waw-decomp/bro1] 2026-12-07 */
static pthread_t stall_main_thread;                                                 /* [waw-decomp/bro1] 2026-12-07 */
static int stall_file_fd = -1;                                                      /* [waw-decomp/bro1] 2026-12-07 */
/* all of n bytes to fd, or as much as it takes (async-signal-safe: the signal handler [waw-decomp/bro1] 2026-12-07
 * uses it too) [waw-decomp/bro1] 2026-12-07 */
static void stall_raw(int fd, const char *p, size_t n)                              /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    while (fd >= 0 && n > 0) {                                                      /* [waw-decomp/bro1] 2026-12-07 */
        ssize_t w = write(fd, p, n);                                                /* [waw-decomp/bro1] 2026-12-07 */
        if (w <= 0)                                                                 /* [waw-decomp/bro1] 2026-12-07 */
            return;                                                                 /* [waw-decomp/bro1] 2026-12-07 */
        p += w;                                                                     /* [waw-decomp/bro1] 2026-12-07 */
        n -= (size_t)w;                                                             /* [waw-decomp/bro1] 2026-12-07 */
    }                                                                               /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
#endif                                                                              /* [waw-decomp/bro1] 2026-12-07 */
void bro_stall_set_label(int which, const char *label)                              /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    struct stall_label *l;                                                          /* [waw-decomp/bro1] 2026-12-07 */
    if (which < 0 || which >= BRO_STALL_LABELS)                                     /* [waw-decomp/bro1] 2026-12-07 */
        return;                                                                     /* [waw-decomp/bro1] 2026-12-07 */
    l = &stall_labels[which];                                                       /* [waw-decomp/bro1] 2026-12-07 */
    l->since_ms = SDL_GetTicks();                                                   /* [waw-decomp/bro1] 2026-12-07 */
    l->tid = SDL_GetCurrentThreadID();                                              /* [waw-decomp/bro1] 2026-12-07 */
    l->what = label;                                                                /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
static int stall_started;                                                           /* [waw-decomp/bro1] 2026-12-07 */
static void stall_start(void);                                                      /* [waw-decomp/bro1] 2026-12-07 */
void bro_stall_frame_done(void)                                                     /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    stall_frames++;                                                                 /* [waw-decomp/bro1] 2026-12-07 */
    if (bro_stall_on && !stall_started)                                             /* [waw-decomp/bro1] 2026-12-07 */
        stall_start();                                                              /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
void bro_stall_read_done(const char *what, unsigned long long offset,               /* [waw-decomp/bro1] 2026-12-07 */
                         unsigned asked, unsigned got)                              /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    stall_reads++;                                                                  /* [waw-decomp/bro1] 2026-12-07 */
    if (!bro_stall_on)                                                              /* [waw-decomp/bro1] 2026-12-07 */
        return;                                                                     /* [waw-decomp/bro1] 2026-12-07 */
    stall_last_read.offset = offset;                                                /* [waw-decomp/bro1] 2026-12-07 */
    stall_last_read.asked = asked;                                                  /* [waw-decomp/bro1] 2026-12-07 */
    stall_last_read.got = got;                                                      /* [waw-decomp/bro1] 2026-12-07 */
    stall_last_read.at_ms = SDL_GetTicks();                                         /* [waw-decomp/bro1] 2026-12-07 */
    stall_last_read.tid = SDL_GetCurrentThreadID();                                 /* [waw-decomp/bro1] 2026-12-07 */
    stall_last_read.what = what;                                                    /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
/* the kernel's path hook: a guest thread opens (or looks up) a file; a byte copy into [waw-decomp/bro1] 2026-12-07
 * the fixed slot [waw-decomp/bro1] 2026-12-07 */
static void stall_path_hook(const char *xbox_path)                                  /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    size_t i;                                                                       /* [waw-decomp/bro1] 2026-12-07 */
    stall_opens++;                                                                  /* [waw-decomp/bro1] 2026-12-07 */
    for (i = 0; xbox_path && xbox_path[i] && i < sizeof stall_last_open - 1; i++)   /* [waw-decomp/bro1] 2026-12-07 */
        stall_last_open[i] = xbox_path[i];                                          /* [waw-decomp/bro1] 2026-12-07 */
    stall_last_open[i] = 0;                                                         /* [waw-decomp/bro1] 2026-12-07 */
    stall_last_open_ms = SDL_GetTicks();                                            /* [waw-decomp/bro1] 2026-12-07 */
    if (stall_older_path_hook)                                                      /* [waw-decomp/bro1] 2026-12-07 */
        stall_older_path_hook(xbox_path);                                           /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
void bro_stall_lock_wait(int lock, const char *file, int line)                      /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    int i;                                                                          /* [waw-decomp/bro1] 2026-12-07 */
    if (lock < 0 || lock >= BRO_LOCKS)                                              /* [waw-decomp/bro1] 2026-12-07 */
        return;                                                                     /* [waw-decomp/bro1] 2026-12-07 */
    for (i = 0; i < STALL_WAITERS; i++) {                                           /* [waw-decomp/bro1] 2026-12-07 */
        struct stall_site *w = &stall_locks[lock].waiters[i];                       /* [waw-decomp/bro1] 2026-12-07 */
        if (SDL_CompareAndSwapAtomicInt(&w->used, 0, 1)) {                          /* [waw-decomp/bro1] 2026-12-07 */
            w->since_ms = SDL_GetTicks();                                           /* [waw-decomp/bro1] 2026-12-07 */
            w->file = file;                                                         /* [waw-decomp/bro1] 2026-12-07 */
            w->line = line;                                                         /* [waw-decomp/bro1] 2026-12-07 */
            w->tid = SDL_GetCurrentThreadID();                                      /* [waw-decomp/bro1] 2026-12-07 */
            return;                                                                 /* [waw-decomp/bro1] 2026-12-07 */
        }                                                                           /* [waw-decomp/bro1] 2026-12-07 */
    }                                                                               /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
void bro_stall_lock_taken(int lock, const char *file, int line)                     /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    struct stall_lock *k;                                                           /* [waw-decomp/bro1] 2026-12-07 */
    SDL_ThreadID me = SDL_GetCurrentThreadID();                                     /* [waw-decomp/bro1] 2026-12-07 */
    int i;                                                                          /* [waw-decomp/bro1] 2026-12-07 */
    if (lock < 0 || lock >= BRO_LOCKS)                                              /* [waw-decomp/bro1] 2026-12-07 */
        return;                                                                     /* [waw-decomp/bro1] 2026-12-07 */
    k = &stall_locks[lock];                                                         /* [waw-decomp/bro1] 2026-12-07 */
    for (i = 0; i < STALL_WAITERS; i++)                                             /* [waw-decomp/bro1] 2026-12-07 */
        if (SDL_GetAtomicInt(&k->waiters[i].used) && k->waiters[i].tid == me) {     /* [waw-decomp/bro1] 2026-12-07 */
            k->waiters[i].tid = 0;                                                  /* [waw-decomp/bro1] 2026-12-07 */
            SDL_SetAtomicInt(&k->waiters[i].used, 0);                               /* [waw-decomp/bro1] 2026-12-07 */
            break;                                                                  /* [waw-decomp/bro1] 2026-12-07 */
        }                                                                           /* [waw-decomp/bro1] 2026-12-07 */
    k->taken++;                                                                     /* [waw-decomp/bro1] 2026-12-07 */
    if (k->depth > 0 && k->holder.tid == me) {                                      /* [waw-decomp/bro1] 2026-12-07 */
        k->depth++;                                                                 /* [waw-decomp/bro1] 2026-12-07 */
        return;                                                                     /* [waw-decomp/bro1] 2026-12-07 */
    }                                                                               /* [waw-decomp/bro1] 2026-12-07 */
    k->holder.since_ms = SDL_GetTicks();                                            /* [waw-decomp/bro1] 2026-12-07 */
    k->holder.file = file;                                                          /* [waw-decomp/bro1] 2026-12-07 */
    k->holder.line = line;                                                          /* [waw-decomp/bro1] 2026-12-07 */
    k->holder.tid = me;                                                             /* [waw-decomp/bro1] 2026-12-07 */
    k->depth = 1;                                                                   /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
void bro_stall_lock_freed(int lock)                                                 /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    struct stall_lock *k;                                                           /* [waw-decomp/bro1] 2026-12-07 */
    if (lock < 0 || lock >= BRO_LOCKS)                                              /* [waw-decomp/bro1] 2026-12-07 */
        return;                                                                     /* [waw-decomp/bro1] 2026-12-07 */
    k = &stall_locks[lock];                                                         /* [waw-decomp/bro1] 2026-12-07 */
    if (k->depth > 1) {                                                             /* [waw-decomp/bro1] 2026-12-07 */
        k->depth--;                                                                 /* [waw-decomp/bro1] 2026-12-07 */
        return;                                                                     /* [waw-decomp/bro1] 2026-12-07 */
    }                                                                               /* [waw-decomp/bro1] 2026-12-07 */
    k->depth = 0;                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    k->holder.tid = 0;                                                              /* [waw-decomp/bro1] 2026-12-07 */
    k->holder.file = NULL;                                                          /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
/* a line out: a raw write to the stderr handle (not the C runtime's stderr, whose lock [waw-decomp/bro1] 2026-12-07
 * may be the one held), and to BRO_STALL_LOG's file, fflush'd. On the watchdog thread [waw-decomp/bro1] 2026-12-07
 * only (stall_text is its own). Neither Windows nor Linux: the C runtime's after all. [waw-decomp/bro1] 2026-12-07 */
static void stall_say(const char *format, ...)                                      /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    va_list args;                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    int n;                                                                          /* [waw-decomp/bro1] 2026-12-07 */
    Uint64 t0 = SDL_GetTicksNS();                                                   /* [waw-decomp/bro1] 2026-12-07 */
    double took;                                                                    /* [waw-decomp/bro1] 2026-12-07 */
    va_start(args, format);                                                         /* [waw-decomp/bro1] 2026-12-07 */
    n = SDL_vsnprintf(stall_text, sizeof stall_text, format, args);                 /* [waw-decomp/bro1] 2026-12-07 */
    va_end(args);                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    if (n < 0)                                                                      /* [waw-decomp/bro1] 2026-12-07 */
        return;                                                                     /* [waw-decomp/bro1] 2026-12-07 */
    if (n > (int)sizeof stall_text - 1)                                             /* [waw-decomp/bro1] 2026-12-07 */
        n = (int)sizeof stall_text - 1;                                             /* [waw-decomp/bro1] 2026-12-07 */
#if defined(_WIN32)                                                                 /* [waw-decomp/bro1] 2026-12-07 */
    {                                                                               /* [waw-decomp/bro1] 2026-12-07 */
        HANDLE err = GetStdHandle(STD_ERROR_HANDLE);                                /* [waw-decomp/bro1] 2026-12-07 */
        DWORD wrote;                                                                /* [waw-decomp/bro1] 2026-12-07 */
        WriteFile(err, stall_text, (DWORD)n, &wrote, NULL);                         /* [waw-decomp/bro1] 2026-12-07 */
    }                                                                               /* [waw-decomp/bro1] 2026-12-07 */
#elif defined(__linux__)                                                            /* [waw-decomp/bro1] 2026-12-07 */
    stall_raw(2, stall_text, (size_t)n);                                            /* [waw-decomp/bro1] 2026-12-07 */
#else                                                                               /* [waw-decomp/bro1] 2026-12-07 */
    fputs(stall_text, stderr);                                                      /* [waw-decomp/bro1] 2026-12-07 */
#endif                                                                              /* [waw-decomp/bro1] 2026-12-07 */
    took = (double)(SDL_GetTicksNS() - t0) / 1e9;                                   /* [waw-decomp/bro1] 2026-12-07 */
    if (took > stall_slowest_write)                                                 /* [waw-decomp/bro1] 2026-12-07 */
        stall_slowest_write = took;                                                 /* [waw-decomp/bro1] 2026-12-07 */
    if (stall_file) {                                                               /* [waw-decomp/bro1] 2026-12-07 */
        fwrite(stall_text, 1, (size_t)n, stall_file);                               /* [waw-decomp/bro1] 2026-12-07 */
        fflush(stall_file);                                                         /* [waw-decomp/bro1] 2026-12-07 */
    }                                                                               /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
static double stall_seconds(Uint64 now, Uint64 then)                                /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    return then && now >= then ? (double)(now - then) / 1000.0 : 0.0;               /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
static unsigned long long stall_tid(SDL_ThreadID tid)                               /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    return (unsigned long long)tid;                                                 /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
static const char *stall_main_mark(SDL_ThreadID tid)                                /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    return tid && tid == stall_main_tid ? " (main)" : "";                           /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
#if defined(__linux__)                                                              /* [waw-decomp/bro1] 2026-12-07 */
/* SIGUSR2 (when BRO_WHERE's handler isn't there already): the thread that gets it writes [waw-decomp/bro1] 2026-12-07
 * its own backtrace. Only write(), backtrace() (loaded once in bro_stall_init) and [waw-decomp/bro1] 2026-12-07
 * backtrace_symbols_fd() in here. [waw-decomp/bro1] 2026-12-07 */
static void stall_on_signal(int sig)                                                /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    static const char hex[] = "0123456789abcdef";                                   /* [waw-decomp/bro1] 2026-12-07 */
    char head[64] = "[stall] backtrace of thread 0x";                               /* [waw-decomp/bro1] 2026-12-07 */
    unsigned long long tid = (unsigned long long)pthread_self();                    /* [waw-decomp/bro1] 2026-12-07 */
    void *frames[48];                                                               /* [waw-decomp/bro1] 2026-12-07 */
    int n = 30, i, count;                                                           /* [waw-decomp/bro1] 2026-12-07 */
    (void)sig;                                                                      /* [waw-decomp/bro1] 2026-12-07 */
    for (i = 60; i >= 0; i -= 4)                                                    /* [waw-decomp/bro1] 2026-12-07 */
        if ((tid >> i) || i == 0)                                                   /* [waw-decomp/bro1] 2026-12-07 */
            head[n++] = hex[(tid >> i) & 15];                                       /* [waw-decomp/bro1] 2026-12-07 */
    head[n++] = ':';                                                                /* [waw-decomp/bro1] 2026-12-07 */
    head[n++] = '\n';                                                               /* [waw-decomp/bro1] 2026-12-07 */
    count = backtrace(frames, 48);                                                  /* [waw-decomp/bro1] 2026-12-07 */
    stall_raw(2, head, (size_t)n);                                                  /* [waw-decomp/bro1] 2026-12-07 */
    stall_raw(stall_file_fd, head, (size_t)n);                                      /* [waw-decomp/bro1] 2026-12-07 */
    backtrace_symbols_fd(frames, count, 2);                                         /* [waw-decomp/bro1] 2026-12-07 */
    if (stall_file_fd >= 0)                                                         /* [waw-decomp/bro1] 2026-12-07 */
        backtrace_symbols_fd(frames, count, stall_file_fd);                         /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
/* the sound thread a label names, while it is inside something (its label isn't "idle" [waw-decomp/bro1] 2026-12-07
 * or "sleeping"); 0 otherwise [waw-decomp/bro1] 2026-12-07 */
static SDL_ThreadID stall_busy_thread(int which)                                    /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    const char *what = stall_labels[which].what;                                    /* [waw-decomp/bro1] 2026-12-07 */
    if (!what || !strncmp(what, "idle", 4) || !strncmp(what, "sleeping", 8))        /* [waw-decomp/bro1] 2026-12-07 */
        return 0;                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    return stall_labels[which].tid;                                                 /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
/* its own backtrace, then SIGUSR2 to the main thread, the threads holding a noted lock [waw-decomp/bro1] 2026-12-07
 * and the sound threads that are inside something: each writes its own [waw-decomp/bro1] 2026-12-07 */
static void stall_backtraces(void)                                                  /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    pthread_t asked[STALL_SIGNALLED];                                               /* [waw-decomp/bro1] 2026-12-07 */
    void *frames[48];                                                               /* [waw-decomp/bro1] 2026-12-07 */
    int count = backtrace(frames, 48), n = 0, i, j;                                 /* [waw-decomp/bro1] 2026-12-07 */
    stall_say("[stall] backtrace of the watchdog thread:\n");                       /* [waw-decomp/bro1] 2026-12-07 */
    backtrace_symbols_fd(frames, count, 2);                                         /* [waw-decomp/bro1] 2026-12-07 */
    if (stall_file) {                                                               /* [waw-decomp/bro1] 2026-12-07 */
        fflush(stall_file);                                                         /* [waw-decomp/bro1] 2026-12-07 */
        backtrace_symbols_fd(frames, count, stall_file_fd);                         /* [waw-decomp/bro1] 2026-12-07 */
    }                                                                               /* [waw-decomp/bro1] 2026-12-07 */
    asked[n++] = stall_main_thread;                                                 /* [waw-decomp/bro1] 2026-12-07 */
    for (i = 0; i < BRO_LOCKS + 2 && n < STALL_SIGNALLED; i++) {                    /* [waw-decomp/bro1] 2026-12-07 */
        SDL_ThreadID tid;                                                           /* [waw-decomp/bro1] 2026-12-07 */
        int seen = 0;                                                               /* [waw-decomp/bro1] 2026-12-07 */
        if (i < BRO_LOCKS)                                                          /* [waw-decomp/bro1] 2026-12-07 */
            tid = stall_locks[i].holder.tid;                                        /* [waw-decomp/bro1] 2026-12-07 */
        else if (i == BRO_LOCKS)                                                    /* [waw-decomp/bro1] 2026-12-07 */
            tid = stall_busy_thread(BRO_STALL_CALLBACK);                            /* [waw-decomp/bro1] 2026-12-07 */
        else                                                                        /* [waw-decomp/bro1] 2026-12-07 */
            tid = stall_busy_thread(BRO_STALL_DEVICE);                              /* [waw-decomp/bro1] 2026-12-07 */
        if (!tid)                                                                   /* [waw-decomp/bro1] 2026-12-07 */
            continue;                                                               /* [waw-decomp/bro1] 2026-12-07 */
        for (j = 0; j < n; j++)                                                     /* [waw-decomp/bro1] 2026-12-07 */
            seen |= pthread_equal(asked[j], (pthread_t)tid);                        /* [waw-decomp/bro1] 2026-12-07 */
        if (!seen)                                                                  /* [waw-decomp/bro1] 2026-12-07 */
            asked[n++] = (pthread_t)tid;                                            /* [waw-decomp/bro1] 2026-12-07 */
    }                                                                               /* [waw-decomp/bro1] 2026-12-07 */
    stall_say("[stall] SIGUSR2 to %d thread(s), the main thread first: "            /* [waw-decomp/bro1] 2026-12-07 */
              "each writes its own backtrace\n", n);                                /* [waw-decomp/bro1] 2026-12-07 */
    for (i = 0; i < n; i++)                                                         /* [waw-decomp/bro1] 2026-12-07 */
        pthread_kill(asked[i], SIGUSR2);                                            /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
#endif                                                                              /* [waw-decomp/bro1] 2026-12-07 */
static void stall_report_lock(Uint64 now, int i)                                    /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    struct stall_lock *k = &stall_locks[i];                                         /* [waw-decomp/bro1] 2026-12-07 */
    SDL_ThreadID holder = k->holder.tid;                                            /* [waw-decomp/bro1] 2026-12-07 */
    const char *file = k->holder.file;                                              /* [waw-decomp/bro1] 2026-12-07 */
    int j;                                                                          /* [waw-decomp/bro1] 2026-12-07 */
    if (holder && file)                                                             /* [waw-decomp/bro1] 2026-12-07 */
        stall_say("[stall] %s: held by %04llx%s for %.1f s, taken at %s:%d "        /* [waw-decomp/bro1] 2026-12-07 */
                  "(depth %d; taken %lu times)\n", stall_lock_names[i],             /* [waw-decomp/bro1] 2026-12-07 */
                  stall_tid(holder), stall_main_mark(holder),                       /* [waw-decomp/bro1] 2026-12-07 */
                  stall_seconds(now, k->holder.since_ms), file, k->holder.line,     /* [waw-decomp/bro1] 2026-12-07 */
                  k->depth, k->taken);                                              /* [waw-decomp/bro1] 2026-12-07 */
    else                                                                            /* [waw-decomp/bro1] 2026-12-07 */
        stall_say("[stall] %s: free (taken %lu times)\n", stall_lock_names[i],      /* [waw-decomp/bro1] 2026-12-07 */
                  k->taken);                                                        /* [waw-decomp/bro1] 2026-12-07 */
    for (j = 0; j < STALL_WAITERS; j++) {                                           /* [waw-decomp/bro1] 2026-12-07 */
        struct stall_site *w = &k->waiters[j];                                      /* [waw-decomp/bro1] 2026-12-07 */
        SDL_ThreadID tid = w->tid;                                                  /* [waw-decomp/bro1] 2026-12-07 */
        if (SDL_GetAtomicInt(&w->used) && tid && w->file)                           /* [waw-decomp/bro1] 2026-12-07 */
            stall_say("[stall]   waited for by %04llx%s for %.1f s, at %s:%d\n",    /* [waw-decomp/bro1] 2026-12-07 */
                      stall_tid(tid), stall_main_mark(tid),                         /* [waw-decomp/bro1] 2026-12-07 */
                      stall_seconds(now, w->since_ms), w->file, w->line);           /* [waw-decomp/bro1] 2026-12-07 */
    }                                                                               /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
static void stall_report(Uint64 now, Uint64 still_ms, int report)                   /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    int i;                                                                          /* [waw-decomp/bro1] 2026-12-07 */
    stall_say("[stall] ==== no frame ended and no file read for %.1f s (report %d; "  /* [waw-decomp/bro1] 2026-12-07 */
              "frames %lu, reads %lu, opens %lu; %.1f s on SDL's clock) ====\n",    /* [waw-decomp/bro1] 2026-12-07 */
              still_ms / 1000.0, report, stall_frames, stall_reads, stall_opens,    /* [waw-decomp/bro1] 2026-12-07 */
              now / 1000.0);                                                        /* [waw-decomp/bro1] 2026-12-07 */
    for (i = 0; i < BRO_STALL_LABELS; i++) {                                        /* [waw-decomp/bro1] 2026-12-07 */
        const char *what = stall_labels[i].what;                                    /* [waw-decomp/bro1] 2026-12-07 */
        SDL_ThreadID tid = stall_labels[i].tid;                                     /* [waw-decomp/bro1] 2026-12-07 */
        if (what)                                                                   /* [waw-decomp/bro1] 2026-12-07 */
            stall_say("[stall] %s: \"%s\" for %.1f s (thread %04llx%s)\n",          /* [waw-decomp/bro1] 2026-12-07 */
                      stall_label_names[i], what,                                   /* [waw-decomp/bro1] 2026-12-07 */
                      stall_seconds(now, stall_labels[i].since_ms),                 /* [waw-decomp/bro1] 2026-12-07 */
                      stall_tid(tid), stall_main_mark(tid));                        /* [waw-decomp/bro1] 2026-12-07 */
        else                                                                        /* [waw-decomp/bro1] 2026-12-07 */
            stall_say("[stall] %s: no note yet\n", stall_label_names[i]);           /* [waw-decomp/bro1] 2026-12-07 */
    }                                                                               /* [waw-decomp/bro1] 2026-12-07 */
    if (stall_last_read.what)                                                       /* [waw-decomp/bro1] 2026-12-07 */
        stall_say("[stall] last file read: %s at offset %llu, %u bytes asked, "     /* [waw-decomp/bro1] 2026-12-07 */
                  "%u got, %.1f s ago (thread %04llx)\n", stall_last_read.what,     /* [waw-decomp/bro1] 2026-12-07 */
                  stall_last_read.offset, stall_last_read.asked,                    /* [waw-decomp/bro1] 2026-12-07 */
                  stall_last_read.got, stall_seconds(now, stall_last_read.at_ms),   /* [waw-decomp/bro1] 2026-12-07 */
                  stall_tid(stall_last_read.tid));                                  /* [waw-decomp/bro1] 2026-12-07 */
    else                                                                            /* [waw-decomp/bro1] 2026-12-07 */
        stall_say("[stall] last file read: none noted yet "                         /* [waw-decomp/bro1] 2026-12-07 */
                  "(the kernel's own are its \"[READ]\" lines)\n");                 /* [waw-decomp/bro1] 2026-12-07 */
    if (stall_last_open_ms)                                                         /* [waw-decomp/bro1] 2026-12-07 */
        stall_say("[stall] last file opened: %s, %.1f s ago\n", stall_last_open,    /* [waw-decomp/bro1] 2026-12-07 */
                  stall_seconds(now, stall_last_open_ms));                          /* [waw-decomp/bro1] 2026-12-07 */
    for (i = 0; i < BRO_LOCKS; i++)                                                 /* [waw-decomp/bro1] 2026-12-07 */
        stall_report_lock(now, i);                                                  /* [waw-decomp/bro1] 2026-12-07 */
    if (xbox_GuestCpuOn())                                                          /* [waw-decomp/bro1] 2026-12-07 */
        stall_say("[stall] guest CPU lock (RECOMP_GUEST_LOCK): held by %04lx\n",    /* [waw-decomp/bro1] 2026-12-07 */
                  xbox_GuestCpuOwner());                                            /* [waw-decomp/bro1] 2026-12-07 */
    stall_say("[stall] main thread %04llx; the slowest raw stderr write of these "  /* [waw-decomp/bro1] 2026-12-07 */
              "blocks took %.3f s\n", stall_tid(stall_main_tid),                    /* [waw-decomp/bro1] 2026-12-07 */
              stall_slowest_write);                                                 /* [waw-decomp/bro1] 2026-12-07 */
#if defined(__linux__)                                                              /* [waw-decomp/bro1] 2026-12-07 */
    stall_backtraces();                                                             /* [waw-decomp/bro1] 2026-12-07 */
#else                                                                               /* [waw-decomp/bro1] 2026-12-07 */
    stall_say("[stall] no backtraces on Windows: labels only (the thread "          /* [waw-decomp/bro1] 2026-12-07 */
              "numbers are Windows' own, as Wine's \"blocked by\" gives them)\n");  /* [waw-decomp/bro1] 2026-12-07 */
#endif                                                                              /* [waw-decomp/bro1] 2026-12-07 */
    stall_say("[stall] ==== end of report %d ====\n", report);                      /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
/* not armed before the first frame ends (the start has the Vulkan start's own watchdog); [waw-decomp/bro1] 2026-12-07
 * a block after STALL_AFTER_MS without a frame, a read or an open [waw-decomp/bro1] 2026-12-07 */
static int SDLCALL stall_watch(void *unused)                                        /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    unsigned long frames = stall_frames, reads = stall_reads, opens = stall_opens;  /* [waw-decomp/bro1] 2026-12-07 */
    Uint64 moved = SDL_GetTicks(), said = 0;                                        /* [waw-decomp/bro1] 2026-12-07 */
    int reports = 0;                                                                /* [waw-decomp/bro1] 2026-12-07 */
    (void)unused;                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    while (bro_stall_on) {                                                          /* [waw-decomp/bro1] 2026-12-07 */
        Uint64 now;                                                                 /* [waw-decomp/bro1] 2026-12-07 */
        int moving;                                                                 /* [waw-decomp/bro1] 2026-12-07 */
        SDL_Delay(STALL_LOOK_MS);                                                   /* [waw-decomp/bro1] 2026-12-07 */
        now = SDL_GetTicks();                                                       /* [waw-decomp/bro1] 2026-12-07 */
        moving = !stall_frames || frames != stall_frames || reads != stall_reads ||  /* [waw-decomp/bro1] 2026-12-07 */
                 opens != stall_opens;                                              /* [waw-decomp/bro1] 2026-12-07 */
        if (moving) {                                                               /* [waw-decomp/bro1] 2026-12-07 */
            if (reports)                                                            /* [waw-decomp/bro1] 2026-12-07 */
                stall_say("[stall] moving again after %.1f s "                      /* [waw-decomp/bro1] 2026-12-07 */
                          "(frames %lu, reads %lu, opens %lu)\n",                   /* [waw-decomp/bro1] 2026-12-07 */
                          stall_seconds(now, moved), stall_frames, stall_reads,     /* [waw-decomp/bro1] 2026-12-07 */
                          stall_opens);                                             /* [waw-decomp/bro1] 2026-12-07 */
            frames = stall_frames;                                                  /* [waw-decomp/bro1] 2026-12-07 */
            reads = stall_reads;                                                    /* [waw-decomp/bro1] 2026-12-07 */
            opens = stall_opens;                                                    /* [waw-decomp/bro1] 2026-12-07 */
            moved = now;                                                            /* [waw-decomp/bro1] 2026-12-07 */
            reports = 0;                                                            /* [waw-decomp/bro1] 2026-12-07 */
            continue;                                                               /* [waw-decomp/bro1] 2026-12-07 */
        }                                                                           /* [waw-decomp/bro1] 2026-12-07 */
        if (now - moved > STALL_AFTER_MS &&                                         /* [waw-decomp/bro1] 2026-12-07 */
            (!reports || now - said >= STALL_AGAIN_MS)) {                           /* [waw-decomp/bro1] 2026-12-07 */
            stall_report(now, now - moved, ++reports);                              /* [waw-decomp/bro1] 2026-12-07 */
            said = now;                                                             /* [waw-decomp/bro1] 2026-12-07 */
        }                                                                           /* [waw-decomp/bro1] 2026-12-07 */
    }                                                                               /* [waw-decomp/bro1] 2026-12-07 */
    return 0;                                                                       /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
/* the thread, at the first frame's end: SDL is up by then (the window, the sound), so [waw-decomp/bro1] 2026-12-07
 * its thread functions are not called before SDL_Init [waw-decomp/bro1] 2026-12-07 */
static void stall_start(void)                                                       /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    SDL_Thread *thread;                                                             /* [waw-decomp/bro1] 2026-12-07 */
    stall_started = 1;                                                              /* [waw-decomp/bro1] 2026-12-07 */
    thread = SDL_CreateThread(stall_watch, "bro_stall_watchdog", NULL);             /* [waw-decomp/bro1] 2026-12-07 */
    if (!thread) {                                                                  /* [waw-decomp/bro1] 2026-12-07 */
        bro_stall_on = 0;                                                           /* [waw-decomp/bro1] 2026-12-07 */
        fprintf(stderr, "[stall] the watchdog's thread didn't start (%s): off\n",   /* [waw-decomp/bro1] 2026-12-07 */
                SDL_GetError());                                                    /* [waw-decomp/bro1] 2026-12-07 */
        return;                                                                     /* [waw-decomp/bro1] 2026-12-07 */
    }                                                                               /* [waw-decomp/bro1] 2026-12-07 */
    SDL_DetachThread(thread);                                                       /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
#if defined(__linux__)                                                              /* [waw-decomp/bro1] 2026-12-07 */
/* SIGUSR2's handler, unless one is there (BRO_WHERE's on_where reports the same and [waw-decomp/bro1] 2026-12-07
 * more); the unwinder loaded now, not in a signal handler [waw-decomp/bro1] 2026-12-07 */
static void stall_signals(void)                                                     /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    void *warm[1];                                                                  /* [waw-decomp/bro1] 2026-12-07 */
    struct sigaction now, action;                                                   /* [waw-decomp/bro1] 2026-12-07 */
    stall_main_thread = pthread_self();                                             /* [waw-decomp/bro1] 2026-12-07 */
    stall_file_fd = stall_file ? fileno(stall_file) : -1;                           /* [waw-decomp/bro1] 2026-12-07 */
    backtrace(warm, 1);                                                             /* [waw-decomp/bro1] 2026-12-07 */
    if (sigaction(SIGUSR2, NULL, &now) != 0 || (now.sa_flags & SA_SIGINFO) ||       /* [waw-decomp/bro1] 2026-12-07 */
        now.sa_handler != SIG_DFL)                                                  /* [waw-decomp/bro1] 2026-12-07 */
        return;                                                                     /* [waw-decomp/bro1] 2026-12-07 */
    memset(&action, 0, sizeof action);                                              /* [waw-decomp/bro1] 2026-12-07 */
    action.sa_handler = stall_on_signal;                                            /* [waw-decomp/bro1] 2026-12-07 */
    action.sa_flags = SA_RESTART;                                                   /* [waw-decomp/bro1] 2026-12-07 */
    sigemptyset(&action.sa_mask);                                                   /* [waw-decomp/bro1] 2026-12-07 */
    sigaction(SIGUSR2, &action, NULL);                                              /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
#endif                                                                              /* [waw-decomp/bro1] 2026-12-07 */
void bro_stall_init(void)                                                           /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    const char *path = bro_getenv_utf8("BRO_STALL_LOG");  /* getenv: ANSI */        /* [waw-decomp/bro1] 2026-12-07 */
    if (bro_stall_on)                                                               /* [waw-decomp/bro1] 2026-12-07 */
        return;                                                                     /* [waw-decomp/bro1] 2026-12-07 */
    if (!bro_setting_bool("debug.stall_watchdog", "BRO_STALL_WATCHDOG", 0))         /* [waw-decomp/bro1] 2026-12-07 */
        return;                                                                     /* [waw-decomp/bro1] 2026-12-07 */
    stall_main_tid = SDL_GetCurrentThreadID();                                      /* [waw-decomp/bro1] 2026-12-07 */
    if (path && path[0])                                                            /* [waw-decomp/bro1] 2026-12-07 */
        stall_file = bro_fopen_utf8(path, "a");     /* fopen: ANSI */               /* [waw-decomp/bro1] 2026-12-07 */
#if defined(__linux__)                                                              /* [waw-decomp/bro1] 2026-12-07 */
    stall_signals();                                                                /* [waw-decomp/bro1] 2026-12-07 */
#endif                                                                              /* [waw-decomp/bro1] 2026-12-07 */
    stall_older_path_hook = g_xbox_path_hook;                                       /* [waw-decomp/bro1] 2026-12-07 */
    g_xbox_path_hook = stall_path_hook;                                             /* [waw-decomp/bro1] 2026-12-07 */
    bro_stall_on = 1;                                                               /* [waw-decomp/bro1] 2026-12-07 */
    fprintf(stderr, "[stall] watchdog on (debug.stall_watchdog): [stall] lines "    /* [waw-decomp/bro1] 2026-12-07 */
            "after %u s without a frame or a file read, again every %u s%s%s "      /* [waw-decomp/bro1] 2026-12-07 */
            "(its thread starts at the first frame's end)\n",                       /* [waw-decomp/bro1] 2026-12-07 */
            STALL_AFTER_MS / 1000, STALL_AGAIN_MS / 1000,                           /* [waw-decomp/bro1] 2026-12-07 */
            stall_file ? "; also to " : "", stall_file ? path : "");                /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
#else                                                                               /* [waw-decomp/bro1] 2026-12-07 */
void bro_stall_set_label(int which, const char *label)                              /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    (void)which;                                                                    /* [waw-decomp/bro1] 2026-12-07 */
    (void)label;                                                                    /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
void bro_stall_frame_done(void)                                                     /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
void bro_stall_read_done(const char *what, unsigned long long offset,               /* [waw-decomp/bro1] 2026-12-07 */
                         unsigned asked, unsigned got)                              /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    (void)what;                                                                     /* [waw-decomp/bro1] 2026-12-07 */
    (void)offset;                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    (void)asked;                                                                    /* [waw-decomp/bro1] 2026-12-07 */
    (void)got;                                                                      /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
void bro_stall_lock_wait(int lock, const char *file, int line)                      /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    (void)lock;                                                                     /* [waw-decomp/bro1] 2026-12-07 */
    (void)file;                                                                     /* [waw-decomp/bro1] 2026-12-07 */
    (void)line;                                                                     /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
void bro_stall_lock_taken(int lock, const char *file, int line)                     /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    (void)lock;                                                                     /* [waw-decomp/bro1] 2026-12-07 */
    (void)file;                                                                     /* [waw-decomp/bro1] 2026-12-07 */
    (void)line;                                                                     /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
void bro_stall_lock_freed(int lock)                                                 /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    (void)lock;                                                                     /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
void bro_stall_init(void)                                                           /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    if (bro_setting_bool("debug.stall_watchdog", "BRO_STALL_WATCHDOG", 0))          /* [waw-decomp/bro1] 2026-12-07 */
        fprintf(stderr, "[stall] watchdog: not in a build without SDL3 "            /* [waw-decomp/bro1] 2026-12-07 */
                "(its thread is SDL's)\n");                                         /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
#endif                                                                              /* [waw-decomp/bro1] 2026-12-07 */
