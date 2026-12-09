/* xnative_kernel_wiring_test.c: the kernel layer's xbox_* entry points over xnative_sync, with both settings of the
 * switch. [waw-decomp/bro1-native1] 2026-12-01. Not a game: no title, no recompiled code.
 *
 * Linux, from native1/ (K = xboxrecomp/src/kernel, P = xboxrecomp/src/platform):
 *   gcc -O2 -Wall -Wno-unused-parameter -Wno-comment -pthread -I xboxrecomp/src/kernel -I xboxrecomp/src \
 *       -I xboxrecomp/src/platform -I xboxrecomp/include -I xboxrecomp/templates/runtime -I xplat/include \
 *       xplat/tests/xnative_kernel_wiring_test.c K/kernel_sync.c K/kernel_thread.c K/kernel_rtl.c \
 *       P/win32_compat.c P/host_time.c xplat/src/xnative_sync.c -lm -o xnative_kernel_wiring_test
 *   XBOX_NATIVE_SYNC=0 ./xnative_kernel_wiring_test     (the previous Win32 path)
 *   ./xnative_kernel_wiring_test                         (native, the default)
 *
 * What it links: kernel_sync.c, kernel_thread.c and kernel_rtl.c as the game links them, win32_compat.c (the Win32
 * API over POSIX the old path runs on) and xnative_sync.c. The few kernel symbols those three use from elsewhere
 * (xbox_log, the guest CPU lock, the one-CPU gate, KeQuerySystemTime, the guest registers the critical-section report
 * reads) are stubbed below. kernel_bridge.c is not linked: its bridges read their arguments from the recompiled
 * title's guest stack and need the recompiled runtime and the guest memory layout (see NATIVE-WS1-SYNC.md s.9).
 *
 * Guest-like data lives in a malloc'd "guest" buffer: the RTL_CRITICAL_SECTIONs, the timeouts (LARGE_INTEGERs at
 * 4-byte-aligned addresses, as a guest stack gives them), and a SignalState slot for the mirror checks.
 *
 * Every check runs in both modes. Where the two paths are meant to differ (the fixes listed in NATIVE-WS1-SYNC.md
 * s.5), the native result is checked and the old result is printed as "old:" for the record. */
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kernel.h"
#include "xbox_memory_layout.h"
#include "xplat/xnative_clock.h"
#include "xplat/xnative_sync.h"

/* ---- stubs for what the three kernel files use from the rest of the kernel ------------------------------------ */

RECOMP_TLS uint32_t g_esp;
RECOMP_TLS uint32_t g_xbox_kernel_caller;
ptrdiff_t g_xbox_mem_offset;
uint32_t g_xbox_code_lo, g_xbox_code_hi;
uint32_t g_xbox_stack_size = 0x100000;

void xbox_log(int level, const char *subsystem, const char *fmt, ...)
{
    (void)level; (void)subsystem; (void)fmt;
}

VOID __stdcall xbox_KeQuerySystemTime(PLARGE_INTEGER CurrentTime)
{
    CurrentTime->QuadPart = (LONGLONG)xnative_system_time();
}

static volatile long g_blocked;                 /* the guest CPU lock's hook: how often a thread said it blocks */
void xbox_GuestCpuBlocked(void) { __atomic_add_fetch(&g_blocked, 1, __ATOMIC_RELAXED); }
int xbox_DispatchGateOn(void) { return 0; }
int xbox_DispatchGateTryEnter(void) { return 1; }
void xbox_DispatchGateLeave(void) { }

/* ---- checks ----------------------------------------------------------------------------------------------------- */

