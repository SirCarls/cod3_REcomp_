/* xnative_sync.h: the native threads and synchronization the original Xbox ports (Big Red One, Finest Hour) answer
 * the kernel's dispatcher calls with: events, semaphores, mutants, timers, DPCs, threads, waits and critical
 * sections, as plain C11 over POSIX threads (Linux, macOS) or the Win32 API (Windows). No Win32 API written over
 * POSIX in between, no guest addresses inside: the game-facing glue (each game's kernel layer) maps a guest object to
 * one of these by its guest address and reads/writes the guest's stack. Design and wiring: proof/NATIVE-WS1-SYNC.md.
 *
 * [waw-decomp/bro1-native1] 2026-12-01 (owner: native only).
 *
 * The model is the NT kernel's own, the one the Xbox kernel is a copy of:
 *  - Every waitable object (event, semaphore, mutant, timer, thread) is a dispatcher object with a signal state and
 *    a list of waiting threads, all behind ONE dispatcher lock (the console has one CPU and its kernel raises to
 *    DISPATCH_LEVEL for the same job). A signal hands the object straight to the waiters it satisfies, in the order
 *    they started waiting (NT's KiWaitTest): an auto-reset event set once wakes exactly one waiter and is consumed
 *    on its behalf, so no other thread can steal it between the wake and the waiter's return; a wait-all is
 *    satisfied, and consumes its objects, only when all of them are signaled at the same instant.
 *  - Results are NT status numbers (XNATIVE_STATUS_*), so the glue returns them to the game unchanged.
 *  - Deadlines are absolute, in 100 ns units on xnative_monotonic_100ns (xnative_clock.h). xnative_deadline_from_nt
 *    turns an NT timeout (negative = relative, positive = absolute system time, 0 = poll, none = infinite) into one,
 *    with the absolute form taken against the caller's KeQuerySystemTime value, so absolute waits run on the same
 *    clock the game reads. Nothing counts frames, ticks or polls: every wait sleeps until its deadline or a signal.
 *  - Alerts and APCs: an alertable wait returns XNATIVE_STATUS_ALERTED when another thread alerts this one
 *    (KeAlertThread), and, with XNATIVE_WAIT_USER_APC, XNATIVE_STATUS_USER_APC after running this thread's queued
 *    APCs through the hooks (the async I/O completion path). A satisfiable object wins over a pending alert or APC
 *    (NT's order); XNATIVE_WAIT_APC_FIRST asks for the old bridge's order instead (APCs before the objects).
 *  - Hooks (xnative_sync_set_hooks) tell the glue when a thread is about to block on the host (the guest CPU lock:
 *    xbox_GuestCpuBlocked), let it run its APC queue, start the service thread with a guest stack, and pass DPCs
 *    through its one-CPU gate.
 *
 * Thread safety: every function may be called from any thread. Objects are reference counted: a create returns one
 * reference; a wait holds one on each object while it waits; release the last one only when nothing else uses the
 * object (a wait in progress keeps it alive, but will then only end by timeout, alert or APC).
 *
 * Callbacks (hooks, DPC routines, thread routines) are always called without any lock of this layer held, so they
 * may call any function here. */
#ifndef XNATIVE_SYNC_H
#define XNATIVE_SYNC_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- results: NT status numbers --------------------------------------------------------------------------------- */

#define XNATIVE_STATUS_SUCCESS                  0x00000000u
#define XNATIVE_STATUS_WAIT_0                   0x00000000u /* + index of the object that satisfied a wait-any */
#define XNATIVE_STATUS_ABANDONED_WAIT_0         0x00000080u /* + index: a mutant whose owner ended while holding it */
#define XNATIVE_STATUS_USER_APC                 0x000000C0u /* the thread's queued APCs ran; the wait did not finish */
#define XNATIVE_STATUS_ALERTED                  0x00000101u /* another thread alerted this one (KeAlertThread) */
#define XNATIVE_STATUS_TIMEOUT                  0x00000102u
#define XNATIVE_STATUS_NO_MEMORY                0xC0000017u
#define XNATIVE_STATUS_INVALID_PARAMETER        0xC000000Du
#define XNATIVE_STATUS_MUTANT_NOT_OWNED         0xC0000046u
#define XNATIVE_STATUS_SEMAPHORE_LIMIT_EXCEEDED 0xC0000047u

#define XNATIVE_MAXIMUM_WAIT_OBJECTS 64                     /* NT's MAXIMUM_WAIT_OBJECTS */

