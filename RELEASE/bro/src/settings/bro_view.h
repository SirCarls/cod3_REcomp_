/* [acct2-bro-game] Big Red One port: the view's settings from bro.toml (display.fov). See bro_view.c. */
#pragma once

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
