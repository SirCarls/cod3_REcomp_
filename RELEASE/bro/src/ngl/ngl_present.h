/* [acct2-bro] Big Red One port: the picture each frame ends with, through ngl_vk. See ngl_present.c. */
#pragma once
#include <stdint.h>

/* What nglEndFrame's Present does: draws this frame's picture. Called once a frame, before the frame interval's wait. */
void ngl_present_frame(void);

/* [waw-decomp/bro1] 2026-12-01 glyphkit: target pixels a game 2D unit across (*sx) and down (*sy), and where the
 * game's (0, 0) lands on the target (*ox, *oy); each may be NULL. See ngl_present.c. */
void ngl_present_pixels_per_unit(float *sx, float *sy, float *ox, float *oy);
/* [waw-decomp/bro1] 2026-12-07 add23: display.shadows read again at the next frame (F2). See ngl_present.c. */
void ngl_present_shadows_reload(void);                                              /* [waw-decomp/bro1] 2026-12-07 */
/* [waw-decomp/bro1] 2026-12-07 add23: ngl_quad_add asks this for each game quad first: 1 when it is a piece of the
 * game's hip-fire crosshair and the player's own crosshair replaces it (the piece is [waw-decomp/bro1] 2026-12-07
 * then kept out of the frame and noted), else 0. See ngl_present.c, xhair_draw. [waw-decomp/bro1] 2026-12-07 */
struct ngl_quad;                                                                    /* [waw-decomp/bro1] 2026-12-07 */
int ngl_present_crosshair_quad(const struct ngl_quad *q);                           /* [waw-decomp/bro1] 2026-12-07 */
/* Where NGL draws this scene (a guest address) among the frame's scenes: 0 is first, the root is last; -1 when the
 * frame's tree doesn't hold it. For the frame being drawn (the tree is read before the quads are). */
int ngl_present_scene_rank(uint32_t scene);

/* [bro1-native1] 2026-12-15 what the last frame had to make before it could draw, and how long that took (ns), for the
 * log's slow frames (ngl_frame_clock.c). */
struct ngl_present_made {
    unsigned textures, sections;
    int64_t texture_ns, section_ns, vulkan_ns;  /* vulkan_ns: ngl_vk's own part of the frame, its pipelines too */
    int64_t events_ns, window_ns, title_ns;     /* SDL's events; the window's size, focus and mouse; its title */
};
void ngl_present_last_made(struct ngl_present_made *made);
