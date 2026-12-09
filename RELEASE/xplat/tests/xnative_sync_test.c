/* xnative_sync_test.c: xplat/xnative_sync.h with several threads. [waw-decomp/bro1-native1] 2026-12-01
 * gcc -O2 -Wall -pthread -I../include ../src/xnative_sync.c xnative_sync_test.c -o xnative_sync_test
 * ./xnative_sync_test
 * Not a game: plain threads and objects. Checks the semantics the Xbox titles rely on: an auto-reset event set once
 * wakes exactly one waiter; a manual one wakes all; pulse; semaphores and their limit; wait-all only when all are
 * signaled at once (and nothing consumed before); wait-any's lowest index; relative and absolute timeouts never early
 * and late by at most a few ms; alerts; APCs through the hooks (own queue and another thread's); NT's order (a
 * signaled object beats a pending APC; APC_FIRST reverses it); mutant recursion, ownership and abandonment; recursive
 * critical sections under contention; timers (one-shot, periodic with no drift, synchronization, already due,
 * cancel); the DPC queue; threads' exit status; signal-state mirrors; a producer/consumer and ping-pong stress. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "xplat/xnative_clock.h"
#include "xplat/xnative_sync.h"

static int checks, failures;
#define CHECK(cond, ...)                                                                    \
    do {                                                                                    \
        checks++;                                                                           \
        if (!(cond)) {                                                                      \
            failures++;                                                                     \
            printf("FAIL %s:%d: %s -- ", __FILE__, __LINE__, #cond);                        \
            printf(__VA_ARGS__);                                                            \
            printf("\n");                                                                   \
        }                                                                                   \
    } while (0)

/* The test reads what its threads write through atomics (ThreadSanitizer-clean). */
#define LD(x) __atomic_load_n(&(x), __ATOMIC_ACQUIRE)

#define MS 10000ull                                 /* 100 ns units per millisecond */
static uint64_t now100(void) { return xnative_monotonic_100ns(); }
static uint64_t in_ms(uint64_t ms) { return now100() + ms * MS; }
static void sleep_ms(uint64_t ms) { xnative_sleep_until(in_ms(ms), 0); }
static double ms_since(uint64_t t0) { return (double)(now100() - t0) / (double)MS; }

/* Lateness bounds for every timed check: never early; late by at most SLACK_MS (5 ms; XNATIVE_TEST_SLACK_MS overrides
 * it on a machine so loaded that the scheduler itself is later than that: lateness there isn't this layer's). */
static double SLACK_MS = 5.0;
static double worst_late_ms;
static void check_timing(double elapsed, double want, const char *what)
{
    const double late = elapsed - want;

    if (late > worst_late_ms)
        worst_late_ms = late;
    CHECK(elapsed >= want - 0.05 && late <= SLACK_MS, "%s: %.3f ms for %.0f ms", what, elapsed, want);
}

static int join(xnative_thread *t)
{
    const uint32_t st = xnative_wait_one(t, in_ms(5000), 0);

    xnative_object_release(t);
    return st == XNATIVE_STATUS_WAIT_0;
}

/* ---- hooks: a counter for blocks, a per-thread APC queue, a DPC gate the test can close ------------------------- */

static volatile int blocks_seen;
static void hook_before_block(void) { __atomic_add_fetch(&blocks_seen, 1, __ATOMIC_RELAXED); }

typedef struct apc_queue {
    volatile int pending;
    int ran;
} apc_queue;
static _Thread_local apc_queue *t_apcs;
static int hook_apc_pending(void) { return t_apcs ? __atomic_load_n(&t_apcs->pending, __ATOMIC_ACQUIRE) : 0; }
static void hook_apc_run(void)
{
    if (t_apcs)
        t_apcs->ran += __atomic_exchange_n(&t_apcs->pending, 0, __ATOMIC_ACQ_REL);
}

static volatile int gate_closed;
static int hook_gate_try_enter(void) { return !__atomic_load_n(&gate_closed, __ATOMIC_ACQUIRE); }
static void hook_gate_leave(void) {}

/* ---- a waiter thread: waits on its objects and records the result ----------------------------------------------- */

typedef struct waiter_arg {
    xnative_object *objs[4];
    unsigned count;
    int wait_all;
    uint64_t deadline;
    unsigned flags;
    volatile uint32_t status;
    volatile int done;
    volatile int *counter;                          /* incremented on WAIT_0..WAIT_0+3 */
    apc_queue *apcs;
    int release_mutant;                             /* release objs[status] when it is a mutant it took */
} waiter_arg;

static uint32_t waiter_main(void *p)
{
    waiter_arg *a = (waiter_arg *)p;
    uint32_t st;

    t_apcs = a->apcs;
    st = xnative_wait(a->objs, a->count, a->wait_all, a->deadline, a->flags);
    __atomic_store_n(&a->status, st, __ATOMIC_RELEASE);
    if (st < 4 && a->counter)
        __atomic_add_fetch(a->counter, 1, __ATOMIC_RELAXED);
    if (a->release_mutant && st < 4)
        xnative_mutant_release(a->objs[st], 0, NULL);
    __atomic_store_n(&a->done, 1, __ATOMIC_RELEASE);
    return st;
}

static xnative_thread *start_waiter(waiter_arg *a, xnative_object *o, volatile int *counter)
{
    memset(a, 0, sizeof(*a));
    a->objs[0] = o;
    a->count = 1;
    a->deadline = XNATIVE_INFINITE;
    a->counter = counter;
    return xnative_thread_create(waiter_main, a, 0);
}

/* ---- 1. events ------------------------------------------------------------------------------------------------- */

