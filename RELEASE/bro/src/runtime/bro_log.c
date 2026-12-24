/* bro_log.c: see bro_log.h. [bro1-native1] 2026-12-15 */
#include "bro_log.h"

#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#include <process.h>
#include <signal.h>
#else
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#endif

#define PIPE_BYTES (1u << 20)   /* about 8,000 lines wait here while the disk is busy */
#define SLOW_WRITE_MS 50.0
#define DRAIN_MS 2000
#define GATHER_BYTES 65536
#define GATHER_MS 5

static struct {
    int running;
    int file;                   /* the log's own file */
    int from;                   /* the pipe's reading end */
    int stdout_too;             /* stdout went to the same file */
    atomic_int marks_sent;      /* a drain sends a 0 byte after the lines said so far ... */
    atomic_int marks_seen;      /* ... and waits for the thread to come to it */
} s;

/* The three things the two systems do differently. */
#if defined(_WIN32)
static HANDLE s_thread, s_gather_thread;
static atomic_int s_gather_ends;

static double now_ms(void)
{
    LARGE_INTEGER count, rate;

    QueryPerformanceCounter(&count);
    QueryPerformanceFrequency(&rate);
    return (double)count.QuadPart * 1000.0 / (double)rate.QuadPart;
}

static int on_disk(int fd)
{
    return GetFileType((HANDLE)_get_osfhandle(fd)) == FILE_TYPE_DISK;
}

static int same_file(int a, int b)
{
    BY_HANDLE_FILE_INFORMATION x, y;

    return GetFileInformationByHandle((HANDLE)_get_osfhandle(a), &x) &&
           GetFileInformationByHandle((HANDLE)_get_osfhandle(b), &y) &&
           x.dwVolumeSerialNumber == y.dwVolumeSerialNumber && x.nFileIndexHigh == y.nFileIndexHigh &&
           x.nFileIndexLow == y.nFileIndexLow;
}

static void pause_1ms(void) { Sleep(1); }
#define write _write
#define dup _dup
#define dup2 _dup2
#define close _close
#else
static pthread_t s_thread;

static double now_ms(void)
{
    struct timespec t;

    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec * 1000.0 + (double)t.tv_nsec / 1e6;
}

static int on_disk(int fd)
{
    struct stat info;

    return fstat(fd, &info) == 0 && S_ISREG(info.st_mode);
}

static int same_file(int a, int b)
{
    struct stat x, y;

    return fstat(a, &x) == 0 && fstat(b, &y) == 0 && x.st_dev == y.st_dev && x.st_ino == y.st_ino;
}

static void pause_1ms(void) { poll(NULL, 0, 1); }
#endif

static void write_all(const char *data, int bytes)
{
    while (bytes > 0) {
#if defined(_WIN32)
        /* The handle itself: the pipe is in text mode, so the line ends are the file's already. */
        DWORD done = 0;

        if (!WriteFile((HANDLE)_get_osfhandle(s.file), data, (DWORD)bytes, &done, NULL) || !done)
            return;
#else
        ssize_t done = write(s.file, data, (size_t)bytes);

        if (done < 0 && errno == EINTR)
            continue;
        if (done <= 0)
            return;
#endif
        data += done;
        bytes -= (int)done;
    }
}

/* One read: the bytes got, 0 at the pipe's end. */
static int read_some(char *data, int room)
{
#if defined(_WIN32)
    DWORD got = 0;

    return ReadFile((HANDLE)_get_osfhandle(s.from), data, (DWORD)room, &got, NULL) ? (int)got : 0;
#else
    ssize_t got;

    do
        got = read(s.from, data, (size_t)room);
    while (got < 0 && errno == EINTR);
    return got > 0 ? (int)got : 0;
#endif
}

static void write_timed(const char *data, int bytes)
{
    double start = now_ms(), took;

    write_all(data, bytes);
    took = now_ms() - start;
    if (took > SLOW_WRITE_MS) {
        char line[96];

        write_all(line, snprintf(line, sizeof line, "[log] the disk held a write for %.0f ms\n", took));
    }
}

static void write_lines(void)
{
    static char data[65536];
    int bytes;

    while ((bytes = read_some(data, (int)sizeof data)) > 0) {
        const char *at = data, *end = data + bytes, *mark;

        while (atomic_load(&s.marks_seen) < atomic_load(&s.marks_sent) && (mark = memchr(at, 0, (size_t)(end - at)))) {
            write_timed(at, (int)(mark - at));
            at = mark + 1;
            atomic_fetch_add(&s.marks_seen, 1);
        }
        write_timed(at, (int)(end - at));
    }
}

#if defined(_WIN32)
/* llvm-mingw's fprintf hands an unbuffered stderr one character at a time, and under Wine each pipe write costs about
 * 12 us: 2.5 ms a frame with the trace logs on. So here stderr gathers its lines, and this thread sends them on. */