/* ---- deadlines -------------------------------------------------------------------------------------------------- */

#define XNATIVE_INFINITE UINT64_MAX                         /* never times out */
#define XNATIVE_POLL     0u                                 /* already past: test once, never block */

/* An NT timeout as an absolute deadline on xnative_monotonic_100ns.
 *   has_timeout 0              -> XNATIVE_INFINITE (a NULL PLARGE_INTEGER)
 *   nt_timeout 0               -> XNATIVE_POLL
 *   nt_timeout < 0             -> now + |nt_timeout| (relative, 100 ns units)
 *   nt_timeout > 0             -> absolute system time (100 ns since 1601): now + (nt_timeout - system_now), POLL
 *                                 when that is already past. system_now is the caller's KeQuerySystemTime reading
 *                                 (xnative_system_time, which runs at the steady clock's rate, so the two agree). */
uint64_t xnative_deadline_from_nt(int has_timeout, int64_t nt_timeout, uint64_t system_now);

/* ---- objects ---------------------------------------------------------------------------------------------------- */

/* One type for everything a wait can take; the aliases say which kind a function wants. */
typedef struct xnative_object xnative_object;
typedef struct xnative_object xnative_event;
typedef struct xnative_object xnative_semaphore;
typedef struct xnative_object xnative_mutant;
typedef struct xnative_object xnative_timer;
typedef struct xnative_object xnative_thread;

void xnative_object_ref(xnative_object *obj);
void xnative_object_release(xnative_object *obj);       /* a timer is cancelled when its last reference goes */

/* The signal state as NT keeps it: event/timer 1 or 0; semaphore its count; mutant 1 when free, 1 - recursion when
 * owned (0 owned once, -1 twice...); thread 1 once it has ended. */
int32_t xnative_object_signal_state(xnative_object *obj);

/* Guest dispatcher objects keep SignalState at +4 in guest memory, and the game may read it, or write it (XDK code
 * resets an event by storing 0 there). A mirror is a host pointer to that 32-bit slot: this layer stores the signal
 * state there every time it changes, under the dispatcher lock, so a reader on any thread sees what the waits see.
 * xnative_object_adopt_mirror takes a value the game stored there as the truth (event, timer and semaphore only;
 * call it before an operation on an object whose slot the game may write). NULL removes the mirror. The slot is
 * little-endian, as on the console and on every host this builds for. */
void xnative_object_set_mirror(xnative_object *obj, volatile int32_t *signal_state_slot);
void xnative_object_adopt_mirror(xnative_object *obj);

/* ---- events ----------------------------------------------------------------------------------------------------- */

/* manual_reset 1 = notification event (stays set, wakes every waiter); 0 = synchronization event (auto-reset: one
 * waiter per set, consumed by that waiter). NULL when out of memory. */
xnative_event *xnative_event_create(int manual_reset, int initially_set);
int32_t xnative_event_set(xnative_event *ev);           /* returns the previous state (KeSetEvent, NtSetEvent) */
int32_t xnative_event_reset(xnative_event *ev);         /* returns the previous state (KeResetEvent, NtClearEvent) */
/* Wakes the threads waiting now (all for a notification event, one for a synchronization event) and leaves the
 * event clear; a thread that is not yet waiting misses it, as on the console. Returns the previous state. */
int32_t xnative_event_pulse(xnative_event *ev);

/* ---- semaphores ------------------------------------------------------------------------------------------------- */

xnative_semaphore *xnative_semaphore_create(int32_t initial_count, int32_t limit);
/* Adds count (> 0). SEMAPHORE_LIMIT_EXCEEDED, and no change, when that would pass the limit; INVALID_PARAMETER for
 * count <= 0. *previous_count (may be NULL) gets the count before. */
uint32_t xnative_semaphore_release(xnative_semaphore *sem, int32_t count, int32_t *previous_count);

/* ---- mutants (NT mutexes: waitable, owned by a thread, recursive) ----------------------------------------------- */

xnative_mutant *xnative_mutant_create(int initially_owned);   /* owned by the calling thread when initially_owned */
/* Releases one level of ownership; the mutant is free again when the last level goes. MUTANT_NOT_OWNED for a thread
 * that doesn't own it. abandon != 0 is KeReleaseMutant's Abandoned: frees it from any thread and marks it abandoned,
 * so the next owner's wait reports ABANDONED. *previous_state gets the signal state before. When a thread ends while
 * it owns a mutant, the mutant is freed and abandoned the same way. */