static void test_auto_reset(void)
{
    enum { N = 8 };
    xnative_event *ev = xnative_event_create(0, 0);
    waiter_arg a[N];
    xnative_thread *t[N];
    volatile int woke = 0;
    int i;

    for (i = 0; i < N; i++)
        t[i] = start_waiter(&a[i], ev, &woke);
    sleep_ms(50);
    CHECK(LD(woke) == 0, "woke %d before any set", LD(woke));
    for (i = 1; i <= N; i++) {
        CHECK(xnative_event_set(ev) == 0, "set %d: previous state not 0", i);
        sleep_ms(30);
        CHECK(LD(woke) == i, "auto-reset set #%d woke %d threads in all, want %d", i, LD(woke), i);
        CHECK(xnative_object_signal_state(ev) == 0, "consumed by its waiter");
    }
    for (i = 0; i < N; i++)
        CHECK(join(t[i]), "join auto-reset waiter %d", i);
    /* no waiter: it stays set until one wait consumes it */
    CHECK(xnative_event_set(ev) == 0, "set with no waiter");
    CHECK(xnative_event_set(ev) == 1, "second set reports previous 1");
    CHECK(xnative_wait_one(ev, XNATIVE_POLL, 0) == XNATIVE_STATUS_WAIT_0, "poll takes it");
    CHECK(xnative_wait_one(ev, XNATIVE_POLL, 0) == XNATIVE_STATUS_TIMEOUT, "second poll finds it consumed");
    xnative_object_release(ev);
}

static void test_manual_reset(void)
{
    enum { N = 8 };
    xnative_event *ev = xnative_event_create(1, 0);
    waiter_arg a[N];
    xnative_thread *t[N];
    volatile int woke = 0;
    int i;

    for (i = 0; i < N; i++)
        t[i] = start_waiter(&a[i], ev, &woke);
    sleep_ms(50);
    CHECK(xnative_event_set(ev) == 0, "set");
    sleep_ms(50);
    CHECK(LD(woke) == N, "manual-reset set woke %d of %d", LD(woke), N);
    CHECK(xnative_object_signal_state(ev) == 1, "stays set");
    CHECK(xnative_wait_one(ev, XNATIVE_POLL, 0) == XNATIVE_STATUS_WAIT_0, "still set for a later wait");
    CHECK(xnative_event_reset(ev) == 1, "reset reports previous 1");
    CHECK(xnative_wait_one(ev, XNATIVE_POLL, 0) == XNATIVE_STATUS_TIMEOUT, "reset");
    for (i = 0; i < N; i++)
        CHECK(join(t[i]), "join manual waiter %d", i);
    xnative_object_release(ev);
}

static void test_pulse(void)
{
    xnative_event *man = xnative_event_create(1, 0), *syn = xnative_event_create(0, 0);
    waiter_arg a[4], b[3];
    xnative_thread *ta[4], *tb[3];
    volatile int woke_a = 0, woke_b = 0;
    int i;

    for (i = 0; i < 4; i++)
        ta[i] = start_waiter(&a[i], man, &woke_a);
    for (i = 0; i < 3; i++)
        tb[i] = start_waiter(&b[i], syn, &woke_b);
    sleep_ms(50);
    CHECK(xnative_event_pulse(man) == 0, "pulse previous");
    CHECK(xnative_event_pulse(syn) == 0, "pulse previous");
    sleep_ms(40);
    CHECK(LD(woke_a) == 4, "pulse of a notification event woke %d of 4 waiting", LD(woke_a));
    CHECK(LD(woke_b) == 1, "pulse of a synchronization event woke %d, want 1", LD(woke_b));
    CHECK(xnative_object_signal_state(man) == 0 && xnative_object_signal_state(syn) == 0, "left clear");
    xnative_event_pulse(syn);
    xnative_event_pulse(syn);
    sleep_ms(40);
    CHECK(LD(woke_b) == 3, "two more pulses woke %d in all, want 3", LD(woke_b));
    /* nobody waiting: a pulse is lost, as on the console */
    xnative_event_pulse(man);
    CHECK(xnative_wait_one(man, XNATIVE_POLL, 0) == XNATIVE_STATUS_TIMEOUT, "pulse with no waiter leaves nothing");
    /* a pulse of a set event clears it */
    xnative_event_set(man);
    CHECK(xnative_event_pulse(man) == 1, "pulse of a set event reports 1");
    CHECK(xnative_object_signal_state(man) == 0, "and clears it");
    for (i = 0; i < 4; i++)
        CHECK(join(ta[i]), "join");
    for (i = 0; i < 3; i++)
        CHECK(join(tb[i]), "join");
    xnative_object_release(man);
    xnative_object_release(syn);
}

/* ---- 2. semaphores ---------------------------------------------------------------------------------------------- */

static void test_semaphore(void)
{
    enum { N = 5 };
    xnative_semaphore *s = xnative_semaphore_create(0, 5);
    waiter_arg a[N];
    xnative_thread *t[N];
    volatile int woke = 0;
    int32_t prev = -1;
    int i;

    CHECK(xnative_semaphore_create(6, 5) == NULL, "initial above the limit refused");
    for (i = 0; i < N; i++)
        t[i] = start_waiter(&a[i], s, &woke);
    sleep_ms(50);
    CHECK(xnative_semaphore_release(s, 3, &prev) == XNATIVE_STATUS_SUCCESS && prev == 0, "release 3, prev %d", prev);
    sleep_ms(40);
    CHECK(LD(woke) == 3, "release 3 woke %d", LD(woke));
    CHECK(xnative_object_signal_state(s) == 0, "count 0 after 3 waiters took 3");
    CHECK(xnative_semaphore_release(s, 10, NULL) == XNATIVE_STATUS_SEMAPHORE_LIMIT_EXCEEDED, "past the limit");
    CHECK(xnative_object_signal_state(s) == 0, "unchanged after a refused release");
    CHECK(xnative_semaphore_release(s, 0, NULL) == XNATIVE_STATUS_INVALID_PARAMETER, "release 0");
    CHECK(xnative_semaphore_release(s, 2, NULL) == XNATIVE_STATUS_SUCCESS, "release 2");
    sleep_ms(40);
    CHECK(LD(woke) == 5, "all 5 woke, %d", LD(woke));
    CHECK(xnative_semaphore_release(s, 5, &prev) == XNATIVE_STATUS_SUCCESS && prev == 0, "fill");
    CHECK(xnative_semaphore_release(s, 1, NULL) == XNATIVE_STATUS_SEMAPHORE_LIMIT_EXCEEDED, "full");
    CHECK(xnative_object_signal_state(s) == 5, "count 5");
    for (i = 0; i < N; i++)
        CHECK(join(t[i]), "join");
    xnative_object_release(s);
}

