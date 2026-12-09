/* xnative_sync.c: native threads and synchronization for the original Xbox ports (xplat/xnative_sync.h).
 * [waw-decomp/bro1-native1] 2026-12-01. Plain C11 with the gcc/clang __atomic builtins (as xnative_clock.h).
 *
 * One dispatcher lock (g_lock) guards every dispatcher object, every wait list, the timer list and the DPC queue: the
 * NT design (the Xbox kernel's dispatcher lock is "raise to DISPATCH_LEVEL on one CPU"). Each thread sleeps on its
 * own condition variable, bound to g_lock; a signal hands the object to the waiters it satisfies under the lock
 * (wait_test, NT's KiWaitTest) and wakes exactly those threads. Critical sections are separate, per-object locks,
 * because they are the hot path (1,480 enters per load in BRO) and can't be waited on with other objects.
 *
 * POSIX: pthread mutex + per-thread pthread_cond on CLOCK_MONOTONIC (the clock xnative_monotonic_100ns reads), so a
 * deadline is the same number in both; macOS has no clock attribute and waits relative. Windows: SRWLOCK +
 * CONDITION_VARIABLE (a timed wait rounds up to whole milliseconds and is as precise as the system timer: 1 ms after
 * xplat_request_fine_timer), and a high-resolution waitable timer for the plain sleep. */
#if defined(_WIN32)
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <process.h>
#else
#ifndef _GNU_SOURCE
#define _GNU_SOURCE   /* clock_nanosleep, pthread_condattr_setclock */
#endif
#include <errno.h>
#include <limits.h>
#include <pthread.h>
#include <sched.h>
#include <time.h>
#include <unistd.h>
#endif

#include <stdlib.h>
#include <string.h>

#include "xplat/xnative_clock.h"
#include "xplat/xnative_sync.h"

/* ---- the platform's lock, condition variable and thread-local slot ---------------------------------------------- */

#if defined(_WIN32)
typedef SRWLOCK plat_mutex;
typedef CONDITION_VARIABLE plat_cond;
#define PLAT_MUTEX_INIT SRWLOCK_INIT
static void plat_lock(plat_mutex *m) { AcquireSRWLockExclusive(m); }
static void plat_unlock(plat_mutex *m) { ReleaseSRWLockExclusive(m); }
static int plat_trylock(plat_mutex *m) { return TryAcquireSRWLockExclusive(m) != 0; }
static void plat_mutex_init(plat_mutex *m) { InitializeSRWLock(m); }
static void plat_mutex_destroy(plat_mutex *m) { (void)m; }
static void plat_cond_init(plat_cond *c) { InitializeConditionVariable(c); }
static void plat_cond_destroy(plat_cond *c) { (void)c; }
static void plat_cond_signal(plat_cond *c) { WakeConditionVariable(c); }
/* Sleeps on c (m held) until woken or deadline; may return early (spurious), never reports which. */
static void plat_cond_wait_until(plat_cond *c, plat_mutex *m, uint64_t deadline)
{
    DWORD ms = INFINITE;

    if (deadline != XNATIVE_INFINITE) {
        const uint64_t now = xnative_monotonic_100ns();
        const uint64_t left = deadline > now ? deadline - now : 0;
        const uint64_t up = (left + 9999u) / 10000u;            /* whole ms, rounded up: never early */

        ms = up >= 0xFFFFFFF0u ? 0xFFFFFFF0u : (DWORD)up;
    }
    SleepConditionVariableSRW(c, m, ms, 0);
}
#else
typedef pthread_mutex_t plat_mutex;
typedef pthread_cond_t plat_cond;
#define PLAT_MUTEX_INIT PTHREAD_MUTEX_INITIALIZER
static void plat_lock(plat_mutex *m) { pthread_mutex_lock(m); }
static void plat_unlock(plat_mutex *m) { pthread_mutex_unlock(m); }
static int plat_trylock(plat_mutex *m) { return pthread_mutex_trylock(m) == 0; }
static void plat_mutex_init(plat_mutex *m) { pthread_mutex_init(m, NULL); }
static void plat_mutex_destroy(plat_mutex *m) { pthread_mutex_destroy(m); }
static void plat_cond_init(plat_cond *c)
{
    pthread_condattr_t a;

    pthread_condattr_init(&a);
#if !defined(__APPLE__)
    pthread_condattr_setclock(&a, CLOCK_MONOTONIC);           /* the clock deadlines are on */
#endif
    pthread_cond_init(c, &a);
    pthread_condattr_destroy(&a);
}
static void plat_cond_destroy(plat_cond *c) { pthread_cond_destroy(c); }
static void plat_cond_signal(plat_cond *c) { pthread_cond_signal(c); }
static void plat_cond_wait_until(plat_cond *c, plat_mutex *m, uint64_t deadline)
{
    struct timespec ts;

    if (deadline == XNATIVE_INFINITE) {
        pthread_cond_wait(c, m);
        return;
    }
#if defined(__APPLE__)
    {
        const uint64_t now = xnative_monotonic_100ns();
        const uint64_t left = deadline > now ? deadline - now : 0;

        ts.tv_sec = (time_t)(left / 10000000u);
        ts.tv_nsec = (long)(left % 10000000u) * 100;
        pthread_cond_timedwait_relative_np(c, m, &ts);
    }
#else
    ts.tv_sec = (time_t)(deadline / 10000000u);
    ts.tv_nsec = (long)(deadline % 10000000u) * 100;
    pthread_cond_timedwait(c, m, &ts);
#endif
}
#endif

/* ---- objects ---------------------------------------------------------------------------------------------------- */

enum object_kind {
    KIND_EVENT_NOTIFICATION,
    KIND_EVENT_SYNCHRONIZATION,
    KIND_SEMAPHORE,
    KIND_MUTANT,
    KIND_TIMER_NOTIFICATION,
    KIND_TIMER_SYNCHRONIZATION,
    KIND_THREAD
};

struct thread_rec;
struct waiter;