uint32_t xnative_mutant_release(xnative_mutant *m, int abandon, int32_t *previous_state);

/* ---- waits ------------------------------------------------------------------------------------------------------ */

#define XNATIVE_WAIT_ALERTABLE 0x1u   /* an alert ends the wait with ALERTED */
#define XNATIVE_WAIT_USER_APC  0x2u   /* with ALERTABLE: queued APCs run and end the wait with USER_APC (WaitMode =
                                       * UserMode; a KernelMode alertable wait takes alerts only, as on NT) */
#define XNATIVE_WAIT_APC_FIRST 0x4u   /* run queued APCs before testing the objects (the pre-native bridge's order) */

/* Waits for objs[0..count-1]: wait_all 0 = any one (the lowest signaled index wins), 1 = all at once. count may be 0
 * (a pure sleep that alerts and APCs can end). Returns WAIT_0 + i, ABANDONED_WAIT_0 + i (wait-any) or
 * ABANDONED_WAIT_0 (wait-all with an abandoned mutant among them), TIMEOUT, ALERTED, USER_APC, or INVALID_PARAMETER
 * (count > 64, a NULL object, or one object twice in a wait-all). No allocation: the wait blocks live on the
 * caller's stack. */
uint32_t xnative_wait(xnative_object *const *objs, unsigned count, int wait_all, uint64_t deadline, unsigned flags);
uint32_t xnative_wait_one(xnative_object *obj, uint64_t deadline, unsigned flags);

/* ---- threads ---------------------------------------------------------------------------------------------------- */

typedef uint32_t (*xnative_thread_routine)(void *arg);   /* returns the thread's exit status */

/* Starts a thread running routine(arg). stack_size 0 = the system's default; lifted code recurses on the host stack,
 * so the glue passes what the old CreateThread got. Returns the thread object (one reference for the caller; the
 * running thread holds its own), signaled when the thread ends; NULL on failure. */
xnative_thread *xnative_thread_create(xnative_thread_routine routine, void *arg, size_t stack_size);
/* The calling thread's object (no new reference). A thread this layer did not start gets one on first use. */
xnative_thread *xnative_thread_current(void);
uint32_t xnative_thread_id(xnative_thread *t);          /* small, unique, never 0: for logs and owner fields */
int xnative_thread_exit_status(xnative_thread *t, uint32_t *status);   /* 1 and *status once it has ended */
/* Ends the calling thread now with status (PsTerminateSystemThread): its owned mutants are abandoned, its object is
 * signaled, and the host thread exits without returning. */
void xnative_thread_exit(uint32_t status)
#if defined(__GNUC__) || defined(__clang__)
    __attribute__((noreturn))
#endif
    ;
/* Sets t's alert flag, waking it if it waits alertably (KeAlertThread). Returns the flag's previous value. The flag
 * stays set until an alertable wait takes it. */
int xnative_thread_alert(xnative_thread *t);
/* Something was put on t's APC queue from another thread: wake t if it waits with XNATIVE_WAIT_USER_APC so it asks
 * the apc_pending hook again. Not needed for APCs a thread queues to itself. */
void xnative_thread_notify_apc(xnative_thread *t);

/* Gives the rest of the time slice to another ready thread (NtYieldExecution). 1 when the system says one ran
 * (Windows); 1 always on POSIX, which doesn't say. */
int xnative_yield(void);
/* Sleeps until deadline (KeDelayExecutionThread). flags 0: the precise sleep (clock_nanosleep on the steady clock;
 * a high-resolution waitable timer on Windows); with XNATIVE_WAIT_ALERTABLE (and USER_APC) an alert or APC ends it
 * early with ALERTED or USER_APC. A deadline already past yields. Returns SUCCESS otherwise. */
uint32_t xnative_sleep_until(uint64_t deadline, unsigned flags);

/* ---- timers and DPCs -------------------------------------------------------------------------------------------- */

typedef struct xnative_dpc xnative_dpc;
typedef void (*xnative_dpc_routine)(xnative_dpc *dpc, void *context, uintptr_t arg1, uintptr_t arg2);

/* A deferred procedure call (KeInitializeDpc). Queued DPCs run in order on the service thread (through the gate
 * hooks), or on any thread that calls xnative_dpc_drain. */
