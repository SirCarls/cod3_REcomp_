/* [acct2-bro-game] Big Red One port: the view's settings from bro.toml (display.fov). See bro_view.c. */
#pragma once

#include <stdint.h>     /* [waw-decomp/bro1] 2026-12-01 widescreen */

/* Once a frame, before the next frame's view is made: puts the player's field of view into the game's. Does nothing
 * when display.fov isn't given. */
void bro_view_apply(void);

/* [waw-decomp/bro1] 2026-11-25 How much wider the picture is at display.fov than at the game's own angle (tangents;
 * 1 without display.fov), and CG_GetViewFov (0x0027A7B0) done with the game's own code plus that widening for the
 * game's other angles (sights, mounted guns, turrets). See bro_view.c. */
double bro_view_width_factor(void);
void bro_cg_get_view_fov(void);

/* [waw-decomp/bro1] bro_tweaks.c: input.sprint_seconds and the rest, put in once. */
void bro_tweaks_apply(void);

/* [waw-decomp/bro1] 2026-12-01 true widescreen (proof/PROOF-widescreen.md; bro_view.c). display.widescreen
 * (BRO_WIDESCREEN, true): the world drawn at the picture's own shape, Hor+ (the game's vertical angle kept, more to the
 * sides), culled with the same angles; display.widescreen_anamorphic (BRO_WIDESCREEN_ANAMORPHIC, false): the old way,
 * the game's own 16:9 mode stretched across the largest 16:9 picture. */
enum { BRO_WIDESCREEN_OFF, BRO_WIDESCREEN_HOR_PLUS, BRO_WIDESCREEN_ANAMORPHIC };
int bro_widescreen_mode(void);

/* ngl_present.c: the size of the picture this frame draws into (its target). */
void bro_widescreen_target(uint32_t width, uint32_t height);

/* The world's aspect (width / height) for that picture, or 0 when the game's own stands (Hor+ off, or a picture 4:3 or
 * narrower, which is drawn as the game's 4:3). */
double bro_widescreen_world_aspect(void);

/* [waw-decomp/bro1] 2026-12-07 display.aspect (BRO_ASPECT): the F2 window's reload; a changed shape shows at
 * the next frame. */
void bro_widescreen_reload(void);       /* [waw-decomp/bro1] 2026-12-07 */

/* Stand-ins (config/stand_in_functions.tsv): nglSetAspect 0x00061CC0 and CG_CalcFov 0x002843E0, each the game's own
 * code (sub_X_lifted) with the picture's aspect put in. */
void bro_ngl_set_aspect(void);
void bro_cg_calc_fov(void);

/* The game's HUD layout wanted now: 1 its 16:9 one (cg_widescreen 1), 0 its 4:3 one, -1 leave the game's choice. */
int bro_widescreen_wanted_layout(void);

/* Where the game's 2D goes in a world frame, in the game's units (480 down the picture), from the live picture and
 * display.hud_safe_area / display.hud_layout, computed afresh each call (nothing kept but the settings' text). */
struct bro_hud_place {
    int active;                 /* 0: the game's 2D as before (640 x 480) */
    int grouped;                /* the left, center and right groups land in different places */
    float screen_width;         /* the picture's width in units (480 x its aspect) */
    float layout_stretch;       /* 1 (the game's 4:3 layout) or 4/3 (its 16:9 layout, drawn for a 16:9 TV) */
    float layout_width;         /* 640 x layout_stretch */
    float scale;                /* the layout's size in the safe area (1: as on a TV of that shape) */
    float group_x[3];           /* where the layout's left edge goes for its left, center and right groups */
    float top;                  /* where the layout's top goes */
    float safe_x, safe_y, safe_w, safe_h;   /* the safe area */
};
enum { BRO_HUD_LEFT, BRO_HUD_CENTER, BRO_HUD_RIGHT };
void bro_widescreen_hud_place(int game_layout_wide, struct bro_hud_place *place);