/* One object a waiting thread waits on: linked into that object's wait list while the thread sleeps. */
typedef struct wait_block {
    struct wait_block *next, *prev;
    struct waiter *waiter;
    xnative_object *object;
    unsigned index;
    int linked;
} wait_block;

/* A thread's wait in progress (on its stack). done/status are written by the thread that satisfies it. */
typedef struct waiter {
    struct thread_rec *thread;
    wait_block *blocks;
    unsigned count;
    int wait_all;
    int done;
    uint32_t status;
} waiter;

struct xnative_object {
    int kind;
    int32_t signal_state;
    int32_t limit;                                  /* semaphore */
    int32_t refs;                                   /* under g_lock */
    wait_block *wait_head, *wait_tail;              /* FIFO: the order the waits started */
    volatile int32_t *mirror;
    /* mutant */
    struct thread_rec *owner;
    int abandoned;
    xnative_object *owned_next, *owned_prev;        /* in the owner's list */
    /* timer */
    int armed;
    uint64_t due, period;
    xnative_dpc *dpc;
    xnative_object *timer_next, *timer_prev;
    volatile uint8_t *inserted_mirror;              /* the guest KTIMER's Header.Inserted */
};

/* A thread: its dispatcher object first, so a thread_rec * is an xnative_object *. */
typedef struct thread_rec {
    xnative_object obj;
    plat_cond cond;                                 /* this thread sleeps here, bound to g_lock */
    uint32_t id;
    int alerted, apc_kick;
    waiter *waiting;
    unsigned wait_flags;
    xnative_object *owned_mutants;
    int ended;
    uint32_t exit_status;
    xnative_thread_routine routine;
    void *arg;
    int ours;                                       /* started by xnative_thread_create */
#if defined(_WIN32)
    HANDLE sleep_timer;
#endif
} thread_rec;

struct xnative_dpc {
    xnative_dpc_routine routine;
    void *context;
    uintptr_t arg1, arg2;
    int queued, running;
    xnative_dpc *next, *prev;
    volatile uint8_t *inserted_mirror;              /* the guest KDPC's Inserted */
};

struct xnative_cs {
    plat_mutex lock;
    uintptr_t owner;                                /* the owner's thread key; 0 free */
    uint32_t recursion;
};

static plat_mutex g_lock = PLAT_MUTEX_INIT;         /* the dispatcher lock */
static xnative_sync_hooks g_hooks;
static uint32_t g_next_thread_id;

static xnative_object *g_timers;                    /* armed timers */
static xnative_dpc *g_dpc_head, *g_dpc_tail;
static plat_cond g_service_cond;
static int g_service_kick;

/* ---- thread-local: the calling thread's record ------------------------------------------------------------------ */

static _Thread_local thread_rec *t_self;
static _Thread_local char t_cs_key;                 /* its address names the thread for critical sections */

static void thread_finish(thread_rec *r, uint32_t status, int clear_slot);

#if defined(_WIN32)
static DWORD g_fls = FLS_OUT_OF_INDEXES;
static INIT_ONCE g_fls_once = INIT_ONCE_STATIC_INIT;
static VOID WINAPI fls_thread_end(PVOID p)          /* a thread this layer didn't start has ended */
{
    if (p)
        thread_finish((thread_rec *)p, 0, 0);
}
static BOOL CALLBACK fls_init(PINIT_ONCE o, PVOID p, PVOID *c)
{
    (void)o; (void)p; (void)c;
    g_fls = FlsAlloc(fls_thread_end);
    return TRUE;
}
static void slot_set(thread_rec *r)
{
    InitOnceExecuteOnce(&g_fls_once, fls_init, NULL, NULL);
    if (g_fls != FLS_OUT_OF_INDEXES)
        FlsSetValue(g_fls, r);
}
#else
static pthread_key_t g_key;
static pthread_once_t g_key_once = PTHREAD_ONCE_INIT;
static void key_thread_end(void *p)
{
    if (p)
        thread_finish((thread_rec *)p, 0, 0);
}
static void key_init(void) { pthread_key_create(&g_key, key_thread_end); }
static void slot_set(thread_rec *r)
{
    pthread_once(&g_key_once, key_init);
    pthread_setspecific(g_key, r);
}
#endif

static thread_rec *rec_alloc(void)
{
    thread_rec *r = (thread_rec *)calloc(1, sizeof(*r));

    if (!r)
        return NULL;
    r->obj.kind = KIND_THREAD;
    r->obj.refs = 1;
    plat_cond_init(&r->cond);
    r->id = __atomic_add_fetch(&g_next_thread_id, 1, __ATOMIC_RELAXED);
    return r;
}

static thread_rec *rec_current(void)
{
    thread_rec *r = t_self;

    if (r)
        return r;
    r = rec_alloc();
    if (!r)
        abort();                                    /* a thread that can't wait can't go on */
    t_self = r;
    slot_set(r);
    return r;
}

/* ---- under g_lock: signal state, wait lists, satisfying waits --------------------------------------------------- */

static void mirror_store(xnative_object *o)
{
    if (o->mirror)
        __atomic_store_n(o->mirror, o->signal_state, __ATOMIC_RELEASE);
}

static void wait_link(wait_block *b)
{
    xnative_object *o = b->object;

    b->next = NULL;
    b->prev = o->wait_tail;
    if (o->wait_tail)
        o->wait_tail->next = b;
    else
        o->wait_head = b;
    o->wait_tail = b;
    b->linked = 1;
}

static void wait_unlink(wait_block *b)
{
    xnative_object *o = b->object;

    if (!b->linked)
        return;
    if (b->prev)
        b->prev->next = b->next;
    else
        o->wait_head = b->next;
    if (b->next)
        b->next->prev = b->prev;
    else
        o->wait_tail = b->prev;
    b->linked = 0;
}

static void owned_link(thread_rec *t, xnative_object *m)
{
    m->owned_prev = NULL;
    m->owned_next = t->owned_mutants;
    if (t->owned_mutants)
        t->owned_mutants->owned_prev = m;
    t->owned_mutants = m;
}

