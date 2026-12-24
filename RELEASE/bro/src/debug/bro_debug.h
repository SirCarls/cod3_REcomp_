/* Big Red One port: crash reports and write guards (bro_debug.c). */
#pragma once
#ifdef __cplusplus                                                                  /* [waw-decomp/bro1] 2026-12-07 */
extern "C" {                                                                        /* [waw-decomp/bro1] 2026-12-07 */
#endif                                                                              /* [waw-decomp/bro1] 2026-12-07 */

/* Call once the game's image is in guest memory, before the game starts. Reads BRO_FAULT_REPORT, BRO_WRITE_GUARD
 * and BRO_GUARD_MIRRORS. */
void bro_debug_init(void);
/* The stall watchdog (bro_debug.c): debug.stall_watchdog / BRO_STALL_WATCHDOG=1, off by [waw-decomp/bro1] 2026-12-07
 * default (test runs set the variable). A detached thread looks every 0.25 s at the [waw-decomp/bro1] 2026-12-07
 * frames ended and the file reads done; when neither has moved for more than 5 s it [waw-decomp/bro1] 2026-12-07
 * writes a block of "[stall]" lines, then one every 30 s while it lasts: the main loop's [waw-decomp/bro1] 2026-12-07
 * stage, the sound threads' states and for how long, the last file read, and each BRO [waw-decomp/bro1] 2026-12-07
 * lock held (its owner thread and the file:line that took it) or waited for. On Linux [waw-decomp/bro1] 2026-12-07
 * also backtraces (its own, and by SIGUSR2 the main thread's and each lock holder's). [waw-decomp/bro1] 2026-12-07
 * The notes below are plain stores, made only while it is on. [waw-decomp/bro1] 2026-12-07 */
extern int bro_stall_on;                                                            /* [waw-decomp/bro1] 2026-12-07 */
/* where a thread is, a label (a string literal) and since when: the main loop (pump, [waw-decomp/bro1] 2026-12-07
 * game frame, server step, present, frame wait); SDL's audio thread (in our callback or [waw-decomp/bro1] 2026-12-07
 * not); the sound device (open, close, SDL's audio restart, the watcher's sleep); the [waw-decomp/bro1] 2026-12-07
 * streams (a packet read from its file, a packet decoded into its ring) [waw-decomp/bro1] 2026-12-07 */
enum {                                                                              /* [waw-decomp/bro1] 2026-12-07 */
    BRO_STALL_MAIN,                                                                 /* [waw-decomp/bro1] 2026-12-07 */
    BRO_STALL_CALLBACK,                                                             /* [waw-decomp/bro1] 2026-12-07 */
    BRO_STALL_DEVICE,                                                               /* [waw-decomp/bro1] 2026-12-07 */
    BRO_STALL_REFILL,                                                               /* [waw-decomp/bro1] 2026-12-07 */
    BRO_STALL_LABELS                                                                /* [waw-decomp/bro1] 2026-12-07 */
};                                                                                  /* [waw-decomp/bro1] 2026-12-07 */
void bro_stall_set_label(int which, const char *label);                             /* [waw-decomp/bro1] 2026-12-07 */
#define BRO_STALL_LABEL(which, label)                                               /* [waw-decomp/bro1] 2026-12-07 */ \
    do { if (bro_stall_on) bro_stall_set_label((which), (label)); } while (0)       /* [waw-decomp/bro1] 2026-12-07 */
/* progress: a frame ended (ngl_frame_clock.c), a file read done (bro_media.c: offset, [waw-decomp/bro1] 2026-12-07
 * asked, got), a file opened (the kernel's path hook, set by bro_stall_init) [waw-decomp/bro1] 2026-12-07 */
void bro_stall_frame_done(void);                                                    /* [waw-decomp/bro1] 2026-12-07 */
void bro_stall_read_done(const char *what, unsigned long long offset,               /* [waw-decomp/bro1] 2026-12-07 */
                         unsigned asked, unsigned got);                             /* [waw-decomp/bro1] 2026-12-07 */
/* the locks noted, who holds each (thread, file:line, since) and who waits for it: [waw-decomp/bro1] 2026-12-07
 * bro_sound.c's mix_lock (LOCK/UNLOCK: the callback, the game's sound calls, the clock), [waw-decomp/bro1] 2026-12-07
 * api_lock (SDL's audio calls: open, close, restart) and watch_lock (the watcher's [waw-decomp/bro1] 2026-12-07
 * sleep, wake()); bro_f2.cpp's g_mouse_mutex (the mouse's motion: SDL's event thread, [waw-decomp/bro1] 2026-12-07
 * the pad). BRO_STALL_LOCK(lock, take) wraps the call that takes it, [waw-decomp/bro1] 2026-12-07
 * BRO_STALL_UNLOCK(lock, give) the one that frees it. [waw-decomp/bro1] 2026-12-07 */
enum {                                                                              /* [waw-decomp/bro1] 2026-12-07 */
    BRO_LOCK_MIXER,                                                                 /* [waw-decomp/bro1] 2026-12-07 */
    BRO_LOCK_SOUND_API,                                                             /* [waw-decomp/bro1] 2026-12-07 */
    BRO_LOCK_SOUND_WATCH,                                                           /* [waw-decomp/bro1] 2026-12-07 */
    BRO_LOCK_F2_MOUSE,                                                              /* [waw-decomp/bro1] 2026-12-07 */
    BRO_LOCKS                                                                       /* [waw-decomp/bro1] 2026-12-07 */
};                                                                                  /* [waw-decomp/bro1] 2026-12-07 */
void bro_stall_lock_wait(int lock, const char *file, int line);                     /* [waw-decomp/bro1] 2026-12-07 */
void bro_stall_lock_taken(int lock, const char *file, int line);                    /* [waw-decomp/bro1] 2026-12-07 */
void bro_stall_lock_freed(int lock);                                                /* [waw-decomp/bro1] 2026-12-07 */
#define BRO_STALL_LOCK(lock, take)                                                  /* [waw-decomp/bro1] 2026-12-07 */ \
    do {                                                                            /* [waw-decomp/bro1] 2026-12-07 */ \
        if (bro_stall_on) {                                                         /* [waw-decomp/bro1] 2026-12-07 */ \
            bro_stall_lock_wait((lock), __FILE__, __LINE__);                        /* [waw-decomp/bro1] 2026-12-07 */ \
            take;                                                                   /* [waw-decomp/bro1] 2026-12-07 */ \
            bro_stall_lock_taken((lock), __FILE__, __LINE__);                       /* [waw-decomp/bro1] 2026-12-07 */ \
        } else {                                                                    /* [waw-decomp/bro1] 2026-12-07 */ \
            take;                                                                   /* [waw-decomp/bro1] 2026-12-07 */ \
        }                                                                           /* [waw-decomp/bro1] 2026-12-07 */ \
    } while (0)                                                                     /* [waw-decomp/bro1] 2026-12-07 */
#define BRO_STALL_UNLOCK(lock, give)                                                /* [waw-decomp/bro1] 2026-12-07 */ \
    do { if (bro_stall_on) bro_stall_lock_freed(lock); give; } while (0)            /* [waw-decomp/bro1] 2026-12-07 */
/* once, on the main thread, after bro_debug_init: reads the setting; starts nothing when [waw-decomp/bro1] 2026-12-07
 * it is off [waw-decomp/bro1] 2026-12-07 */
void bro_stall_init(void);                                                          /* [waw-decomp/bro1] 2026-12-07 */
#ifdef __cplusplus                                                                  /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
#endif                                                                              /* [waw-decomp/bro1] 2026-12-07 */