/* ---- 3. wait-all and wait-any ----------------------------------------------------------------------------------- */

static void test_wait_all_any(void)
{
    xnative_event *e1 = xnative_event_create(0, 0), *e2 = xnative_event_create(0, 0);
    waiter_arg all, one;
    xnative_thread *ta, *tb;
    xnative_object *dup[2] = { e1, e1 }, *pair[2] = { e1, e2 };

    memset(&all, 0, sizeof(all));
    all.objs[0] = e1;
    all.objs[1] = e2;
    all.count = 2;
    all.wait_all = 1;
    all.deadline = XNATIVE_INFINITE;
    ta = xnative_thread_create(waiter_main, &all, 0);
    sleep_ms(30);
    xnative_event_set(e1);
    sleep_ms(30);
    CHECK(!LD(all.done), "wait-all ended with one of two set");
    CHECK(xnative_object_signal_state(e1) == 1, "wait-all consumed e1 before e2 was set");
    xnative_event_set(e2);
    sleep_ms(30);
    CHECK(LD(all.done) && LD(all.status) == XNATIVE_STATUS_WAIT_0, "wait-all status 0x%x", LD(all.status));
    CHECK(xnative_object_signal_state(e1) == 0 && xnative_object_signal_state(e2) == 0, "both consumed together");
    CHECK(join(ta), "join");

    /* a wait-any on e1 queued after a wait-all on {e1, e2}: e1 alone goes to the wait-any (oldest that can take it) */
    memset(&all, 0, sizeof(all));
    all.objs[0] = e1;
    all.objs[1] = e2;
    all.count = 2;
    all.wait_all = 1;
    all.deadline = XNATIVE_INFINITE;
    ta = xnative_thread_create(waiter_main, &all, 0);
    sleep_ms(30);
    tb = start_waiter(&one, e1, NULL);
    sleep_ms(30);
    xnative_event_set(e1);
    sleep_ms(30);
    CHECK(LD(one.done) && LD(one.status) == 0 && !LD(all.done), "e1 went to the wait-any (one %d all %d)",
          LD(one.done), LD(all.done));
    xnative_event_set(e2);
    sleep_ms(30);
    CHECK(!LD(all.done) && xnative_object_signal_state(e2) == 1, "wait-all still needs e1");
    xnative_event_set(e1);
    sleep_ms(30);
    CHECK(LD(all.done) && LD(all.status) == 0, "wait-all done when both are set");
    CHECK(join(ta) && join(tb), "join");

    /* wait-any: the lowest signaled index */
    xnative_event_set(e2);
    xnative_event_set(e1);
    CHECK(xnative_wait(pair, 2, 0, XNATIVE_POLL, 0) == 0, "lowest index first");
    CHECK(xnative_wait(pair, 2, 0, XNATIVE_POLL, 0) == 1, "then the other");
    CHECK(xnative_wait(pair, 2, 0, XNATIVE_POLL, 0) == XNATIVE_STATUS_TIMEOUT, "then none");
    CHECK(xnative_wait(dup, 2, 1, XNATIVE_POLL, 0) == XNATIVE_STATUS_INVALID_PARAMETER, "one object twice in wait-all");
    CHECK(xnative_wait(pair, 65, 0, XNATIVE_POLL, 0) == XNATIVE_STATUS_INVALID_PARAMETER, "65 objects");
    xnative_object_release(e1);
    xnative_object_release(e2);
}

/* ---- 4. timeouts ------------------------------------------------------------------------------------------------ */

static void test_timeouts(void)
{
    xnative_event *ev = xnative_event_create(0, 0);
    const uint64_t fake_system_now = 130000000000000000ull;   /* a 2012 date as a FILETIME */
    uint64_t t0, d;
    int i;

    for (i = 0; i < 5; i++) {
        const uint64_t want = 5 + 7 * (uint64_t)i;

        t0 = now100();
        CHECK(xnative_wait_one(ev, xnative_deadline_from_nt(1, -(int64_t)(want * MS), 0), 0)
                  == XNATIVE_STATUS_TIMEOUT, "relative timeout");
        check_timing(ms_since(t0), (double)want, "relative wait");
    }
    t0 = now100();
    CHECK(xnative_wait_one(ev, xnative_deadline_from_nt(1, 0, 0), 0) == XNATIVE_STATUS_TIMEOUT, "poll");
    CHECK(ms_since(t0) < 1.0, "poll returns at once (%.3f ms)", ms_since(t0));

    d = xnative_deadline_from_nt(1, (int64_t)(fake_system_now + 30 * MS), fake_system_now);
    t0 = now100();
    CHECK(xnative_wait_one(ev, d, 0) == XNATIVE_STATUS_TIMEOUT, "absolute timeout");
    check_timing(ms_since(t0), 30.0, "absolute wait");
    CHECK(xnative_deadline_from_nt(1, (int64_t)(fake_system_now - 1), fake_system_now) == XNATIVE_POLL,
          "absolute time already past is a poll");
    CHECK(xnative_deadline_from_nt(0, 0, 0) == XNATIVE_INFINITE, "no timeout is infinite");

    for (i = 0; i < 3; i++) {
        t0 = now100();
        CHECK(xnative_sleep_until(in_ms(15), 0) == XNATIVE_STATUS_SUCCESS, "sleep");
        check_timing(ms_since(t0), 15.0, "plain sleep");
        t0 = now100();
        CHECK(xnative_sleep_until(in_ms(12), XNATIVE_WAIT_ALERTABLE) == XNATIVE_STATUS_SUCCESS, "alertable sleep");
        check_timing(ms_since(t0), 12.0, "alertable sleep");
    }
    t0 = now100();
    CHECK(xnative_sleep_until(XNATIVE_POLL, 0) == XNATIVE_STATUS_SUCCESS && ms_since(t0) < SLACK_MS,
          "zero delay yields");

    /* a set from another thread ends an infinite wait */
    {
        waiter_arg a;
        xnative_thread *t = start_waiter(&a, ev, NULL);

        sleep_ms(20);
        t0 = now100();
        xnative_event_set(ev);
        while (!__atomic_load_n(&a.done, __ATOMIC_ACQUIRE) && ms_since(t0) < 1000)
            xnative_yield();
        CHECK(LD(a.done) && LD(a.status) == 0, "infinite wait ended by a set");
        CHECK(ms_since(t0) < SLACK_MS, "wake latency %.3f ms", ms_since(t0));
        CHECK(join(t), "join");
    }
    xnative_object_release(ev);
}

