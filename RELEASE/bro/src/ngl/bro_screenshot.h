/* [waw-decomp/bro1] 2026-11-25 Big Red One: screenshots of the game's picture (bro_screenshot.c), for the F2 window's
 * Screenshots row and the game's own nglSaveScreenshot. */
#pragma once

#include <stddef.h>                                                                  /* [waw-decomp/bro1] 2026-12-07 */
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Any thread, any time: asks for a screenshot of the next frame the port draws (userdata/logs/screenshots/
 * shot-YYYYMMDD-HHMMSS.png next to bro.toml). It only sets an atomic flag; the frame is read back when it is drawn
 * and the PNG is written on a thread of its own, so the caller and the game never wait. */
void bro_screenshot_request(void);

/* The drawing (ngl_present.c), once a frame before the draw: 1 when this frame is to be read back (a request, or
 * display.screenshot_every's timer: auto-*.png). */
int bro_screenshot_frame_wanted(void);

/* 1 between bro_screenshot_frame_wanted saying yes and the frame being read back: the F2 window leaves that frame
 * alone (it draws into the same picture), so a screenshot holds only the game's picture. */
int bro_screenshot_this_frame(void);

/* After the draw, with the frame read back (ngl_vk_target_pixels: RGBA, width x height) and the color table the
 * window shows it through (ramp[3][256], or NULL for none): copies it for the writer thread and returns. */
void bro_screenshot_frame_drawn(const uint8_t *pixels, uint32_t width, uint32_t height,
                                const uint8_t (*ramp)[256]);

/* nglSaveScreenshot (0x000634D0), the game's own: a screenshot request. */
void bro_ngl_save_screenshot(void);

/* The writer thread, shared. The screenshots' PNGs and the test dumps' [waw-decomp/bro1] 2026-12-07
 * pictures (ngl_present.c save_target: BRO_VK_DUMP, F2's test "shot") are [waw-decomp/bro1] 2026-12-07
 * written on it, in the order handed over, so no frame waits for a file. [waw-decomp/bro1] 2026-12-07
 * Its queue holds BRO_WRITER_SLOTS jobs; a job that finds it full is the [waw-decomp/bro1] 2026-12-07
 * caller's to drop (and log). At exit (atexit, registered when the thread [waw-decomp/bro1] 2026-12-07
 * starts) bro_writer_shutdown lets it finish what is queued for up to [waw-decomp/bro1] 2026-12-07
 * BRO_WRITER_DRAIN_MS, stops it, joins it and removes the .part file of a [waw-decomp/bro1] 2026-12-07
 * job it stopped half way (only that one). */                                       /* [waw-decomp/bro1] 2026-12-07 */
#define BRO_WRITER_SLOTS 4                                                           /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
/* A job: run(job, 0) writes and frees it; run(job, 1) only frees it (the [waw-decomp/bro1] 2026-12-07
 * queue thrown away at exit). Runs on the writer thread. */                         /* [waw-decomp/bro1] 2026-12-07 */
typedef void (*bro_writer_job)(void *job, int discard);                              /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
/* From the drawing's thread. 1: queued (the writer owns job now); 0: the [waw-decomp/bro1] 2026-12-07
 * queue is full or the writer has stopped (job is still the caller's); [waw-decomp/bro1] 2026-12-07
 * -1: no writer thread (no SDL3, or it couldn't start): the caller does [waw-decomp/bro1] 2026-12-07
 * the work itself. */                                                               /* [waw-decomp/bro1] 2026-12-07 */
int bro_writer_submit(bro_writer_job run, void *job);                                /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
/* Free slots in the queue now (BRO_WRITER_SLOTS before the first job, or [waw-decomp/bro1] 2026-12-07
 * with no thread; 0 once it has stopped): a caller can skip a copy that [waw-decomp/bro1] 2026-12-07
 * would be dropped. */                                                              /* [waw-decomp/bro1] 2026-12-07 */
int bro_writer_room(void);                                                           /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
/* data to path through path.part: written (in pieces, stopping when [waw-decomp/bro1] 2026-12-07
 * bro_writer_stopping says so), put on the disk when durable, then renamed [waw-decomp/bro1] 2026-12-07
 * over path in one step (bro_rename_replace). The .part is removed on any [waw-decomp/bro1] 2026-12-07
 * failure. NULL when written, else why not. Any thread. */                          /* [waw-decomp/bro1] 2026-12-07 */
const char *bro_writer_write_file(const char *path, const void *data, size_t size,   /* [waw-decomp/bro1] 2026-12-07 */
                                  int durable);                                      /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
/* 1 once bro_writer_shutdown has asked the running job to stop. [waw-decomp/bro1] 2026-12-07 */
int bro_writer_stopping(void);                                                       /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
/* At exit; also safe to call earlier, and more than once. [waw-decomp/bro1] 2026-12-07 */
void bro_writer_shutdown(void);                                                      /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
#ifdef __cplusplus
}
#endif
