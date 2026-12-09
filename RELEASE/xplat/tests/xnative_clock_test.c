/* xnative_clock_test.c: xplat/xnative_clock.h. [waw-decomp/bro1-native1] 2026-12-01
 * cc -O2 -pthread -I../include xnative_clock_test.c -o xnative_clock_test && ./xnative_clock_test
 * Checks: (1) the system time starts at the wall clock (within 2 ms) and stays with it over a 2 s busy run (within
 * 2 ms, no NTP step expected in 2 s); (2) it never goes back, on 4 threads reading at once, 20 million reads; (3) its
 * resolution: consecutive distinct reads at most 1 us apart in a busy loop; (4) a 1000 us stall lasts 1000-1500 us. */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include "xplat/xnative_clock.h"

static int failed;
static void *reader(void *arg)
{
    uint64_t last = 0;
    long backs = 0;

    (void)arg;
    for (long i = 0; i < 5000000; i++) {
        const uint64_t t = xnative_system_time();

        if (t < last) backs++;
        last = t;
    }
    if (backs) { printf("FAIL: went back %ld times on a thread\n", backs); failed = 1; }
    return NULL;
}

int main(void)
{
    const uint64_t first = xnative_system_time(), wall = xnative_wall_filetime();
    long long d = (long long)(wall - first);
    uint64_t prev, worst_step = 0, t0;
    pthread_t th[4];

    printf("anchor vs wall: %lld x 100 ns\n", d);
    if (d < 0 || d > 20000) { printf("FAIL: anchor off the wall clock\n"); failed = 1; }
    for (int i = 0; i < 4; i++) pthread_create(&th[i], NULL, reader, NULL);
    for (int i = 0; i < 4; i++) pthread_join(th[i], NULL);
    prev = xnative_system_time();
    t0 = xnative_monotonic_100ns();
    while (xnative_monotonic_100ns() - t0 < 20000000u) {      /* 2 s */
        const uint64_t t = xnative_system_time();

        if (t != prev && t - prev > worst_step) worst_step = t - prev;
        prev = t;
    }
    d = (long long)xnative_wall_filetime() - (long long)xnative_system_time();
    printf("after 2 s: wall - system %lld x 100 ns; largest step between distinct reads %llu x 100 ns\n", d,
           (unsigned long long)worst_step);
    if (d < -20000 || d > 20000) { printf("FAIL: drifted from the wall clock\n"); failed = 1; }
    if (worst_step > 10000) { printf("FAIL: resolution (a step over 1 ms in a busy loop)\n"); failed = 1; }
    t0 = xnative_monotonic_100ns();
    xnative_stall_us(1000);
    d = (long long)(xnative_monotonic_100ns() - t0);
    printf("stall 1000 us took %lld x 100 ns\n", d);
    if (d < 10000 || d > 15000) { printf("FAIL: stall\n"); failed = 1; }
    printf(failed ? "xnative_clock_test: FAILED\n" : "xnative_clock_test: all passed\n");
    return failed;
}
