/* [waw-decomp/bro1] 2026-12-07 add23: Big Red One's hooks for the shared crosshair (f2::xhair, the F2 window's
 * CROSSHAIR page). See bro_xhair.cpp; the game side is ngl_present.c [waw-decomp/bro1] 2026-12-07
 * (ngl_present_crosshair_quad, xhair_draw). [waw-decomp/bro1] 2026-12-07 */
#pragma once                                                                        /* [waw-decomp/bro1] 2026-12-07 */
#include <stdint.h>                                                                 /* [waw-decomp/bro1] 2026-12-07 */
#ifdef __cplusplus                                                                  /* [waw-decomp/bro1] 2026-12-07 */
extern "C" {                                                                        /* [waw-decomp/bro1] 2026-12-07 */
#endif                                                                              /* [waw-decomp/bro1] 2026-12-07 */
/* [waw-decomp/bro1] 2026-12-07 What the game's hip-fire crosshair was this frame, in target pixels. */
struct bro_xhair_view {                                                             /* [waw-decomp/bro1] 2026-12-07 */
    float cx, cy;           /* [waw-decomp/bro1] 2026-12-07 its middle */
    float height, width;    /* [waw-decomp/bro1] 2026-12-07 the screen's 480 lines and its width */
    float rgba[4];          /* [waw-decomp/bro1] 2026-12-07 the game's color, its alpha with the game's fades */
    float spread;           /* [waw-decomp/bro1] 2026-12-07 the spread ticks' offset, screen units */
};                                                                                  /* [waw-decomp/bro1] 2026-12-07 */
/* [waw-decomp/bro1] 2026-12-07 A run of equal pixels: x, y, width, height in target pixels and its color (D3DCOLOR,
 * straight alpha). [waw-decomp/bro1] 2026-12-07 */
struct bro_xhair_run {                                                              /* [waw-decomp/bro1] 2026-12-07 */
    int x, y, w, h;                                                                 /* [waw-decomp/bro1] 2026-12-07 */
    uint32_t argb;                                                                  /* [waw-decomp/bro1] 2026-12-07 */
};                                                                                  /* [waw-decomp/bro1] 2026-12-07 */
/* [waw-decomp/bro1] 2026-12-07 Once a frame, on the thread that draws (the F2 window's): binds crosshair.player1 the
 * first time, then takes in a change made elsewhere (the file, BRO_CROSSHAIR, the [waw-decomp/bro1] 2026-12-07
 * window's page). [waw-decomp/bro1] 2026-12-07 */
void bro_xhair_frame(void);                                                         /* [waw-decomp/bro1] 2026-12-07 */
/* [waw-decomp/bro1] 2026-12-07 1 while the player's own crosshair replaces the game's hip-fire one, else 0. Any
 * thread. [waw-decomp/bro1] 2026-12-07 */
int bro_xhair_replaces_game(void);                                                  /* [waw-decomp/bro1] 2026-12-07 */
/* [waw-decomp/bro1] 2026-12-07 The player's crosshair for `view` as at most `most` runs; returns how many (0 while
 * it is off). [waw-decomp/bro1] 2026-12-07 */
unsigned bro_xhair_runs(const struct bro_xhair_view *view,                         /* [waw-decomp/bro1] 2026-12-07 */
                        struct bro_xhair_run *runs,                                 /* [waw-decomp/bro1] 2026-12-07 */
                        unsigned most);                                             /* [waw-decomp/bro1] 2026-12-07 */
/* [waw-decomp/bro1] 2026-12-07 The F2 store's reload for crosshair.player1: nothing to do, bro_xhair_frame reads it
 * every frame. [waw-decomp/bro1] 2026-12-07 */
void bro_xhair_reload(void);                                                        /* [waw-decomp/bro1] 2026-12-07 */
#ifdef __cplusplus                                                                  /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
#endif                                                                              /* [waw-decomp/bro1] 2026-12-07 */
