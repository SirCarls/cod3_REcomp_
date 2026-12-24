/* [waw-decomp/bro1] 2026-12-01 Big Red One port: the game's button prompts as the player's keys (bro_key_prompts.c).
 * See O/proof/PROOF-hint-glyphs.md. */
#pragma once

#include <stddef.h>

/* The game's [ACTION] resolver (0x0032EED0, reached through a vtable; the stand-in table's "native" row): the
 * original runs, then the `~token` it returned is noted with the action the [ACTION] named. */
void bro_ui_resolve_action_token(void);

/* From bro_pad.c's poll (the game's thread): whether the controller and the keyboard or mouse were used this poll,
 * and whether a controller is open (the first device before any input). */
void bro_key_prompts_input(int pad_used, int kbm_used, int controller_open);

/* Whether the icon font's glyphs are drawn as the player's keys now: input.key_prompts on and the keyboard or the
 * mouse used last (BRO_PROMPT_DEVICE=kbm|pad forces the device, for tests). */
int bro_key_prompts_keys_now(void);

/* The key for one of the icon font's characters (33-49) as the cap shows it ("F", "SPACE", "MOUSE1", "1/2");
 * 0 when there is none (the game's own glyph is drawn then). */
int bro_key_prompts_name(unsigned char c, char *out, size_t size);

/* [waw-decomp/bro1] 2026-12-01 M8: the last device used (-1 none yet, 0 the controller, 1 the keyboard or mouse),
 * tracked whether or not input.key_prompts is on; bro_pad_kbm_in_use (the sticky-aim gate) reads it. */
int bro_key_prompts_last_device(void);

/* [waw-decomp/bro1] 2026-12-01 glyphkit: input.glyphkit (BRO_GLYPHKIT, false), 0 in a build without glyphkit. On, the
 * resolver's L3 / R3 words become these one-character strings, drawn as glyphkit's L3 / R3 by ngl_font.c (and
 * bro_key_prompts_name gives their key on the keyboard). */
#define BRO_PROMPT_L3   0x1C
#define BRO_PROMPT_R3   0x1D
int bro_key_prompts_glyphkit(void);

/* [waw-decomp/bro1] 2026-12-01 one setting for the glyph suite (F2 > INTERFACE > Prompts > Button prompts, the menus
 * thread's f2glyph rows): interface.glyph_suite (BRO_GLYPH_SUITE, false; input.glyphkit / BRO_GLYPHKIT read as its
 * old name), interface.glyph_family (BRO_GLYPH_FAMILY, "auto"), interface.glyph_shape (BRO_GLYPH_SHAPE, "filled").
 * The F2 rows call the reload (bro_f2_store.cpp), so a change shows at once: the readers compare the generation. */
void bro_key_prompts_glyph_reload(void);
unsigned bro_key_prompts_glyph_generation(void);