/* ---- 5. alerts and APCs ----------------------------------------------------------------------------------------- */

static void test_alerts(void)
{
    xnative_event *ev = xnative_event_create(1, 0);
    xnative_thread *me = xnative_thread_current();
    waiter_arg a;
    xnative_thread *t;
    uint64_t t0;

    /* another thread's alertable wait, ended by an alert */
    memset(&a, 0, sizeof(a));
    a.objs[0] = ev;
    a.count = 1;
    a.deadline = XNATIVE_INFINITE;
    a.flags = XNATIVE_WAIT_ALERTABLE;
    t = xnative_thread_create(waiter_main, &a, 0);
    sleep_ms(30);
    CHECK(!LD(a.done), "waiting");
    CHECK(xnative_thread_alert(t) == 0, "first alert reports 0");
    sleep_ms(30);
    CHECK(LD(a.done) && LD(a.status) == XNATIVE_STATUS_ALERTED, "alertable wait ended ALERTED (0x%x)", LD(a.status));
    CHECK(join(t), "join");

    /* a pending alert doesn't end a non-alertable wait, and stays for the next alertable one */
    xnative_thread_alert(me);
    t0 = now100();
    CHECK(xnative_wait_one(ev, in_ms(20), 0) == XNATIVE_STATUS_TIMEOUT, "non-alertable ignores the alert");
    check_timing(ms_since(t0), 20.0, "non-alertable wait with an alert pending");
    CHECK(xnative_wait_one(ev, XNATIVE_INFINITE, XNATIVE_WAIT_ALERTABLE) == XNATIVE_STATUS_ALERTED, "taken now");
    CHECK(xnative_wait_one(ev, XNATIVE_POLL, XNATIVE_WAIT_ALERTABLE) == XNATIVE_STATUS_TIMEOUT, "and consumed");
    /* a signaled object beats a pending alert (NT's order) */
    xnative_thread_alert(me);
    xnative_event_set(ev);
    CHECK(xnative_wait_one(ev, XNATIVE_INFINITE, XNATIVE_WAIT_ALERTABLE) == 0, "object before alert");
    xnative_event_reset(ev);
    CHECK(xnative_wait_one(ev, XNATIVE_POLL, XNATIVE_WAIT_ALERTABLE) == XNATIVE_STATUS_ALERTED, "alert kept for later");
    CHECK(xnative_wait_one(ev, XNATIVE_POLL, XNATIVE_WAIT_ALERTABLE) == XNATIVE_STATUS_TIMEOUT, "and consumed");
    xnative_object_release(ev);
}

typedef struct sleeper_arg {
    uint64_t deadline;
    unsigned flags;
    apc_queue *apcs;
    volatile uint32_t status;
    volatile int done;
} sleeper_arg;

static uint32_t sleeper_main(void *p)
{
    sleeper_arg *s = (sleeper_arg *)p;

    t_apcs = s->apcs;
    __atomic_store_n(&s->status, xnative_sleep_until(s->deadline, s->flags), __ATOMIC_RELEASE);
    __atomic_store_n(&s->done, 1, __ATOMIC_RELEASE);
    return 0;
}

static void test_apcs(void)
{
    xnative_event *ev = xnative_event_create(1, 0);
    const unsigned user = XNATIVE_WAIT_ALERTABLE | XNATIVE_WAIT_USER_APC;
    apc_queue mine = { 0, 0 };
    uint64_t t0;

    t_apcs = &mine;
    /* this thread's own queue: the wait runs them and returns USER_APC without waiting */
    mine.pending = 2;
    CHECK(xnative_wait_one(ev, XNATIVE_INFINITE, user) == XNATIVE_STATUS_USER_APC, "own APCs end the wait");
    CHECK(mine.ran == 2 && mine.pending == 0, "both ran (%d)", mine.ran);
    /* NT's order: a signaled object first, the APCs stay queued */
    mine.pending = 1;
    xnative_event_set(ev);
    CHECK(xnative_wait_one(ev, XNATIVE_INFINITE, user) == XNATIVE_STATUS_WAIT_0, "object before APC");
    CHECK(mine.pending == 1 && mine.ran == 2, "APC still queued");
    CHECK(xnative_wait_one(ev, XNATIVE_INFINITE, user | XNATIVE_WAIT_APC_FIRST) == XNATIVE_STATUS_USER_APC,
          "APC_FIRST: the old bridge's order");
    CHECK(mine.ran == 3, "ran");
    xnative_event_reset(ev);
    /* a kernel-mode alertable wait (no USER_APC) doesn't run them */
    mine.pending = 1;
    t0 = now100();
    CHECK(xnative_wait_one(ev, in_ms(15), XNATIVE_WAIT_ALERTABLE) == XNATIVE_STATUS_TIMEOUT, "kernel-mode wait");
    check_timing(ms_since(t0), 15.0, "kernel-mode alertable wait with an APC queued");
    CHECK(mine.pending == 1, "not run");
    /* an alertable user-mode delay runs them at once */
    t0 = now100();
    CHECK(xnative_sleep_until(in_ms(1000), user) == XNATIVE_STATUS_USER_APC, "delay ended by APC");
    CHECK(ms_since(t0) < 2.0 && mine.ran == 4, "at once (%.3f ms)", ms_since(t0));
    t_apcs = NULL;

    /* another thread's queue: queued from here, noticed through xnative_thread_notify_apc */
    {
        apc_queue theirs = { 0, 0 };
        waiter_arg a;
        sleeper_arg s;
        xnative_thread *t;

        memset(&a, 0, sizeof(a));
        a.objs[0] = ev;
        a.count = 1;
        a.deadline = XNATIVE_INFINITE;
        a.flags = user;
        a.apcs = &theirs;
        t = xnative_thread_create(waiter_main, &a, 0);
        sleep_ms(30);
        CHECK(!LD(a.done), "waiting");
        xnative_thread_notify_apc(t);               /* a kick with nothing queued: it asks, finds none, waits on */
        sleep_ms(30);
        CHECK(!LD(a.done), "an empty kick doesn't end the wait");
        __atomic_store_n(&theirs.pending, 1, __ATOMIC_RELEASE);
        t0 = now100();
        xnative_thread_notify_apc(t);
        while (!__atomic_load_n(&a.done, __ATOMIC_ACQUIRE) && ms_since(t0) < 1000)
            xnative_yield();
        CHECK(LD(a.done) && LD(a.status) == XNATIVE_STATUS_USER_APC && theirs.ran == 1,
              "cross-thread APC: status 0x%x ran %d", a.status, theirs.ran);
        CHECK(join(t), "join");

        /* and an alertable sleep on another thread, ended by an alert */
        memset(&s, 0, sizeof(s));
        s.deadline = in_ms(2000);
        s.flags = XNATIVE_WAIT_ALERTABLE;
        t = xnative_thread_create(sleeper_main, &s, 0);
        sleep_ms(30);
        t0 = now100();
        xnative_thread_alert(t);
        while (!__atomic_load_n(&s.done, __ATOMIC_ACQUIRE) && ms_since(t0) < 1000)
            xnative_yield();
        CHECK(LD(s.done) && LD(s.status) == XNATIVE_STATUS_ALERTED, "alert ended the delay (0x%x)", LD(s.status));
        CHECK(join(t), "join");
    }
    xnative_object_release(ev);
}