static void owned_unlink(thread_rec *t, xnative_object *m)
{
    if (m->owned_prev)
        m->owned_prev->owned_next = m->owned_next;
    else if (t->owned_mutants == m)
        t->owned_mutants = m->owned_next;
    if (m->owned_next)
        m->owned_next->owned_prev = m->owned_prev;
    m->owned_next = m->owned_prev = NULL;
}

/* Whether thread t's wait on o would be satisfied now. */
static int can_take(const xnative_object *o, const thread_rec *t)
{
    if (o->kind == KIND_MUTANT)
        return o->signal_state > 0 || o->owner == t;
    return o->signal_state > 0;
}

/* Thread t's wait takes o (NT's KiWaitSatisfy*). 1 when it took an abandoned mutant. */
static int take(xnative_object *o, thread_rec *t)
{
    int abandoned = 0;

    switch (o->kind) {
    case KIND_EVENT_SYNCHRONIZATION:
    case KIND_TIMER_SYNCHRONIZATION:
        o->signal_state = 0;
        break;
    case KIND_SEMAPHORE:
        o->signal_state--;
        break;
    case KIND_MUTANT:
        o->signal_state--;
        if (o->signal_state == 0) {                 /* it was free: t owns it now */
            o->owner = t;
            owned_link(t, o);
            abandoned = o->abandoned;
            o->abandoned = 0;
        }
        break;
    default:                                        /* notification event/timer, thread: stay signaled */
        break;
    }
    mirror_store(o);
    return abandoned;
}

static void finish_wait(waiter *w, uint32_t status)
{
    unsigned i;

    for (i = 0; i < w->count; i++)
        wait_unlink(&w->blocks[i]);
    w->done = 1;
    w->status = status;
    plat_cond_signal(&w->thread->cond);
}

/* o's state rose: satisfy the waits it can, oldest first (NT's KiWaitTest). A wait-any takes o; a wait-all takes all
 * of its objects, and only when all of them can be taken at once. Stops when o can satisfy nobody more. */
static void wait_test(xnative_object *o)
{
    while (o->signal_state > 0) {
        wait_block *b;
        int satisfied = 0;

        for (b = o->wait_head; b; b = b->next) {
            waiter *w = b->waiter;

            if (!w->wait_all) {
                const int abandoned = take(o, w->thread);

                finish_wait(w, XNATIVE_STATUS_WAIT_0 + b->index + (abandoned ? XNATIVE_STATUS_ABANDONED_WAIT_0 : 0));
                satisfied = 1;
                break;
            } else {
                unsigned i;
                int all = 1, abandoned = 0;

                for (i = 0; i < w->count && all; i++)
                    all = can_take(w->blocks[i].object, w->thread);
                if (!all)
                    continue;
                for (i = 0; i < w->count; i++)
                    abandoned |= take(w->blocks[i].object, w->thread);
                finish_wait(w, abandoned ? XNATIVE_STATUS_ABANDONED_WAIT_0 : XNATIVE_STATUS_WAIT_0);
                satisfied = 1;
                break;
            }
        }
        if (!satisfied)
            break;                                  /* the rest wait for other objects too */
    }
}

/* ---- the service thread: timer expiries and queued DPCs --------------------------------------------------------- */

static void byte_mirror(volatile uint8_t *slot, int v)
{
    if (slot)
        __atomic_store_n(slot, (uint8_t)v, __ATOMIC_RELEASE);
}

static void service_kick(void)                      /* g_lock held */
{
    g_service_kick = 1;
    plat_cond_signal(&g_service_cond);
}

static void timer_unlink(xnative_object *t)
{
    if (!t->armed)
        return;
    if (t->timer_prev)
        t->timer_prev->timer_next = t->timer_next;
    else
        g_timers = t->timer_next;
    if (t->timer_next)
        t->timer_next->timer_prev = t->timer_prev;
    t->timer_next = t->timer_prev = NULL;
    t->armed = 0;
    byte_mirror(t->inserted_mirror, 0);
}

static void timer_link(xnative_object *t)
{
    if (t->armed)
        return;
    t->timer_prev = NULL;
    t->timer_next = g_timers;
    if (g_timers)
        g_timers->timer_prev = t;
    g_timers = t;
    t->armed = 1;
    byte_mirror(t->inserted_mirror, 1);
}

static int dpc_insert_locked(xnative_dpc *d, uintptr_t a1, uintptr_t a2)
{
    if (d->queued)
        return 0;                                   /* NT: the first insert's arguments stand */
    d->arg1 = a1;
    d->arg2 = a2;
    d->next = NULL;
    d->prev = g_dpc_tail;
    if (g_dpc_tail)
        g_dpc_tail->next = d;
    else
        g_dpc_head = d;
    g_dpc_tail = d;
    d->queued = 1;
    byte_mirror(d->inserted_mirror, 1);
    return 1;
}

static void dpc_unlink_locked(xnative_dpc *d)
{
    if (!d->queued)
        return;
    if (d->prev)
        d->prev->next = d->next;
    else
        g_dpc_head = d->next;
    if (d->next)
        d->next->prev = d->prev;
    else
        g_dpc_tail = d->prev;
    d->next = d->prev = NULL;
    d->queued = 0;
    byte_mirror(d->inserted_mirror, 0);         /* NT clears it before the routine runs */
}

/* The timer's due time has come (NT: signal, wake waiters, queue the DPC, re-arm a periodic timer). */
static void timer_expire(xnative_object *t, uint64_t now)
{
    t->signal_state = 1;
    mirror_store(t);
    wait_test(t);
    if (t->dpc)
        dpc_insert_locked(t->dpc, 0, 0);
    if (t->period) {
        uint64_t next = t->due + t->period;

        if (next <= now)                            /* missed one or more: once now, next a period from now */
            next = now + t->period;
        t->due = next;
    } else {
        timer_unlink(t);
    }
}

