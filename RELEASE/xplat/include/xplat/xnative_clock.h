/* xnative_clock.h: the clocks the original Xbox ports (Big Red One, Finest Hour) answer the game's time calls with,
 * straight from the host: clock_gettime on Linux and macOS, the precise Win32 calls on Windows. Header-only.
 *
 * [waw-decomp/bro1-native1] 2026-12-01 (owner: native only). Before this the kernel layer answered KeQuerySystemTime
 * through a Win32 API written over POSIX (win32_compat.c: GetSystemTimeAsFileTime, QueryPerformanceCounter) on Linux.
 *
 *   xnative_monotonic_100ns()  a steady count in 100 ns units (never jumps; the base is arbitrary)
 *   xnative_wall_filetime()    the wall clock as a FILETIME: 100 ns units since 1601-01-01 UTC
 *   xnative_system_time()      what KeQuerySystemTime returns: the wall clock read ONCE (the first call), advanced by
 *                              the steady clock, so it has 100 ns resolution, never steps back and never jumps when
 *                              the PC's clock is set or slewed (a title that busy-waits on it, or orders events by it,
 *                              keeps working: the reason xboxrecomp anchored it too). One clock for every caller, the
 *                              kernel's absolute-deadline waits included, so both agree.
 * Thread-safe: the anchor is taken with one compare-and-swap; a thread that loses keeps the winner's anchor. The anchor
 * is per translation unit (static inline): call xnative_system_time from ONE file (the kernel layer's
 * KeQuerySystemTime) and route everything else through that function, so the whole program has one clock.
 * gcc and clang (the project's compilers on both systems): __atomic builtins. */
#ifndef XNATIVE_CLOCK_H
#define XNATIVE_CLOCK_H

#include <stdint.h>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <time.h>
#endif

/* seconds from 1601-01-01 to 1970-01-01 */
#define XNATIVE_FILETIME_UNIX_EPOCH_SECONDS 11644473600ull

static inline uint64_t xnative_monotonic_100ns(void)
{
#if defined(_WIN32)
    static volatile LONGLONG freq;
    LARGE_INTEGER now;
    LONGLONG f = freq;

    if (!f) {
        LARGE_INTEGER q;

        QueryPerformanceFrequency(&q);
        f = q.QuadPart ? q.QuadPart : 1;
        freq = f;
    }
    QueryPerformanceCounter(&now);
    /* whole seconds and the rest apart: no overflow for centuries at any counter rate */
    return (uint64_t)(now.QuadPart / f) * 10000000ull + (uint64_t)(now.QuadPart % f) * 10000000ull / (uint64_t)f;
#else
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 10000000ull + (uint64_t)ts.tv_nsec / 100u;
#endif
}

static inline uint64_t xnative_wall_filetime(void)
{
#if defined(_WIN32)
    FILETIME ft;

    GetSystemTimePreciseAsFileTime(&ft);
    return ((uint64_t)ft.dwHighDateTime << 32) | ft.dwLowDateTime;
#else
    struct timespec ts;

    clock_gettime(CLOCK_REALTIME, &ts);
    return ((uint64_t)ts.tv_sec + XNATIVE_FILETIME_UNIX_EPOCH_SECONDS) * 10000000ull + (uint64_t)ts.tv_nsec / 100u;
#endif
}

/* The anchor: [0] the wall clock at the first call, [1] the steady clock at that moment; 0 = not taken yet. */
static inline uint64_t xnative_system_time(void)
{
    static uint64_t anchor_wall, anchor_steady;
    static int anchored;                    /* 0 none, 1 being taken, 2 ready */
    int state = __atomic_load_n(&anchored, __ATOMIC_ACQUIRE);

    if (state != 2) {
        int expected = 0;

        if (__atomic_compare_exchange_n(&anchored, &expected, 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            anchor_steady = xnative_monotonic_100ns();
            anchor_wall = xnative_wall_filetime();
            __atomic_store_n(&anchored, 2, __ATOMIC_RELEASE);
        } else {
            while (__atomic_load_n(&anchored, __ATOMIC_ACQUIRE) != 2)
                ;                           /* the winner is between two clock reads: nanoseconds */
        }
    }
    return anchor_wall + (xnative_monotonic_100ns() - anchor_steady);
}

/* Busy-wait for the given microseconds on the steady clock (KeStallExecutionProcessor: hardware settle times). */
static inline void xnative_stall_us(uint32_t microseconds)
{
    const uint64_t end = xnative_monotonic_100ns() + (uint64_t)microseconds * 10u;

    while (xnative_monotonic_100ns() < end)
        ;
}

#endif