/* ---- 6. mutants ------------------------------------------------------------------------------------------------- */

typedef struct mutant_arg {
    xnative_mutant *m;
    int mode;                                       /* 0 try release, 1 take and end holding it, 2 poll */
    volatile uint32_t result;
} mutant_arg;

static uint32_t mutant_main(void *p)
{
    mutant_arg *a = (mutant_arg *)p;

    if (a->mode == 0)
        a->result = xnative_mutant_release(a->m, 0, NULL);
    else if (a->mode == 1)
        a->result = xnative_wait_one(a->m, XNATIVE_INFINITE, 0);
    else
        a->result = xnative_wait_one(a->m, XNATIVE_POLL, 0);
    return 0;
}

static uint32_t run_mutant(xnative_mutant *m, int mode)
{
    mutant_arg a = { m, mode, 0xFFFFFFFFu };
    xnative_thread *t = xnative_thread_create(mutant_main, &a, 0);

    CHECK(join(t), "join mutant thread");
    return a.result;
}

static void test_mutants(void)
{
    xnative_mutant *m = xnative_mutant_create(0), *owned = xnative_mutant_create(1);
    xnative_event *never = xnative_event_create(0, 0);
    int32_t prev = 99;

    CHECK(xnative_object_signal_state(m) == 1, "free mutant state 1");
    CHECK(xnative_wait_one(m, XNATIVE_POLL, 0) == 0 && xnative_object_signal_state(m) == 0, "taken: 0");
    CHECK(xnative_wait_one(m, XNATIVE_POLL, 0) == 0 && xnative_object_signal_state(m) == -1, "recursion: -1");
    CHECK(run_mutant(m, 0) == XNATIVE_STATUS_MUTANT_NOT_OWNED, "release by another thread refused");
    CHECK(run_mutant(m, 2) == XNATIVE_STATUS_TIMEOUT, "another thread can't take it");
    CHECK(xnative_mutant_release(m, 0, &prev) == 0 && prev == -1, "release one level (prev %d)", prev);
    CHECK(run_mutant(m, 2) == XNATIVE_STATUS_TIMEOUT, "still owned once");
    CHECK(xnative_mutant_release(m, 0, &prev) == 0 && prev == 0, "last level");
    CHECK(xnative_object_signal_state(m) == 1, "free");
    CHECK(xnative_mutant_release(m, 0, NULL) == XNATIVE_STATUS_MUTANT_NOT_OWNED, "release of a free mutant");
    CHECK(run_mutant(owned, 2) == XNATIVE_STATUS_TIMEOUT, "created owned");
    CHECK(xnative_mutant_release(owned, 0, NULL) == 0, "creator releases it");

    /* a thread that ends holding it: the next owner hears ABANDONED */
    CHECK(run_mutant(m, 1) == 0, "the thread took it and ended");
    {
        xnative_object *objs[2] = { never, m };
        const uint32_t st = xnative_wait(objs, 2, 0, in_ms(1000), 0);

        CHECK(st == XNATIVE_STATUS_ABANDONED_WAIT_0 + 1, "abandoned at index 1: 0x%x", st);
        CHECK(xnative_wait_one(m, XNATIVE_POLL, 0) == 0, "the next take (recursive) is plain");
        xnative_mutant_release(m, 0, NULL);
        xnative_mutant_release(m, 0, NULL);
    }
    /* hand-off to a thread waiting on it */
    {
        waiter_arg a;
        xnative_thread *t;

        xnative_wait_one(m, XNATIVE_POLL, 0);
        t = start_waiter(&a, m, NULL);
        a.release_mutant = 1;
        sleep_ms(30);
        CHECK(!LD(a.done), "blocked while owned");
        xnative_mutant_release(m, 0, NULL);
        CHECK(join(t) && LD(a.status) == 0, "the waiter got it");
        CHECK(xnative_object_signal_state(m) == 1, "and released it");
    }
    xnative_object_release(m);
    xnative_object_release(owned);
    xnative_object_release(never);
}

/* ---- 7. critical sections --------------------------------------------------------------------------------------- */

typedef struct cs_arg {
    xnative_cs *cs;
    long *counter;
    int loops;
    volatile uint32_t got;
} cs_arg;

static uint32_t cs_try_main(void *p)
{
    cs_arg *a = (cs_arg *)p;

    a->got = xnative_cs_try_enter(a->cs);
    if (a->got)
        xnative_cs_leave(a->cs);
    else
        a->got = 1000u + (uint32_t)xnative_cs_leave(a->cs);   /* 999: not the owner */
    return 0;
}

