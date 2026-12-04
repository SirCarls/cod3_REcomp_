/* [waw-decomp/bro1] 2026-11-25 Big Red One: screenshots of the game's picture (bro_screenshot.c), for the F2 window's
 * Screenshots row and the game's own nglSaveScreenshot. */
#pragma once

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

#ifdef __cplusplus
}
#endif