static void service_loop(void)
{
    if (g_hooks.service_thread_start)
        g_hooks.service_thread_start();
    plat_lock(&g_lock);
    for (;;) {
        uint64_t now = xnative_monotonic_100ns(), next = XNATIVE_INFINITE;
        xnative_object *t, *t_next;
        int retry = 0;

        for (t = g_timers; t; t = t_next) {
            t_next = t->timer_next;
            if (t->due <= now)
                timer_expire(t, now);
        }
        while (g_dpc_head) {
            xnative_dpc *d;
            const int gated = g_hooks.dpc_gate_try_enter != NULL;

            if (gated) {
                int entered;

                plat_unlock(&g_lock);
                entered = g_hooks.dpc_gate_try_enter();
                plat_lock(&g_lock);
                if (!entered) {
                    retry = 1;                      /* a guest thread is at DISPATCH: look again in 1 ms */
                    break;
                }
                if (!g_dpc_head) {                  /* someone drained it meanwhile */
                    plat_unlock(&g_lock);
                    if (g_hooks.dpc_gate_leave)
                        g_hooks.dpc_gate_leave();
                    plat_lock(&g_lock);
                    break;
                }
            }
            d = g_dpc_head;
            dpc_unlink_locked(d);
            d->running++;
            plat_unlock(&g_lock);
            d->routine(d, d->context, d->arg1, d->arg2);
            if (gated && g_hooks.dpc_gate_leave)
                g_hooks.dpc_gate_leave();
            plat_lock(&g_lock);
            d->running--;
        }
        if (g_service_kick) {                       /* something changed while the lock was let go */
            g_service_kick = 0;
            continue;
        }
        for (t = g_timers; t; t = t->timer_next)
            if (t->due < next)
                next = t->due;
        if (retry && now + 10000u < next)
            next = now + 10000u;
        plat_cond_wait_until(&g_service_cond, &g_lock, next);
        g_service_kick = 0;
    }
}

#if defined(_WIN32)
static unsigned __stdcall service_main(void *p) { (void)p; service_loop(); return 0; }
static INIT_ONCE g_service_once = INIT_ONCE_STATIC_INIT;
static BOOL CALLBACK service_start(PINIT_ONCE o, PVOID p, PVOID *c)
{
    uintptr_t h;

    (void)o; (void)p; (void)c;
    plat_cond_init(&g_service_cond);
    h = _beginthreadex(NULL, 0, service_main, NULL, 0, NULL);
    if (h)
        CloseHandle((HANDLE)h);
    return TRUE;
}
static void service_ensure(void) { InitOnceExecuteOnce(&g_service_once, service_start, NULL, NULL); }
#else
static void *service_main(void *p) { (void)p; service_loop(); return NULL; }
static pthread_once_t g_service_once = PTHREAD_ONCE_INIT;
static void service_start(void)
{
    pthread_t th;
    pthread_attr_t a;

    plat_cond_init(&g_service_cond);
    pthread_attr_init(&a);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    pthread_create(&th, &a, service_main, NULL);
    pthread_attr_destroy(&a);
}
static void service_ensure(void) { pthread_once(&g_service_once, service_start); }
#endif

/* ---- deadlines -------------------------------------------------------------------------------------------------- */

uint64_t xnative_deadline_from_nt(int has_timeout, int64_t nt_timeout, uint64_t system_now)
{
    const uint64_t now = xnative_monotonic_100ns();

    if (!has_timeout)
        return XNATIVE_INFINITE;
    if (nt_timeout == 0)
        return XNATIVE_POLL;
    if (nt_timeout < 0) {
        const uint64_t rel = nt_timeout == INT64_MIN ? (uint64_t)INT64_MAX + 1u : (uint64_t)(-nt_timeout);

        return rel >= XNATIVE_INFINITE - now ? XNATIVE_INFINITE - 1u : now + rel;
    }
    if ((uint64_t)nt_timeout <= system_now)
        return XNATIVE_POLL;
    {
        const uint64_t rel = (uint64_t)nt_timeout - system_now;

        return rel >= XNATIVE_INFINITE - now ? XNATIVE_INFINITE - 1u : now + rel;
    }
}

/* ---- objects ---------------------------------------------------------------------------------------------------- */

static xnative_object *object_new(int kind, int32_t state)
{
    xnative_object *o = (xnative_object *)calloc(1, sizeof(*o));

    if (o) {
        o->kind = kind;
        o->signal_state = state;
        o->refs = 1;
    }
    return o;
}

static void object_free_locked(xnative_object *o)
{
    if (o->kind == KIND_TIMER_NOTIFICATION || o->kind == KIND_TIMER_SYNCHRONIZATION)
        timer_unlink(o);
    if (o->kind == KIND_THREAD) {
        thread_rec *r = (thread_rec *)o;

        plat_cond_destroy(&r->cond);
#if defined(_WIN32)
        if (r->sleep_timer)
            CloseHandle(r->sleep_timer);
#endif
    }
    free(o);
}

static void unref_locked(xnative_object *o)
{
    if (--o->refs == 0)
        object_free_locked(o);
}

void xnative_object_ref(xnative_object *obj)
{
    if (!obj)
        return;
    plat_lock(&g_lock);
    obj->refs++;
    plat_unlock(&g_lock);
}

void xnative_object_release(xnative_object *obj)
{
    if (!obj)
        return;
    plat_lock(&g_lock);
    unref_locked(obj);
    plat_unlock(&g_lock);
}

int32_t xnative_object_signal_state(xnative_object *obj)
{
    int32_t s;

    plat_lock(&g_lock);
    s = obj->signal_state;
    plat_unlock(&g_lock);
    return s;
}

void xnative_object_set_mirror(xnative_object *obj, volatile int32_t *signal_state_slot)
{
    plat_lock(&g_lock);
    obj->mirror = signal_state_slot;
    mirror_store(obj);
    plat_unlock(&g_lock);
}

void xnative_object_adopt_mirror(xnative_object *obj)
{
    plat_lock(&g_lock);
    if (obj->mirror && obj->kind != KIND_MUTANT && obj->kind != KIND_THREAD) {
        int32_t v = __atomic_load_n(obj->mirror, __ATOMIC_ACQUIRE);

        if (obj->kind != KIND_SEMAPHORE)
            v = v != 0;                             /* an event or timer is set or not */
        else if (v < 0)
            v = 0;
        else if (v > obj->limit)
            v = obj->limit;
        if (v != obj->signal_state) {
            obj->signal_state = v;
            wait_test(obj);
        }
        mirror_store(obj);
    }
    plat_unlock(&g_lock);
}

