/* [waw-decomp/bro1-native1] 2026-12-07 audit item M (proof/METHOD-CHECK.md, item M): a file read's completion runs
 * as soon as the read is issued, not at the next frame, so how fast files and films stream doesn't follow the frame
 * rate.
 *
 * Why. main.c turns on deferred I/O APCs (xbox_SetDeferredIoApc(1)): ReadFileEx reads the data at once, but the
 * completion routine waits in a per-thread queue until an alertable wait or the frame end drains it
 * (ngl_frame_clock.c -> xbox_RunDeferredIoApcs). The game's file device polls with SleepEx(0, TRUE)
 * (FileDeviceXapi_Poll 0x000CBC00), so level loads drain often and don't follow the frame rate (Omaha 23.3 to
 * 23.9 s at 20, 30 and 60 fps). Films don't poll: Movie_QueueReads' completions (Movie_OnReadComplete 0x000CF7C0)
 * ran once per frame, so at 20 fps a film got a third of the reads it gets at 60.
 *
 * What. Two stand-ins that run the game's own function and then drain this thread's queue:
 *
 *   FileDevice_IssueIo 0x000CB8D0 (cdecl, plain ret): issues the request through the device (FileDeviceXapi_Issue
 *     0x000CBB70: ReadFileEx, completion 0x000CBB50 -> FileDevice_OnIoComplete 0x000CB9B0) and then marks it pending
 *     (+0x40 = 1). Draining after it returns keeps that order (the completion clears what the issue set; run inside
 *     ReadFileEx it would clear it first, the Brotherhood of Steel streamer bug kernel_bridge.c describes).
 *   Movie_QueueReads 0x000CF1E0 (cdecl, plain ret): queues the film's next reads; drained the same way.
 *
 * The drain (xbox_RunDeferredIoApcs) copies the queue out before delivering, so a completion that issues the next
 * read queues it for the next drain instead of recursing, and it leaves eax (the function's result) as it was. The
 * queue is per thread and a read's completion is queued on the thread that issued it, so this runs it on the same
 * thread it always ran on. ebx, esi, edi and ebp: the completion routines are the game's own stdcall code.
 *
 * On by default (2026-12-08, coordinator 16:20: runs n17 and bn1k17's, 5 caps on Linux and Wine, everything landed on
 * at once); BRO_FILE_IO_IMMEDIATE=0 turns it off: the game's function alone, as before. No outside code; the names come from dev/bro-decomp/bro_sp/names.tsv. */
#include <stdint.h>
#include <stdlib.h>

void sub_000CB8D0_lifted(void);     /* FileDevice_IssueIo */
void sub_000CF1E0_lifted(void);     /* Movie_QueueReads */
int xbox_RunDeferredIoApcs(void);   /* xboxrecomp kernel_bridge.c */

void bro_file_device_issue_io(void);
void bro_movie_queue_reads(void);

static int file_io_immediate(void)
{
    static int setting = -1;

    if (setting < 0) {
        const char *value = getenv("BRO_FILE_IO_IMMEDIATE");
        setting = (value && value[0] == '0') ? 0 : 1;
    }
    return setting;
}

void bro_file_device_issue_io(void)
{
    sub_000CB8D0_lifted();
    if (file_io_immediate())
        xbox_RunDeferredIoApcs();
}

void bro_movie_queue_reads(void)
{
    sub_000CF1E0_lifted();
    if (file_io_immediate())
        xbox_RunDeferredIoApcs();
}