static uint32_t cs_count_main(void *p)
{
    cs_arg *a = (cs_arg *)p;
    int i;

    for (i = 0; i < a->loops; i++) {
        xnative_cs_enter(a->cs);
        xnative_cs_enter(a->cs);                    /* recursive, as XAPI nests them */
        (*a->counter)++;
        xnative_cs_leave(a->cs);
        xnative_cs_leave(a->cs);
    }
    return 0;
}

static void test_critical_sections(void)
{
    xnative_cs *cs = xnative_cs_create();
    cs_arg a;
    xnative_thread *t[4];
    long counter = 0;
    int i;

    CHECK(xnative_cs_enter(cs) == 1 && xnative_cs_enter(cs) == 2 && xnative_cs_try_enter(cs) == 3, "recursion");
    CHECK(xnative_cs_recursion(cs) == 3 && xnative_cs_owned_by_caller(cs), "owner and depth");
    memset(&a, 0, sizeof(a));
    a.cs = cs;
    t[0] = xnative_thread_create(cs_try_main, &a, 0);
    CHECK(join(t[0]) && a.got == 999, "another thread: try fails, leave refused (%u)", a.got);
    CHECK(xnative_cs_leave(cs) == 2 && xnative_cs_leave(cs) == 1 && xnative_cs_leave(cs) == 0, "unwinds");
    CHECK(xnative_cs_leave(cs) == -1, "leave when free");
    t[0] = xnative_thread_create(cs_try_main, &a, 0);
    CHECK(join(t[0]) && a.got == 1, "free: another thread takes it");

    {
        const int before = blocks_seen;
        cs_arg c[4];

        for (i = 0; i < 4; i++) {
            c[i].cs = cs;
            c[i].counter = &counter;
            c[i].loops = 200000;
            t[i] = xnative_thread_create(cs_count_main, &c[i], 0);
        }
        for (i = 0; i < 4; i++)
            CHECK(join(t[i]), "join counter thread");
        CHECK(counter == 800000, "4 x 200000 under contention: %ld", counter);
        printf("  critical section: %d blocks under contention (the before_block hook)\n", blocks_seen - before);
    }
    xnative_cs_destroy(cs);
}

/* ---- 8. timers and DPCs ----------------------------------------------------------------------------------------- */

static volatile uintptr_t dpc_last_arg1;
static void count_dpc(xnative_dpc *d, void *ctx, uintptr_t a1, uintptr_t a2)
{
    (void)d; (void)a2;
    __atomic_add_fetch((volatile int *)ctx, 1, __ATOMIC_RELAXED);
    dpc_last_arg1 = a1;
}

static void test_timers(void)
{
    xnative_timer *nt = xnative_timer_create(0), *st = xnative_timer_create(1);
    volatile int ticks = 0;
    xnative_dpc *dpc = xnative_dpc_create(count_dpc, (void *)&ticks);
    uint64_t t0;
    int i, n;

    /* one-shot notification timer */
    {
        volatile uint8_t ins = 7;
        volatile int32_t sig = 7;

        xnative_timer_set_inserted_mirror(nt, &ins);
        xnative_object_set_mirror(nt, &sig);
        xnative_timer_set(nt, in_ms(20), 0, NULL);
        CHECK(LD(ins) == 1 && LD(sig) == 0, "mirrors: armed, clear");
        xnative_wait_one(nt, in_ms(1000), 0);
        CHECK(LD(ins) == 0 && LD(sig) == 1, "mirrors after expiry: %d %d", LD(ins), LD(sig));
        xnative_timer_set_inserted_mirror(nt, NULL);
        xnative_object_set_mirror(nt, NULL);
    }
    for (i = 0; i < 3; i++) {
        t0 = now100();
        CHECK(xnative_timer_set(nt, in_ms(30), 0, NULL) == 0, "not armed before");
        CHECK(xnative_object_signal_state(nt) == 0 && xnative_timer_armed(nt), "set: armed and clear");
        CHECK(xnative_wait_one(nt, in_ms(1000), 0) == 0, "expired");
        check_timing(ms_since(t0), 30.0, "one-shot timer");
        CHECK(!xnative_timer_armed(nt) && xnative_object_signal_state(nt) == 1, "fired once, stays signaled");
        CHECK(xnative_wait_one(nt, XNATIVE_POLL, 0) == 0, "notification: still signaled");
    }
    CHECK(xnative_timer_set(nt, in_ms(500), 0, NULL) == 0 && xnative_timer_set(nt, in_ms(500), 0, NULL) == 1,
          "re-set reports armed");
    CHECK(xnative_timer_cancel(nt) == 1 && xnative_timer_cancel(nt) == 0, "cancel reports armed once");

    /* already due: expires inside the set */
    xnative_timer_set(nt, XNATIVE_POLL, 0, NULL);
    CHECK(xnative_object_signal_state(nt) == 1, "a past deadline expires at once");

    /* periodic 10 ms with a DPC: no drift over 400 ms */
    t0 = now100();
    xnative_timer_set(nt, t0 + 10 * MS, 10 * MS, dpc);
    xnative_sleep_until(t0 + 405 * MS, 0);
    n = LD(ticks);
    CHECK(n >= 39 && n <= 41, "periodic 10 ms for 405 ms: %d DPCs, want 40", n);
    CHECK(xnative_timer_cancel(nt) == 1, "cancel periodic");
    sleep_ms(50);
    CHECK(LD(ticks) - n <= 1, "stopped after cancel (%d more)", LD(ticks) - n);

    /* synchronization timer: one waiter per expiry */
    {
        waiter_arg a[2];
        xnative_thread *t[2];
        volatile int woke = 0;

        t[0] = start_waiter(&a[0], st, &woke);
        t[1] = start_waiter(&a[1], st, &woke);
        sleep_ms(20);
        xnative_timer_set(st, in_ms(20), 0, NULL);
        sleep_ms(60);
        CHECK(LD(woke) == 1 && xnative_object_signal_state(st) == 0, "sync timer woke %d, want 1", LD(woke));
        xnative_timer_set(st, in_ms(10), 0, NULL);
        sleep_ms(50);
        CHECK(LD(woke) == 2, "second expiry woke the other (%d)", LD(woke));
        CHECK(join(t[0]) && join(t[1]), "join");
    }

    /* the DPC queue: insert twice, remove, drain on this thread (the gate keeps the service thread off it) */
    {
        volatile int runs = 0;
        xnative_dpc *d = xnative_dpc_create(count_dpc, (void *)&runs);

        volatile uint8_t inserted = 7;

        xnative_dpc_set_mirror(d, &inserted);
        CHECK(inserted == 0, "mirror: not queued");
        __atomic_store_n(&gate_closed, 1, __ATOMIC_RELEASE);
        CHECK(xnative_dpc_insert(d, 11, 0) == 1 && xnative_dpc_insert(d, 22, 0) == 0, "second insert refused");
        CHECK(LD(inserted) == 1, "mirror: queued");
        CHECK(xnative_dpc_remove(d) == 1 && xnative_dpc_remove(d) == 0, "remove once");
        CHECK(LD(inserted) == 0, "mirror: removed");
        CHECK(xnative_dpc_insert(d, 33, 0) == 1, "insert again");
        sleep_ms(20);
        CHECK(LD(runs) == 0, "gate closed: the service thread left it queued");
        CHECK(xnative_dpc_drain(0) == 1 && LD(runs) == 1 && dpc_last_arg1 == 33, "drained here with its argument");
        CHECK(LD(inserted) == 0, "mirror: cleared when it ran");
        __atomic_store_n(&gate_closed, 0, __ATOMIC_RELEASE);
        xnative_dpc_insert(d, 44, 0);
        t0 = now100();
        while (LD(runs) < 2 && ms_since(t0) < 1000)
            xnative_yield();
        CHECK(LD(runs) == 2, "gate open: the service thread ran it");
        /* a DPC queued while the gate is closed runs once it opens (the 1 ms retry) */
        __atomic_store_n(&gate_closed, 1, __ATOMIC_RELEASE);
        xnative_dpc_insert(d, 55, 0);
        sleep_ms(10);
        __atomic_store_n(&gate_closed, 0, __ATOMIC_RELEASE);
        t0 = now100();
        while (LD(runs) < 3 && ms_since(t0) < 1000)
            xnative_yield();
        CHECK(LD(runs) == 3 && ms_since(t0) < SLACK_MS, "ran within the retry (%.3f ms)", ms_since(t0));
        xnative_dpc_destroy(d);
    }
    xnative_dpc_destroy(dpc);
    xnative_object_release(nt);
    xnative_object_release(st);
}