/* ---- events ----------------------------------------------------------------------------------------------------- */

xnative_event *xnative_event_create(int manual_reset, int initially_set)
{
    return object_new(manual_reset ? KIND_EVENT_NOTIFICATION : KIND_EVENT_SYNCHRONIZATION, initially_set ? 1 : 0);
}

int32_t xnative_event_set(xnative_event *ev)
{
    int32_t prev;

    plat_lock(&g_lock);
    prev = ev->signal_state;
    if (prev == 0) {
        ev->signal_state = 1;
        wait_test(ev);
        mirror_store(ev);
    }
    plat_unlock(&g_lock);
    return prev;
}

int32_t xnative_event_reset(xnative_event *ev)
{
    int32_t prev;

    plat_lock(&g_lock);
    prev = ev->signal_state;
    ev->signal_state = 0;
    mirror_store(ev);
    plat_unlock(&g_lock);
    return prev;
}

int32_t xnative_event_pulse(xnative_event *ev)
{
    int32_t prev;

    plat_lock(&g_lock);
    prev = ev->signal_state;
    if (prev == 0 && ev->wait_head) {               /* NT's KePulseEvent */
        ev->signal_state = 1;
        wait_test(ev);
    }
    ev->signal_state = 0;
    mirror_store(ev);
    plat_unlock(&g_lock);
    return prev;
}

/* ---- semaphores ------------------------------------------------------------------------------------------------- */

xnative_semaphore *xnative_semaphore_create(int32_t initial_count, int32_t limit)
{
    xnative_object *o;

    if (limit <= 0 || initial_count < 0 || initial_count > limit)
        return NULL;
    o = object_new(KIND_SEMAPHORE, initial_count);
    if (o)
        o->limit = limit;
    return o;
}

uint32_t xnative_semaphore_release(xnative_semaphore *sem, int32_t count, int32_t *previous_count)
{
    int32_t prev;

    if (count <= 0)
        return XNATIVE_STATUS_INVALID_PARAMETER;
    plat_lock(&g_lock);
    prev = sem->signal_state;
    if (count > sem->limit - prev) {                /* no overflow: prev <= limit */
        plat_unlock(&g_lock);
        return XNATIVE_STATUS_SEMAPHORE_LIMIT_EXCEEDED;
    }
    sem->signal_state = prev + count;
    wait_test(sem);
    mirror_store(sem);
    plat_unlock(&g_lock);
    if (previous_count)
        *previous_count = prev;
    return XNATIVE_STATUS_SUCCESS;
}

/* ---- mutants ---------------------------------------------------------------------------------------------------- */

xnative_mutant *xnative_mutant_create(int initially_owned)
{
    thread_rec *t = initially_owned ? rec_current() : NULL;
    xnative_object *m = object_new(KIND_MUTANT, initially_owned ? 0 : 1);

    if (m && t) {
        plat_lock(&g_lock);
        m->owner = t;
        owned_link(t, m);
        plat_unlock(&g_lock);
    }
    return m;
}

uint32_t xnative_mutant_release(xnative_mutant *m, int abandon, int32_t *previous_state)
{
    thread_rec *t = rec_current();
    int32_t prev;

    plat_lock(&g_lock);
    prev = m->signal_state;
    if (abandon) {                                  /* NT's KeReleaseMutant(Abandoned = TRUE) */
        if (m->owner)
            owned_unlink(m->owner, m);
        m->owner = NULL;
        m->signal_state = 1;
        m->abandoned = 1;
    } else {
        if (m->owner != t) {
            plat_unlock(&g_lock);
            return XNATIVE_STATUS_MUTANT_NOT_OWNED;
        }
        m->signal_state++;
        if (m->signal_state == 1) {
            owned_unlink(t, m);
            m->owner = NULL;
        }
    }
    if (m->signal_state == 1)
        wait_test(m);
    mirror_store(m);
    plat_unlock(&g_lock);
    if (previous_state)
        *previous_state = prev;
    return XNATIVE_STATUS_SUCCESS;
}

/* ---- waits ------------------------------------------------------------------------------------------------------ */