static int checks, failures, native;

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
/* A fix of the native path: checked when native, recorded when old. */
#define FIXED(cond, ...)                                                                    \
    do {                                                                                    \
        if (native) {                                                                       \
            CHECK(cond, __VA_ARGS__);                                                       \
        } else {                                                                            \
            printf("  old: %s is %s -- ", #cond, (cond) ? "true" : "false");                \
            printf(__VA_ARGS__);                                                            \
            printf("\n");                                                                   \
        }                                                                                   \
    } while (0)

static uint8_t *guest;                          /* the "guest memory" */

/* A LARGE_INTEGER at a 4-byte-aligned guest address. */
static PLARGE_INTEGER guest_timeout(uint32_t off, LONGLONG v)
{
    memcpy(guest + off, &v, sizeof(v));
    return (PLARGE_INTEGER)(void *)(guest + off);
}

static double ms_since(uint64_t t0) { return (double)(xnative_monotonic_100ns() - t0) / 10000.0; }

static HANDLE ev_create(int notification, int set)
{
    HANDLE h = NULL;
    NTSTATUS st = xbox_NtCreateEvent(&h, NULL, notification ? XboxNotificationEvent : XboxSynchronizationEvent,
                                     (BOOLEAN)set);

    CHECK(st == STATUS_SUCCESS && h, "NtCreateEvent st=0x%08X", (unsigned)st);
    return h;
}

static NTSTATUS poll1(HANDLE h)
{
    return xbox_NtWaitForSingleObjectEx(h, 1, FALSE, guest_timeout(0x104, 0));
}

static void close_handle(HANDLE h)
{
    if (!xbox_SyncHandleClose(h))
        CloseHandle(h);
}

/* ---- threads through the thunk path (xbox_PsCreateSystemThreadEx) ------------------------------------------- */

typedef struct {
    HANDLE ev;                                  /* what the thread waits on / sets */
    HANDLE sem;
    PRTL_CRITICAL_SECTION cs;
    volatile long *counter;
    volatile NTSTATUS result;
    volatile int phase;
    int loops;
} job;

static HANDLE spawn(PXBOX_SYSTEM_ROUTINE routine, job *j)
{
    HANDLE h = NULL;
    ULONG tid = 0;
    NTSTATUS st = xbox_PsCreateSystemThreadEx(&h, 0, 0, 0, &tid, j, NULL, FALSE, FALSE, routine);

    CHECK(st == STATUS_SUCCESS && h, "PsCreateSystemThreadEx st=0x%08X", (unsigned)st);
    return h;
}

static void join(HANDLE th)
{
    NTSTATUS st = xbox_NtWaitForSingleObject(th, FALSE, guest_timeout(0x10C, -50000000LL));   /* 5 s */

    CHECK(st == STATUS_SUCCESS, "wait on a thread handle st=0x%08X", (unsigned)st);
    close_handle(th);
}

static VOID __stdcall t_wait_event(PVOID p)
{
    job *j = (job *)p;

    __atomic_store_n(&j->phase, 1, __ATOMIC_RELEASE);
    j->result = xbox_NtWaitForSingleObjectEx(j->ev, 1, FALSE, NULL);
    __atomic_store_n(&j->phase, 2, __ATOMIC_RELEASE);
}

static VOID __stdcall t_exit_1234(PVOID p)
{
    (void)p;
    xbox_PsTerminateSystemThread((NTSTATUS)0x1234);
}

static VOID __stdcall t_release_mutant(PVOID p)
{
    job *j = (job *)p;
    LONG prev = 0;

    j->result = xbox_NtReleaseMutant(j->ev, &prev);
}

static VOID __stdcall t_take_mutant_and_end(PVOID p)
{
    job *j = (job *)p;

    j->result = xbox_NtWaitForSingleObjectEx(j->ev, 1, FALSE, NULL);  /* owns it, ends without releasing */
}

static VOID __stdcall t_alertable_delay(PVOID p)
{
    job *j = (job *)p;
    LARGE_INTEGER two_s;

    two_s.QuadPart = -20000000LL;
    __atomic_store_n(&j->phase, 1, __ATOMIC_RELEASE);
    j->result = xbox_KeDelayExecutionThread(0 /* KernelMode */, TRUE, &two_s);
    __atomic_store_n(&j->phase, 2, __ATOMIC_RELEASE);
}

static VOID __stdcall t_try_enter(PVOID p)
{
    job *j = (job *)p;

    j->result = xbox_RtlTryEnterCriticalSection(j->cs);
    if (j->result)
        xbox_RtlLeaveCriticalSection(j->cs);
}

static VOID __stdcall t_cs_hammer(PVOID p)
{
    job *j = (job *)p;
    int i;

    for (i = 0; i < j->loops; i++) {
        xbox_RtlEnterCriticalSection(j->cs);
        xbox_RtlEnterCriticalSection(j->cs);             /* recursive */
        *j->counter = *j->counter + 1;                   /* a plain read-modify-write the lock must protect */
        xbox_RtlLeaveCriticalSection(j->cs);
        xbox_RtlLeaveCriticalSection(j->cs);
    }
}

static void wait_phase(job *j, int phase)
{
    uint64_t t0 = xnative_monotonic_100ns();

    while (__atomic_load_n(&j->phase, __ATOMIC_ACQUIRE) < phase && ms_since(t0) < 5000.0)
        xbox_NtYieldExecution();
}

/* ---- the tests ---------------------------------------------------------------------------------------------- */

static void test_events(void)
{
    HANDLE ev = ev_create(0, 0), nev = ev_create(1, 0);
    LONG prev = 7;
    job j;
    HANDLE th;

    CHECK(poll1(ev) == STATUS_TIMEOUT, "a clear event polls TIMEOUT");
    CHECK(xbox_NtSetEvent(ev, &prev) == STATUS_SUCCESS, "NtSetEvent");
    CHECK(prev == 0, "previous state 0, got %d", (int)prev);
    xbox_NtSetEvent(ev, &prev);
    FIXED(prev == 1, "NtSetEvent's PreviousState is the real one (got %d)", (int)prev);
    CHECK(poll1(ev) == STATUS_SUCCESS, "a set synchronization event satisfies a wait");
    CHECK(poll1(ev) == STATUS_TIMEOUT, "and is consumed by it");

    xbox_NtSetEvent(nev, NULL);
    CHECK(poll1(nev) == STATUS_SUCCESS && poll1(nev) == STATUS_SUCCESS, "a notification event stays set");
    CHECK(xbox_NtClearEvent(nev) == STATUS_SUCCESS && poll1(nev) == STATUS_TIMEOUT, "NtClearEvent clears it");

    /* another thread blocks on it; a set wakes it */
    memset(&j, 0, sizeof(j));
    j.ev = ev;
    th = spawn(t_wait_event, &j);
    wait_phase(&j, 1);
    xbox_KeDelayExecutionThread(0, FALSE, guest_timeout(0x110, -200000LL));   /* 20 ms: it is asleep by now */
    CHECK(__atomic_load_n(&j.phase, __ATOMIC_ACQUIRE) == 1, "the waiter is still waiting");
    xbox_NtSetEvent(ev, NULL);
    join(th);
    CHECK(j.phase == 2 && j.result == STATUS_SUCCESS, "the waiter woke with SUCCESS (0x%08X)", (unsigned)j.result);
    CHECK(poll1(ev) == STATUS_TIMEOUT, "the woken waiter consumed the auto-reset event");

    /* KeSetEvent (the thunk table's form) returns the previous state */
    if (native) {
        LONG p1 = xbox_KeSetEvent(ev, 0, FALSE), p2 = xbox_KeSetEvent(ev, 0, FALSE);
        CHECK(p1 == 0 && p2 == 1, "KeSetEvent previous states %d, %d", (int)p1, (int)p2);
        poll1(ev);
    }
    close_handle(ev);
    close_handle(nev);
}

static void test_semaphores_mutants(void)
{
    HANDLE sem = NULL, m = NULL;
    LONG prev = -1;
    NTSTATUS st;
    job j;
    HANDLE th;

    CHECK(xbox_NtCreateSemaphore(&sem, NULL, 1, 2) == STATUS_SUCCESS && sem, "NtCreateSemaphore");
    CHECK(xbox_NtReleaseSemaphore(sem, 1, &prev) == STATUS_SUCCESS && prev == 1, "release 1 -> prev %d", (int)prev);
    st = xbox_NtReleaseSemaphore(sem, 1, &prev);
    FIXED(st == (NTSTATUS)0xC0000047L, "a release past the limit is SEMAPHORE_LIMIT_EXCEEDED (st=0x%08X)", (unsigned)st);
    CHECK(poll1(sem) == STATUS_SUCCESS && poll1(sem) == STATUS_SUCCESS, "two counts to take");
    CHECK(poll1(sem) == STATUS_TIMEOUT, "and no third");
    close_handle(sem);

    CHECK(xbox_NtCreateMutant(&m, NULL, TRUE) == STATUS_SUCCESS && m, "NtCreateMutant owned");
    memset(&j, 0, sizeof(j));
    j.ev = m;
    th = spawn(t_release_mutant, &j);
    join(th);
    CHECK(j.result == STATUS_MUTANT_NOT_OWNED, "a release by another thread: MUTANT_NOT_OWNED (0x%08X)",
          (unsigned)j.result);
    CHECK(poll1(m) == STATUS_SUCCESS, "the owner waits on it again (recursive)");
    CHECK(xbox_NtReleaseMutant(m, &prev) == STATUS_SUCCESS, "the owner releases once");
    CHECK(xbox_NtReleaseMutant(m, &prev) == STATUS_SUCCESS, "and twice: free");
    FIXED(prev == 0, "NtReleaseMutant's previous state is the real one (got %d)", (int)prev);

    /* a thread that ends owning it: the next owner's wait says ABANDONED */
    memset(&j, 0, sizeof(j));
    j.ev = m;
    th = spawn(t_take_mutant_and_end, &j);
    join(th);
    CHECK(j.result == STATUS_SUCCESS, "the thread took the free mutant (0x%08X)", (unsigned)j.result);
    st = poll1(m);
    FIXED(st == (NTSTATUS)0x80, "abandoned by its ending owner: ABANDONED_WAIT_0 (st=0x%08X)", (unsigned)st);
    close_handle(m);
}

static void test_waits(void)
{
    HANDLE e[2], w32;
    NTSTATUS st;
    uint64_t t0;
    double ms;

    e[0] = ev_create(0, 1);
    e[1] = ev_create(0, 0);
    st = xbox_NtWaitForMultipleObjectsEx(2, e, 0 /* WaitAll */, FALSE, guest_timeout(0x114, 0));
    CHECK(st == STATUS_TIMEOUT, "wait-all with one clear: TIMEOUT (0x%08X)", (unsigned)st);
    st = poll1(e[0]);
    FIXED(st == STATUS_SUCCESS, "the wait-all took nothing: the set member is still set (0x%08X)", (unsigned)st);
    xbox_NtSetEvent(e[0], NULL);
    xbox_NtSetEvent(e[1], NULL);
    st = xbox_NtWaitForMultipleObjectsExMode(2, e, 0, 1, FALSE, guest_timeout(0x114, 0));
    CHECK(st == STATUS_SUCCESS, "wait-all with both set: SUCCESS (0x%08X)", (unsigned)st);
    CHECK(poll1(e[0]) == STATUS_TIMEOUT && poll1(e[1]) == STATUS_TIMEOUT, "and it took both");
    xbox_NtSetEvent(e[0], NULL);
    xbox_NtSetEvent(e[1], NULL);
    st = xbox_NtWaitForMultipleObjectsEx(2, e, 1 /* WaitAny */, FALSE, guest_timeout(0x114, 0));
    CHECK(st == STATUS_SUCCESS + 0, "wait-any: the lowest index (0x%08X)", (unsigned)st);
    CHECK(poll1(e[1]) == STATUS_SUCCESS, "and only that one");

    /* timeouts: relative 1.5 ms, absolute 3 ms ahead, never early */
    t0 = xnative_monotonic_100ns();
    st = xbox_NtWaitForSingleObjectEx(e[0], 1, FALSE, guest_timeout(0x118, -15000LL));
    ms = ms_since(t0);
    CHECK(st == STATUS_TIMEOUT, "relative timeout (0x%08X)", (unsigned)st);
    FIXED(ms >= 1.5, "a 1.5 ms wait is never early (%.3f ms)", ms);
    {
        LARGE_INTEGER now;

        xbox_KeQuerySystemTime(&now);
        t0 = xnative_monotonic_100ns();
        st = xbox_NtWaitForSingleObjectEx(e[0], 1, FALSE, guest_timeout(0x118, now.QuadPart + 30000LL));
        ms = ms_since(t0);
        CHECK(st == STATUS_TIMEOUT, "absolute timeout (0x%08X)", (unsigned)st);
        FIXED(ms >= 2.9, "an absolute 3 ms deadline is kept (%.3f ms)", ms);
    }
    t0 = xnative_monotonic_100ns();
    st = xbox_KeDelayExecutionThread(0, FALSE, guest_timeout(0x118, -25000LL));
    ms = ms_since(t0);
    CHECK(st == STATUS_SUCCESS, "KeDelayExecutionThread (0x%08X)", (unsigned)st);
    FIXED(ms >= 2.5, "a 2.5 ms delay is never early (%.3f ms)", ms);
    CHECK(xbox_KeDelayExecutionThread(0, FALSE, guest_timeout(0x118, 0)) == STATUS_SUCCESS, "a zero delay yields");

    /* the Ke forms on the same handles */
    st = xbox_KeWaitForSingleObject(e[0], 0, 0, FALSE, guest_timeout(0x114, 0));
    CHECK(st == STATUS_TIMEOUT, "KeWaitForSingleObject poll (0x%08X)", (unsigned)st);
    xbox_NtSetEvent(e[1], NULL);
    st = xbox_KeWaitForMultipleObjects(2, (PVOID *)e, 1, 0, 0, FALSE, guest_timeout(0x114, 0), NULL);
    CHECK(st == STATUS_SUCCESS + 1, "KeWaitForMultipleObjects wait-any (0x%08X)", (unsigned)st);

    /* a Win32 handle beside a sync handle (native: the 1 ms poll for mixed waits; old: both are Win32) */
    w32 = CreateEventW(NULL, TRUE, TRUE, NULL);
    {
        HANDLE mix[2];

        mix[0] = e[0];
        mix[1] = w32;
        st = xbox_NtWaitForMultipleObjectsEx(2, mix, 1, FALSE, guest_timeout(0x114, -100000LL));
        CHECK(st == STATUS_SUCCESS + 1, "a mixed wait-any finds the signaled Win32 event (0x%08X)", (unsigned)st);
    }
    CloseHandle(w32);
    close_handle(e[0]);
    close_handle(e[1]);
}

static void test_threads(void)
{
    job j;
    HANDLE th;
    long before = g_blocked;

    memset(&j, 0, sizeof(j));
    th = spawn(t_exit_1234, &j);
    if (native) {
        NTSTATUS st = xbox_NtWaitForSingleObject(th, FALSE, NULL);
        uint32_t code = 0;

        CHECK(st == STATUS_SUCCESS, "the thread object is signaled when it ends (0x%08X)", (unsigned)st);
        CHECK(xbox_SyncKind(th) == XBOX_SYNC_THREAD, "a thread handle is a sync handle");
        CHECK(xnative_thread_exit_status(xbox_SyncObject(th), &code) && code == 0x1234,
              "PsTerminateSystemThread's status 0x%X", code);
        close_handle(th);
        {   /* a wait that has to block (the thread above may have ended before the wait began) */
            HANDLE clear = ev_create(0, 0);

            before = g_blocked;
            xbox_NtWaitForSingleObjectEx(clear, 1, FALSE, guest_timeout(0x118, -20000LL));
            CHECK(g_blocked > before, "the guest-CPU hook ran before blocking (%ld times)", g_blocked - before);
            close_handle(clear);
        }
    } else {
        join(th);
    }

    /* KeAlertThread ends an alertable KernelMode delay with ALERTED */
    memset(&j, 0, sizeof(j));
    th = spawn(t_alertable_delay, &j);
    wait_phase(&j, 1);
    xbox_KeDelayExecutionThread(0, FALSE, guest_timeout(0x118, -200000LL));   /* 20 ms: it sleeps */
    xbox_KeAlertThread(th, 0);
    wait_phase(&j, 2);
    FIXED(j.phase == 2 && j.result == STATUS_ALERTED, "the alerted delay ended with ALERTED (0x%08X, phase %d)",
          (unsigned)j.result, j.phase);
    join(th);

    /* sync handles: duplicate and close */
    if (native) {
        HANDLE ev = ev_create(1, 1), dup = NULL;

        CHECK(xbox_NtDuplicateObject(ev, &dup, 0) == STATUS_SUCCESS && dup && dup != ev, "NtDuplicateObject");
        CHECK(xbox_SyncHandleClose(ev) == 1 && xbox_SyncObject(ev) == NULL, "the source closes");
        CHECK(poll1(dup) == STATUS_SUCCESS, "the duplicate still names the event");
        CHECK(xbox_SyncHandleClose(dup) == 1, "and closes");
        CHECK(xbox_SyncObject((HANDLE)(uintptr_t)0x1234) == NULL, "a Win32-looking value is not a sync handle");
    }
}

static void test_mirrors(void)
{
    volatile int32_t *slot = (volatile int32_t *)(void *)(guest + 0x204);
    HANDLE ev;
    NTSTATUS st;

    if (!native)
        return;                                 /* mirrors are the native path's */
    ev = ev_create(0, 0);
    xbox_SyncHandleSetMirrors(ev, slot, NULL);
    CHECK(*slot == 0, "mirror starts clear");
    xbox_NtSetEvent(ev, NULL);
    CHECK(*slot == 1, "SignalState mirrored into guest +4 on set");
    *slot = 0;                                  /* XDK code resets an event by storing 0 there */
    st = xbox_KeWaitForSingleObject(ev, 0, 0, FALSE, guest_timeout(0x114, 0));
    CHECK(st == STATUS_TIMEOUT, "a Ke wait takes the game's 0 first (0x%08X)", (unsigned)st);
    *slot = 1;
    st = xbox_KeWaitForSingleObject(ev, 0, 0, FALSE, guest_timeout(0x114, 0));
    CHECK(st == STATUS_SUCCESS && *slot == 0, "and the game's 1; the wait consumed it and cleared +4");
    xbox_SyncHandleClose(ev);
    *slot = 0x55;
    CHECK(*slot == 0x55, "a closed shadow handle no longer writes the slot");
}

static void test_critical_sections(void)
{
    PRTL_CRITICAL_SECTION cs = (PRTL_CRITICAL_SECTION)(void *)(guest + 0x400);
    volatile long counter = 0;
    job j[4];
    HANDLE th[4];
    int i;

    xbox_RtlInitializeCriticalSection(cs);
    xbox_RtlEnterCriticalSection(cs);
    xbox_RtlEnterCriticalSection(cs);
    CHECK(xbox_RtlTryEnterCriticalSection(cs) == TRUE, "TryEnter by the owner recurses");
    memset(&j[0], 0, sizeof(j[0]));
    j[0].cs = cs;
    th[0] = spawn(t_try_enter, &j[0]);
    join(th[0]);
    CHECK(j[0].result == FALSE, "TryEnter by another thread fails while it is held");
    xbox_RtlLeaveCriticalSection(cs);
    xbox_RtlLeaveCriticalSection(cs);
    xbox_RtlLeaveCriticalSection(cs);
    memset(&j[0], 0, sizeof(j[0]));
    j[0].cs = cs;
    th[0] = spawn(t_try_enter, &j[0]);
    join(th[0]);
    CHECK(j[0].result == TRUE, "and succeeds once it is free");

    for (i = 0; i < 4; i++) {
        memset(&j[i], 0, sizeof(j[i]));
        j[i].cs = cs;
        j[i].counter = &counter;
        j[i].loops = 50000;
        th[i] = spawn(t_cs_hammer, &j[i]);
    }
    for (i = 0; i < 4; i++)
        join(th[i]);
    CHECK(counter == 200000, "4 threads x 50000 nested enters: %ld", counter);
    if (native) {
        xbox_RtlLeaveCriticalSection(cs);       /* by a thread that doesn't hold it: nothing changes */
        CHECK(xbox_RtlTryEnterCriticalSection(cs) == TRUE, "a stray leave didn't break it");
        xbox_RtlLeaveCriticalSection(cs);
    }
}

int main(void)
{
    native = xbox_NativeSyncOn();
    guest = (uint8_t *)calloc(1, 0x10000);
    if (!guest)
        return 2;
    printf("xnative_kernel_wiring_test: %s path\n", native ? "native (xnative_sync)" : "old (Win32 over win32_compat)");
    test_events();
    test_semaphores_mutants();
    test_waits();
    test_threads();
    test_mirrors();
    test_critical_sections();
    printf("xnative_kernel_wiring_test (%s): %d checks, %s\n", native ? "native" : "old", checks,
           failures ? "FAILED" : "all passed");
    if (failures)
        printf("  %d failed\n", failures);
    free(guest);
    return failures ? 1 : 0;
}
