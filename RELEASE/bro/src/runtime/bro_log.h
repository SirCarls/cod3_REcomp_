/* bro_log.h: a log that goes to a file on a disk is written by a thread of its own. [bro1-native1] 2026-12-15
 *
 * stdout and stderr are unbuffered, so each line is a write by the thread that says it, mostly the game's. A busy disk
 * can hold one such write for a second and more, and the picture stood still with it. With a file as its target the
 * lines go through a pipe, and the thread here writes them; on Windows stderr gathers them for up to 5 ms first, as each
 * character would be a pipe write of its own there. A console or a pipe is left as it is. BRO_LOG_THREAD=0
 * writes directly, as before. */
#ifndef BRO_LOG_H
#define BRO_LOG_H

#ifdef __cplusplus
extern "C" {
#endif

/* Once, at the start of main. */
void bro_log_start(void);

/* Waits until what was said so far is in the file, at most two seconds. Safe in a signal handler. */
void bro_log_drain(void);

/* Ends the thread and gives stdout and stderr their file back: before the program starts itself again, and at exit. */
void bro_log_stop(void);

#ifdef __cplusplus
}
#endif

#endif