uint32_t xnative_wait(xnative_object *const *objs, unsigned count, int wait_all, uint64_t deadline, unsigned flags)
{
    wait_block blocks[XNATIVE_MAXIMUM_WAIT_OBJECTS];
    waiter w;
    thread_rec *t;
    unsigned i, j;
    int apc_now = 0, blocked = 0, have = 0;
    uint32_t status = XNATIVE_STATUS_TIMEOUT;

    if (count > XNATIVE_MAXIMUM_WAIT_OBJECTS || (count && !objs))
        return XNATIVE_STATUS_INVALID_PARAMETER;
    for (i = 0; i < count; i++) {
        if (!objs[i])
            return XNATIVE_STATUS_INVALID_PARAMETER;
        if (wait_all)
            for (j = 0; j < i; j++)
                if (objs[j] == objs[i])
                    return XNATIVE_STATUS_INVALID_PARAMETER;   /* NT: STATUS_INVALID_PARAMETER_MIX */
    }
    if (!(flags & XNATIVE_WAIT_ALERTABLE))
        flags &= ~(XNATIVE_WAIT_USER_APC | XNATIVE_WAIT_APC_FIRST);
    if (!(flags & XNATIVE_WAIT_USER_APC))
        flags &= ~XNATIVE_WAIT_APC_FIRST;
    t = rec_current();
    if ((flags & XNATIVE_WAIT_USER_APC) && g_hooks.apc_pending)
        apc_now = g_hooks.apc_pending();

    plat_lock(&g_lock);
    for (i = 0; i < count; i++)
        objs[i]->refs++;
    for (;;) {
        if ((flags & XNATIVE_WAIT_APC_FIRST) && apc_now) {
            status = XNATIVE_STATUS_USER_APC;
            break;
        }
        /* 1. an object that satisfies it now */
        if (count && !wait_all) {
            for (i = 0; i < count; i++)
                if (can_take(objs[i], t)) {
                    status = XNATIVE_STATUS_WAIT_0 + i + (take(objs[i], t) ? XNATIVE_STATUS_ABANDONED_WAIT_0 : 0);
                    have = 1;
                    break;
                }
        } else if (count) {
            int all = 1, abandoned = 0;

            for (i = 0; i < count && all; i++)
                all = can_take(objs[i], t);
            if (all) {
                for (i = 0; i < count; i++)
                    abandoned |= take(objs[i], t);
                status = abandoned ? XNATIVE_STATUS_ABANDONED_WAIT_0 : XNATIVE_STATUS_WAIT_0;
                have = 1;
            }
        }
        if (have)
            break;
        /* 2. an alert, 3. queued APCs, 4. the deadline (NT's order) */
        if ((flags & XNATIVE_WAIT_ALERTABLE) && t->alerted) {
            t->alerted = 0;
            status = XNATIVE_STATUS_ALERTED;
            break;
        }
        if ((flags & XNATIVE_WAIT_USER_APC) && apc_now) {
            status = XNATIVE_STATUS_USER_APC;
            break;
        }
        if (deadline != XNATIVE_INFINITE && xnative_monotonic_100ns() >= deadline) {
            status = XNATIVE_STATUS_TIMEOUT;
            break;
        }
        if (!blocked) {
            blocked = 1;
            if (g_hooks.before_block) {             /* outside the lock; then look again */
                plat_unlock(&g_lock);
                g_hooks.before_block();
                plat_lock(&g_lock);
                continue;
            }
        }
        /* 5. sleep with a wait block on every object */
        w.thread = t;
        w.blocks = blocks;
        w.count = count;
        w.wait_all = wait_all;
        w.done = 0;
        w.status = 0;
        for (i = 0; i < count; i++) {
            blocks[i].waiter = &w;
            blocks[i].object = objs[i];
            blocks[i].index = i;
            wait_link(&blocks[i]);
        }
        t->waiting = &w;
        t->wait_flags = flags;
        while (!w.done) {
            if ((flags & XNATIVE_WAIT_ALERTABLE) && t->alerted)
                break;
            if ((flags & XNATIVE_WAIT_USER_APC) && t->apc_kick)
                break;
            if (deadline != XNATIVE_INFINITE && xnative_monotonic_100ns() >= deadline)
                break;
            plat_cond_wait_until(&t->cond, &g_lock, deadline);
        }
        t->waiting = NULL;
        if (w.done) {
            status = w.status;
            break;
        }
        for (i = 0; i < count; i++)
            wait_unlink(&blocks[i]);
        if ((flags & XNATIVE_WAIT_USER_APC) && g_hooks.apc_pending) {
            /* a kick only says "ask again": the glue's queue is the truth, so a kick whose APCs another path
             * already ran doesn't end the wait with nothing done */
            t->apc_kick = 0;
            plat_unlock(&g_lock);
            apc_now = g_hooks.apc_pending();
            plat_lock(&g_lock);
        }
    }
    for (i = 0; i < count; i++)
        unref_locked(objs[i]);
    plat_unlock(&g_lock);
    if (status == XNATIVE_STATUS_USER_APC && g_hooks.apc_run)
        g_hooks.apc_run();
    if (blocked && g_hooks.after_block)
        g_hooks.after_block();
    return status;
}

uint32_t xnative_wait_one(xnative_object *obj, uint64_t deadline, unsigned flags)
{
    return xnative_wait(&obj, 1, 0, deadline, flags);
}

/* ---- threads ---------------------------------------------------------------------------------------------------- */

/* The thread has ended (returned, exited, or its host thread ended): abandon its mutants, signal its object, drop
 * its own reference. clear_slot 0 from the thread-exit destructor, where the slot is already going. */
static void thread_finish(thread_rec *r, uint32_t status, int clear_slot)
{
    plat_lock(&g_lock);
    if (!r->ended) {
        r->ended = 1;
        r->exit_status = status;
        while (r->owned_mutants) {
            xnative_object *m = r->owned_mutants;

            owned_unlink(r, m);
            m->owner = NULL;
            m->signal_state = 1;
            m->abandoned = 1;
            mirror_store(m);
            wait_test(m);
        }
        r->obj.signal_state = 1;
        mirror_store(&r->obj);
        wait_test(&r->obj);
    }
    plat_unlock(&g_lock);
    if (clear_slot) {
        t_self = NULL;
        slot_set(NULL);
    }
    xnative_object_release(&r->obj);
}

#if defined(_WIN32)
static unsigned __stdcall thread_trampoline(void *p)
#else
static void *thread_trampoline(void *p)
#endif
{
    thread_rec *r = (thread_rec *)p;
    uint32_t status;

    t_self = r;
    slot_set(r);
    status = r->routine(r->arg);
    thread_finish(r, status, 1);
#if defined(_WIN32)
    return status;
#else
    return NULL;
#endif
}

xnative_thread *xnative_thread_create(xnative_thread_routine routine, void *arg, size_t stack_size)
{
    thread_rec *r;

    if (!routine)
        return NULL;
    r = rec_alloc();
    if (!r)
        return NULL;
    r->obj.refs = 2;                                /* the caller's and the running thread's */
    r->routine = routine;
    r->arg = arg;
    r->ours = 1;
#if defined(_WIN32)
    {
        uintptr_t h = _beginthreadex(NULL, (unsigned)stack_size, thread_trampoline, r, 0, NULL);

        if (!h) {
            plat_cond_destroy(&r->cond);
            free(r);
            return NULL;
        }
        CloseHandle((HANDLE)h);                     /* waits go through the object */
    }
#else
    {
        pthread_t th;
        pthread_attr_t a;
        int rc;

        pthread_attr_init(&a);
        pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
        if (stack_size)
            pthread_attr_setstacksize(&a, stack_size < (size_t)PTHREAD_STACK_MIN ? (size_t)PTHREAD_STACK_MIN
                                                                                 : stack_size);
        rc = pthread_create(&th, &a, thread_trampoline, r);
        pthread_attr_destroy(&a);
        if (rc != 0) {
            plat_cond_destroy(&r->cond);
            free(r);
            return NULL;
        }
    }
#endif
    return &r->obj;
}