/* ---- 9. threads ------------------------------------------------------------------------------------------------- */

static uint32_t returns_seven(void *p) { (void)p; sleep_ms(10); return 7; }
static void deep_exit(int depth)                    /* exits from a few calls down, never returns there */
{
    if (depth < 0)
        return;
    if (depth)
        deep_exit(depth - 1);
    else
        xnative_thread_exit(9);
}
static uint32_t exits_nine(void *p) { (void)p; deep_exit(5); return 1; }

static void test_threads(void)
{
    xnative_thread *a = xnative_thread_create(returns_seven, NULL, 0);
    xnative_thread *b = xnative_thread_create(exits_nine, NULL, 256 * 1024);
    uint32_t st = 0;

    CHECK(a && b, "created");
    CHECK(!xnative_thread_exit_status(a, &st), "still running");
    CHECK(xnative_thread_id(a) && xnative_thread_id(b) && xnative_thread_id(a) != xnative_thread_id(b), "ids");
    CHECK(xnative_wait_one(a, in_ms(1000), 0) == 0 && xnative_thread_exit_status(a, &st) && st == 7, "returned 7");
    CHECK(xnative_wait_one(b, in_ms(1000), 0) == 0 && xnative_thread_exit_status(b, &st) && st == 9, "exit(9)");
    CHECK(xnative_object_signal_state(a) == 1, "signaled");
    xnative_object_release(a);
    xnative_object_release(b);
}

/* ---- 10. mirrors ------------------------------------------------------------------------------------------------ */

static void test_mirrors(void)
{
    volatile int32_t slot = -5, mslot = -5, sslot = -5;
    xnative_event *ev = xnative_event_create(0, 0);
    xnative_mutant *m = xnative_mutant_create(0);
    xnative_semaphore *s = xnative_semaphore_create(2, 4);
    waiter_arg a;
    xnative_thread *t;

    xnative_object_set_mirror(ev, &slot);
    xnative_object_set_mirror(m, &mslot);
    xnative_object_set_mirror(s, &sslot);
    CHECK(slot == 0 && mslot == 1 && sslot == 2, "mirrors take the state at once");
    xnative_event_set(ev);
    CHECK(slot == 1, "set");
    xnative_wait_one(ev, XNATIVE_POLL, 0);
    CHECK(slot == 0, "consumed by a wait");
    t = start_waiter(&a, ev, NULL);
    sleep_ms(30);
    xnative_event_set(ev);
    CHECK(slot == 0, "set with a waiter: consumed inside the set, slot 0 when it returns");
    CHECK(join(t) && LD(a.status) == 0, "the waiter got it");
    /* the game stores 1 / 0 itself (XDK code resets an event by storing 0) */
    t = start_waiter(&a, ev, NULL);
    sleep_ms(30);
    slot = 1;
    xnative_object_adopt_mirror(ev);
    CHECK(join(t) && LD(a.status) == 0 && slot == 0, "adopted a stored 1: the waiter took it");
    xnative_event_set(ev);
    slot = 0;
    xnative_object_adopt_mirror(ev);
    CHECK(xnative_object_signal_state(ev) == 0, "adopted a stored 0");
    xnative_wait_one(m, XNATIVE_POLL, 0);
    xnative_wait_one(m, XNATIVE_POLL, 0);
    CHECK(mslot == -1, "mutant owned twice: -1 (%d)", mslot);
    xnative_mutant_release(m, 0, NULL);
    xnative_mutant_release(m, 0, NULL);
    CHECK(mslot == 1, "free again");
    xnative_wait_one(s, XNATIVE_POLL, 0);
    CHECK(sslot == 1, "semaphore count");
    xnative_object_release(ev);
    xnative_object_release(m);
    xnative_object_release(s);
}

