/* Big Red One port: which quads belong together on the screen. See ngl_screen_item.c. */
#pragma once
#include <stdint.h>

/* The quads added between begin and end are one item: when the HUD's sides are placed apart, it moves as a whole.
 * Pairs may nest; the outermost pair is the item. */
void ngl_screen_item_begin(void);
void ngl_screen_item_end(void);

/* The item being drawn now, 0 outside of one. Numbers are not reused within a frame. */
uint32_t ngl_screen_item_now(void);

/* The game's functions that draw one item each, with its words, button pictures and icons (stand_in_functions.tsv). */
void bro_ui_text_lines_draw(void);      /* UIText_Draw 0x0030F900 */
void bro_hud_hint_draw(void);           /* HudCompHint_Draw 0x003110E0 */