static unsigned __stdcall gather_thread(void *unused)
{
    (void)unused;
    while (!atomic_load(&s_gather_ends)) {
        Sleep(GATHER_MS);
        fflush(stderr);
    }
    return 0;
}

/* What was gathered must not be lost with the program. */
static LPTOP_LEVEL_EXCEPTION_FILTER s_next_filter;

static LONG WINAPI on_crash(EXCEPTION_POINTERS *what)
{
    fprintf(stderr, "[crash] exception 0x%08lX at %p\n", (unsigned long)what->ExceptionRecord->ExceptionCode,
            what->ExceptionRecord->ExceptionAddress);
    bro_log_drain();
    return s_next_filter ? s_next_filter(what) : EXCEPTION_CONTINUE_SEARCH;
}

static void on_abort(int sig)
{
    bro_log_drain();
    signal(sig, SIG_DFL);
}
#endif

#if defined(_WIN32)
static unsigned __stdcall log_thread(void *unused) { (void)unused; write_lines(); return 0; }
#else
static void *log_thread(void *unused) { (void)unused; write_lines(); return NULL; }
#endif

void bro_log_start(void)
{
    const char *value = getenv("BRO_LOG_THREAD");
    int ends[2], started;

    if (s.running || (value && value[0] == '0') || !on_disk(2))
        return;
#if defined(_WIN32)
    if (_pipe(ends, PIPE_BYTES, _O_TEXT | _O_NOINHERIT) != 0)
        return;
#else
    if (pipe(ends) != 0)
        return;
    fcntl(ends[0], F_SETFD, FD_CLOEXEC);
#if defined(F_SETPIPE_SZ)
    fcntl(ends[1], F_SETPIPE_SZ, (int)PIPE_BYTES);      /* without it the pipe holds 64 KB */
#endif
#endif
    s.from = ends[0];
    s.stdout_too = same_file(1, 2);
    s.file = dup(2);
    if (s.file < 0) {
        close(ends[0]);
        close(ends[1]);
        return;
    }
#if defined(_WIN32)
    s_thread = (HANDLE)_beginthreadex(NULL, 0, log_thread, NULL, 0, NULL);
    started = s_thread != NULL;
    if (started) {
        s_gather_thread = (HANDLE)_beginthreadex(NULL, 0, gather_thread, NULL, 0, NULL);
        if (s_gather_thread)
            setvbuf(stderr, NULL, _IOFBF, GATHER_BYTES);
        s_next_filter = SetUnhandledExceptionFilter(on_crash);
        signal(SIGABRT, on_abort);
    }
#else
    fcntl(s.file, F_SETFD, FD_CLOEXEC);
    started = pthread_create(&s_thread, NULL, log_thread, NULL) == 0;
#endif
    if (started) {
        dup2(ends[1], 2);
        if (s.stdout_too)
            dup2(ends[1], 1);
        s.running = 1;
        atexit(bro_log_stop);
    }
    close(ends[1]);
    if (!started) {
        close(ends[0]);
        close(s.file);
        return;
    }
    fprintf(stderr, "[log] the log's file is written by its own thread (BRO_LOG_THREAD=0: directly)\n");
}

void bro_log_drain(void)
{
    int i, mark;

    if (!s.running)
        return;
#if defined(_WIN32)
    fflush(stderr);
#endif
    /* Never ask the pipe how full it is: on Windows that waits for the thread's read, which waits for a line. */
    mark = atomic_fetch_add(&s.marks_sent, 1) + 1;
    if (write(2, "", 1) != 1)
        return;
    for (i = 0; i < DRAIN_MS && atomic_load(&s.marks_seen) < mark; i++)
        pause_1ms();
}

void bro_log_stop(void)
{
    int ended;

    if (!s.running)
        return;
#if defined(_WIN32)
    atomic_store(&s_gather_ends, 1);
    if (s_gather_thread)
        WaitForSingleObject(s_gather_thread, DRAIN_MS);
#endif
    bro_log_drain();
    s.running = 0;
#if defined(_WIN32)
    setvbuf(stderr, NULL, _IONBF, 0);
#endif
    dup2(s.file, 2);            /* the pipe's last writing ends close here, and the thread's read ends */
    if (s.stdout_too)
        dup2(s.file, 1);
#if defined(_WIN32)
    /* The next program is given these (bro_relaunch.c). */
    SetStdHandle(STD_ERROR_HANDLE, (HANDLE)_get_osfhandle(2));
    if (s.stdout_too)
        SetStdHandle(STD_OUTPUT_HANDLE, (HANDLE)_get_osfhandle(1));
    ended = WaitForSingleObject(s_thread, DRAIN_MS) == WAIT_OBJECT_0;
#else
    ended = pthread_join(s_thread, NULL) == 0;
#endif
    if (ended)
        close(s.file);
}