xnative_thread *xnative_thread_current(void)
{
    return &rec_current()->obj;
}

uint32_t xnative_thread_id(xnative_thread *t)
{
    return ((thread_rec *)t)->id;
}

int xnative_thread_exit_status(xnative_thread *t, uint32_t *status)
{
    thread_rec *r = (thread_rec *)t;
    int ended;

    plat_lock(&g_lock);
    ended = r->ended;
    if (ended && status)
        *status = r->exit_status;
    plat_unlock(&g_lock);
    return ended;
}

void xnative_thread_exit(uint32_t status)
{
    thread_rec *r = rec_current();
    const int ours = r->ours;

    thread_finish(r, status, 1);
#if defined(_WIN32)
    if (ours)
        _endthreadex(status);
    ExitThread(status);
#else
    (void)ours;
    pthread_exit(NULL);
#endif
}

int xnative_thread_alert(xnative_thread *t)
{
    thread_rec *r = (thread_rec *)t;
    int prev;

    plat_lock(&g_lock);
    prev = r->alerted;
    r->alerted = 1;
    if (r->waiting && (r->wait_flags & XNATIVE_WAIT_ALERTABLE))
        plat_cond_signal(&r->cond);
    plat_unlock(&g_lock);
    return prev;
}

void xnative_thread_notify_apc(xnative_thread *t)
{
    thread_rec *r = (thread_rec *)t;

    plat_lock(&g_lock);
    r->apc_kick = 1;
    if (r->waiting && (r->wait_flags & XNATIVE_WAIT_USER_APC))
        plat_cond_signal(&r->cond);
    plat_unlock(&g_lock);
}

int xnative_yield(void)
{
#if defined(_WIN32)
    return SwitchToThread() != 0;
#else
    sched_yield();
    return 1;
#endif
}

/* The plain sleep to an absolute deadline on the steady clock. */
static void precise_sleep_until(uint64_t deadline)
{
#if defined(_WIN32)
    thread_rec *r = rec_current();

    if (!r->sleep_timer) {
        r->sleep_timer = CreateWaitableTimerExW(NULL, NULL, 0x00000002 /* CREATE_WAITABLE_TIMER_HIGH_RESOLUTION */,
                                                TIMER_ALL_ACCESS);
        if (!r->sleep_timer)                        /* before Windows 10 1803 */
            r->sleep_timer = CreateWaitableTimerW(NULL, TRUE, NULL);
    }
    for (;;) {
        const uint64_t now = xnative_monotonic_100ns();
        LARGE_INTEGER due;

        if (now >= deadline)
            return;
        if (deadline == XNATIVE_INFINITE) {
            Sleep(INFINITE);
            continue;
        }
        due.QuadPart = -(LONGLONG)(deadline - now);   /* relative, 100 ns */
        if (r->sleep_timer && SetWaitableTimer(r->sleep_timer, &due, 0, NULL, NULL, FALSE))
            WaitForSingleObject(r->sleep_timer, INFINITE);
        else
            Sleep((DWORD)((deadline - now + 9999u) / 10000u));
    }
#elif defined(__APPLE__)
    for (;;) {
        const uint64_t now = xnative_monotonic_100ns();
        struct timespec ts;

        if (now >= deadline)
            return;
        if (deadline - now > 10000000ull * 3600u) {
            ts.tv_sec = 3600;
            ts.tv_nsec = 0;
        } else {
            ts.tv_sec = (time_t)((deadline - now) / 10000000u);
            ts.tv_nsec = (long)((deadline - now) % 10000000u) * 100;
        }
        nanosleep(&ts, NULL);
    }
#else
    struct timespec ts;

    if (deadline == XNATIVE_INFINITE) {
        for (;;)
            pause();
    }
    ts.tv_sec = (time_t)(deadline / 10000000u);
    ts.tv_nsec = (long)(deadline % 10000000u) * 100;
    while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, NULL) == EINTR)
        ;
#endif
}

uint32_t xnative_sleep_until(uint64_t deadline, unsigned flags)
{
    const int past = deadline != XNATIVE_INFINITE && deadline <= xnative_monotonic_100ns();
    uint32_t st;

    if (!(flags & XNATIVE_WAIT_ALERTABLE)) {
        if (past) {
            xnative_yield();
            return XNATIVE_STATUS_SUCCESS;
        }
        if (g_hooks.before_block)
            g_hooks.before_block();
        precise_sleep_until(deadline);
        if (g_hooks.after_block)
            g_hooks.after_block();
        return XNATIVE_STATUS_SUCCESS;
    }
    st = xnative_wait(NULL, 0, 0, deadline, flags);
    if (st == XNATIVE_STATUS_TIMEOUT) {
        if (past)
            xnative_yield();
        return XNATIVE_STATUS_SUCCESS;
    }
    return st;
}

/* ---- DPCs ------------------------------------------------------------------------------------------------------- */

xnative_dpc *xnative_dpc_create(xnative_dpc_routine routine, void *context)
{
    xnative_dpc *d;

    if (!routine)
        return NULL;
    d = (xnative_dpc *)calloc(1, sizeof(*d));
    if (d) {
        d->routine = routine;
        d->context = context;
    }
    return d;
}

void xnative_dpc_destroy(xnative_dpc *dpc)
{
    xnative_object *t;

    if (!dpc)
        return;
    plat_lock(&g_lock);
    dpc_unlink_locked(dpc);
    for (t = g_timers; t; t = t->timer_next)        /* a timer that still names it stops queueing it */
        if (t->dpc == dpc)
            t->dpc = NULL;
    while (dpc->running) {
        plat_unlock(&g_lock);
        xnative_yield();
        plat_lock(&g_lock);
    }
    plat_unlock(&g_lock);
    free(dpc);
}