/* ---- 11. stress ------------------------------------------------------------------------------------------------- */

enum { QSIZE = 16, ITEMS = 100000 };
typedef struct queue {
    xnative_semaphore *empty, *full;
    xnative_cs *cs;
    int buf[QSIZE], head, tail;
    long long sum;
    volatile int failures;
} queue;

static uint32_t producer_main(void *p)
{
    queue *q = (queue *)p;
    int i;

    for (i = 1; i <= ITEMS; i++) {
        if (xnative_wait_one(q->empty, in_ms(5000), 0) != 0) {
            q->failures++;
            return 1;
        }
        xnative_cs_enter(q->cs);
        q->buf[q->tail] = i;
        q->tail = (q->tail + 1) % QSIZE;
        xnative_cs_leave(q->cs);
        xnative_semaphore_release(q->full, 1, NULL);
    }
    return 0;
}

static uint32_t consumer_main(void *p)
{
    queue *q = (queue *)p;
    int i;

    for (i = 0; i < ITEMS; i++) {
        int v;

        if (xnative_wait_one(q->full, in_ms(5000), 0) != 0) {
            q->failures++;
            return 1;
        }
        xnative_cs_enter(q->cs);
        v = q->buf[q->head];
        q->head = (q->head + 1) % QSIZE;
        q->sum += v;
        xnative_cs_leave(q->cs);
        xnative_semaphore_release(q->empty, 1, NULL);
    }
    return 0;
}

typedef struct pingpong {
    xnative_event *ping, *pong;
    int rounds;
    volatile int failures;
} pingpong;

static uint32_t ponger_main(void *p)
{
    pingpong *pp = (pingpong *)p;
    int i;

    for (i = 0; i < pp->rounds; i++) {
        if (xnative_wait_one(pp->ping, in_ms(5000), 0) != 0) {
            pp->failures++;
            return 1;
        }
        xnative_event_set(pp->pong);
    }
    return 0;
}

static void test_stress(void)
{
    queue q;
    pingpong pp;
    xnative_thread *t[4];
    uint64_t t0 = now100();
    int i;

    memset(&q, 0, sizeof(q));
    q.empty = xnative_semaphore_create(QSIZE, QSIZE);
    q.full = xnative_semaphore_create(0, QSIZE);
    q.cs = xnative_cs_create();
    t[0] = xnative_thread_create(producer_main, &q, 0);
    t[1] = xnative_thread_create(producer_main, &q, 0);
    t[2] = xnative_thread_create(consumer_main, &q, 0);
    t[3] = xnative_thread_create(consumer_main, &q, 0);
    for (i = 0; i < 4; i++)
        CHECK(xnative_wait_one(t[i], in_ms(60000), 0) == 0, "stress thread %d ended", i);
    CHECK(q.failures == 0 && q.sum == 2LL * ITEMS * (ITEMS + 1) / 2, "2 producers x 2 consumers x %d: sum %lld",
          ITEMS, q.sum);
    printf("  producer/consumer: %d items through a 16-slot queue in %.0f ms\n", 2 * ITEMS, ms_since(t0));
    for (i = 0; i < 4; i++)
        xnative_object_release(t[i]);

    pp.ping = xnative_event_create(0, 0);
    pp.pong = xnative_event_create(0, 0);
    pp.rounds = 50000;
    pp.failures = 0;
    t0 = now100();
    t[0] = xnative_thread_create(ponger_main, &pp, 0);
    for (i = 0; i < pp.rounds; i++) {
        xnative_event_set(pp.ping);
        if (xnative_wait_one(pp.pong, in_ms(5000), 0) != 0) {
            pp.failures++;
            break;
        }
    }
    CHECK(xnative_wait_one(t[0], in_ms(5000), 0) == 0 && pp.failures == 0, "ping-pong: no lost wake-up");
    printf("  ping-pong: %d round trips in %.0f ms (%.1f us each)\n", pp.rounds, ms_since(t0),
           ms_since(t0) * 1000.0 / pp.rounds);
    xnative_object_release(t[0]);
    xnative_object_release(pp.ping);
    xnative_object_release(pp.pong);
    xnative_object_release(q.empty);
    xnative_object_release(q.full);
    xnative_cs_destroy(q.cs);
}

int main(void)
{
    xnative_sync_hooks hooks;
    const char *slack = getenv("XNATIVE_TEST_SLACK_MS");

    if (slack && atof(slack) > 0)
        SLACK_MS = atof(slack);
    memset(&hooks, 0, sizeof(hooks));
    hooks.before_block = hook_before_block;
    hooks.apc_pending = hook_apc_pending;
    hooks.apc_run = hook_apc_run;
    hooks.dpc_gate_try_enter = hook_gate_try_enter;
    hooks.dpc_gate_leave = hook_gate_leave;
    xnative_sync_set_hooks(&hooks);

    printf("events\n");          test_auto_reset(); test_manual_reset(); test_pulse();
    printf("semaphores\n");      test_semaphore();
    printf("wait-all/any\n");    test_wait_all_any();
    printf("timeouts\n");        test_timeouts();
    printf("alerts\n");          test_alerts();
    printf("APCs\n");            test_apcs();
    printf("mutants\n");         test_mutants();
    printf("critical sections\n"); test_critical_sections();
    printf("timers and DPCs\n"); test_timers();
    printf("threads\n");         test_threads();
    printf("mirrors\n");         test_mirrors();
    printf("stress\n");          test_stress();
    CHECK(blocks_seen > 0, "the before_block hook ran");

    printf("worst lateness of a timed wait: %.3f ms (bound %.1f ms, never early)\n", worst_late_ms, SLACK_MS);
    if (failures) {
        printf("xnative_sync_test: %d of %d checks FAILED\n", failures, checks);
        return 1;
    }
    printf("xnative_sync_test: %d checks, all passed\n", checks);
    return 0;
}