xnative_dpc *xnative_dpc_create(xnative_dpc_routine routine, void *context);
void xnative_dpc_destroy(xnative_dpc *dpc);             /* takes it off the queue; waits for a run in progress */
int xnative_dpc_insert(xnative_dpc *dpc, uintptr_t arg1, uintptr_t arg2);   /* 0 when it was already queued */
int xnative_dpc_remove(xnative_dpc *dpc);              /* 1 when it was queued (and now isn't) */
/* The guest KDPC's Inserted byte (+2): kept 1 while queued, 0 from the moment it is taken off to run (NT clears it
 * before the routine), under the dispatcher lock. NULL removes it. */
void xnative_dpc_set_mirror(xnative_dpc *dpc, volatile uint8_t *inserted_slot);
/* Runs the queued DPCs on the calling thread, at most max (0 = all, including ones they queue). The caller holds
 * whatever the gate stands for. Returns how many ran. */
int xnative_dpc_drain(int max);

/* synchronization 0 = notification timer (stays signaled until set again), 1 = synchronization timer (auto-reset:
 * one waiter per expiry). */
xnative_timer *xnative_timer_create(int synchronization);
/* Arms the timer to expire at deadline (xnative_deadline_from_nt), then every period_100ns if that isn't 0, queueing
 * dpc (may be NULL) at each expiry; clears its signal state first. A deadline already past expires it at once.
 * Returns 1 when it was already armed (KeSetTimer(Ex)'s result). A late periodic expiry fires once and schedules the
 * next a period after the one it missed, or after now when that too is past: no drift, no burst. */
int xnative_timer_set(xnative_timer *t, uint64_t deadline, uint64_t period_100ns, xnative_dpc *dpc);
int xnative_timer_cancel(xnative_timer *t);             /* 1 when it was armed; the signal state is left as it is */
int xnative_timer_armed(xnative_timer *t);
/* The guest KTIMER's Header.Inserted byte (+3): 1 while armed. The signal state goes through
 * xnative_object_set_mirror like any dispatcher object. */
void xnative_timer_set_inserted_mirror(xnative_timer *t, volatile uint8_t *inserted_slot);

/* ---- critical sections (RtlEnter/Leave/TryEnterCriticalSection) ------------------------------------------------- */

/* Not a dispatcher object (it can't be waited on with xnative_wait): a recursive lock with an owner, whose free path
 * is one atomic operation. */
typedef struct xnative_cs xnative_cs;
xnative_cs *xnative_cs_create(void);
void xnative_cs_destroy(xnative_cs *cs);
uint32_t xnative_cs_enter(xnative_cs *cs);              /* returns the recursion count after entering (1 = first) */
uint32_t xnative_cs_try_enter(xnative_cs *cs);          /* the same, or 0 when another thread owns it */
/* Returns the recursion count left (0 = released), or -1 when the calling thread doesn't own it (nothing changes). */
int32_t xnative_cs_leave(xnative_cs *cs);
uint32_t xnative_cs_recursion(xnative_cs *cs);          /* the owner's recursion count; 0 when free */
int xnative_cs_owned_by_caller(xnative_cs *cs);

/* ---- hooks ------------------------------------------------------------------------------------------------------ */

typedef struct xnative_sync_hooks {
    /* The calling thread is about to block on the host (a wait, a sleep, a contended critical section): once per
     * call, before the first block. The guest CPU lock: xbox_GuestCpuBlocked. after_block follows the call's end. */
    void (*before_block)(void);
    void (*after_block)(void);
    /* This thread's APC queue (the glue's): nonzero when it holds APCs, and run them all on this thread. Asked
     * without any lock held, at the wait's start and after each wake. */
    int (*apc_pending)(void);
    void (*apc_run)(void);
    /* Called once on the service thread (timer expiries, queued DPCs) before it runs anything: give it a guest stack
     * and TIB. */
    void (*service_thread_start)(void);
    /* The one-CPU gate around each DPC the service thread runs: try to enter (nonzero = entered), leave. A failed
     * try leaves the DPC queued and the service thread looks again within 1 ms. NULL = no gate. */
    int (*dpc_gate_try_enter)(void);
    void (*dpc_gate_leave)(void);
} xnative_sync_hooks;

/* Install the hooks before the first thread is started (copied; NULL members are skipped). */
void xnative_sync_set_hooks(const xnative_sync_hooks *hooks);

#ifdef __cplusplus
}
#endif

#endif /* XNATIVE_SYNC_H */