void xnative_dpc_set_mirror(xnative_dpc *dpc, volatile uint8_t *inserted_slot)
{
    plat_lock(&g_lock);
    dpc->inserted_mirror = inserted_slot;
    byte_mirror(inserted_slot, dpc->queued);
    plat_unlock(&g_lock);
}

int xnative_dpc_insert(xnative_dpc *dpc, uintptr_t arg1, uintptr_t arg2)
{
    int r;

    service_ensure();
    plat_lock(&g_lock);
    r = dpc_insert_locked(dpc, arg1, arg2);
    if (r)
        service_kick();
    plat_unlock(&g_lock);
    return r;
}

int xnative_dpc_remove(xnative_dpc *dpc)
{
    int was;

    plat_lock(&g_lock);
    was = dpc->queued;
    dpc_unlink_locked(dpc);
    plat_unlock(&g_lock);
    return was;
}

int xnative_dpc_drain(int max)
{
    int ran = 0;

    for (;;) {
        xnative_dpc *d;

        if (max > 0 && ran >= max)
            break;
        plat_lock(&g_lock);
        d = g_dpc_head;
        if (!d) {
            plat_unlock(&g_lock);
            break;
        }
        dpc_unlink_locked(d);
        d->running++;
        plat_unlock(&g_lock);
        d->routine(d, d->context, d->arg1, d->arg2);
        plat_lock(&g_lock);
        d->running--;
        plat_unlock(&g_lock);
        ran++;
    }
    return ran;
}

/* ---- timers ----------------------------------------------------------------------------------------------------- */

xnative_timer *xnative_timer_create(int synchronization)
{
    return object_new(synchronization ? KIND_TIMER_SYNCHRONIZATION : KIND_TIMER_NOTIFICATION, 0);
}

int xnative_timer_set(xnative_timer *t, uint64_t deadline, uint64_t period_100ns, xnative_dpc *dpc)
{
    int was;
    uint64_t now;

    service_ensure();
    plat_lock(&g_lock);
    was = t->armed;
    t->signal_state = 0;                            /* NT: a set timer starts unsignaled */
    mirror_store(t);
    t->dpc = dpc;
    t->period = period_100ns;
    t->due = deadline;
    timer_link(t);
    now = xnative_monotonic_100ns();
    if (deadline <= now)                            /* already due: expires inside the call, as on NT */
        timer_expire(t, now);
    service_kick();
    plat_unlock(&g_lock);
    return was;
}

int xnative_timer_cancel(xnative_timer *t)
{
    int was;

    plat_lock(&g_lock);
    was = t->armed;
    timer_unlink(t);
    plat_unlock(&g_lock);
    return was;
}

void xnative_timer_set_inserted_mirror(xnative_timer *t, volatile uint8_t *inserted_slot)
{
    plat_lock(&g_lock);
    t->inserted_mirror = inserted_slot;
    byte_mirror(inserted_slot, t->armed);
    plat_unlock(&g_lock);
}

int xnative_timer_armed(xnative_timer *t)
{
    int a;

    plat_lock(&g_lock);
    a = t->armed;
    plat_unlock(&g_lock);
    return a;
}

/* ---- critical sections ------------------------------------------------------------------------------------------ */

static uintptr_t cs_self(void) { return (uintptr_t)&t_cs_key; }

xnative_cs *xnative_cs_create(void)
{
    xnative_cs *cs = (xnative_cs *)calloc(1, sizeof(*cs));

    if (cs)
        plat_mutex_init(&cs->lock);
    return cs;
}

void xnative_cs_destroy(xnative_cs *cs)
{
    if (!cs)
        return;
    plat_mutex_destroy(&cs->lock);
    free(cs);
}

uint32_t xnative_cs_enter(xnative_cs *cs)
{
    const uintptr_t me = cs_self();

    if (__atomic_load_n(&cs->owner, __ATOMIC_RELAXED) == me)   /* only this thread ever stores its own key */
        return ++cs->recursion;
    if (!plat_trylock(&cs->lock)) {
        if (g_hooks.before_block)
            g_hooks.before_block();
        plat_lock(&cs->lock);
        if (g_hooks.after_block)
            g_hooks.after_block();
    }
    __atomic_store_n(&cs->owner, me, __ATOMIC_RELAXED);
    cs->recursion = 1;
    return 1;
}

uint32_t xnative_cs_try_enter(xnative_cs *cs)
{
    const uintptr_t me = cs_self();

    if (__atomic_load_n(&cs->owner, __ATOMIC_RELAXED) == me)
        return ++cs->recursion;
    if (!plat_trylock(&cs->lock))
        return 0;
    __atomic_store_n(&cs->owner, me, __ATOMIC_RELAXED);
    cs->recursion = 1;
    return 1;
}

int32_t xnative_cs_leave(xnative_cs *cs)
{
    if (__atomic_load_n(&cs->owner, __ATOMIC_RELAXED) != cs_self())
        return -1;
    if (--cs->recursion == 0) {
        __atomic_store_n(&cs->owner, (uintptr_t)0, __ATOMIC_RELAXED);
        plat_unlock(&cs->lock);
        return 0;
    }
    return (int32_t)cs->recursion;
}

uint32_t xnative_cs_recursion(xnative_cs *cs)
{
    return __atomic_load_n(&cs->owner, __ATOMIC_RELAXED) ? cs->recursion : 0;
}

int xnative_cs_owned_by_caller(xnative_cs *cs)
{
    return __atomic_load_n(&cs->owner, __ATOMIC_RELAXED) == cs_self();
}

/* ---- hooks ------------------------------------------------------------------------------------------------------ */

void xnative_sync_set_hooks(const xnative_sync_hooks *hooks)
{
    plat_lock(&g_lock);
    if (hooks)
        g_hooks = *hooks;
    else
        memset(&g_hooks, 0, sizeof(g_hooks));
    plat_unlock(&g_lock);
}
