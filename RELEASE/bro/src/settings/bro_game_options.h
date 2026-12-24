/* [menus-native] 2026-11-30 Big Red One's own Options page's settings (the pause menu's Options: invert look,
 * vibration, look speeds, crosshair, friendly names, music volume, subtitles, tank controls, aim toggle) and the
 * controller layout, for the F2 store and so the native Options page: read from the game's memory, changed through
 * the game's own apply (0x00331340, what its page runs when it closes), and kept in bro.toml's [game].
 *
 * The facts, read from the campaign program (default.xbe) with capstone (W/results/menus-native/brorows/PROOF.md):
 *   the profile block 0x008DCE68..0x008DCE8B (subtitles +0x00, crosshair +0x01, friendly names +0x02, tank controls
 *   +0x04 (int), aim toggle +0x08, invert +0x09, vibration +0x0A, look speed x +0x0C, y +0x10 (ints 0..50), layout
 *   +0x14 (0..3), music volume +0x20 (0..50)); the game's Options screen (the in-game manager's screen 1, vtable
 *   0x0082A388) holds the same values while it is open (+0xA4..+0xC2), loaded by 0x003291A0, defaults 0x00329330,
 *   changed by 0x0031F050, applied by 0x00331340 (esi = the screen; plain ret).
 *
 * Every call on the game's thread. */
#pragma once

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 1 for one of the keys below ("game.subtitles", ...). */
int bro_game_option_known(const char *key);
/* Its default, as the game's Reset to Defaults has it ("true", "25", ...); NULL for an unknown key. */
const char *bro_game_option_default(const char *key);
/* Its value as text: the game's while a level runs, else the kept one, else the default. 1 when known. */
int bro_game_option_get(const char *key, char *out, size_t size);
/* A change: kept (bro.toml's [game] at the next save) and put into the game at this frame's end. 0, or -1 for an
 * unknown key or a value out of range. */
int bro_game_option_set(const char *key, const char *value);

/* Once a frame, at its end (bro_game_cvars_frame): the kept values go in once a level runs, the changes go in, and a
 * change the game's own page made is kept. */
void bro_game_options_frame(void);

#ifdef __cplusplus
}
#endif
