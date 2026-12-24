/* Big Red One port: which quads belong together on the screen.
 *
 * With the HUD's safe area at the picture's edges, or the 4:3 layout in a wide one, ngl_present.c moves the left, middle
 * and right thirds of the 2D apart. It has to know what must not be parted: a prompt is drawn as many quads, and by the
 * time they are placed nothing in them says so. UITextLine_Draw (0x00320CE0) sends a line as one nglListAddText a
 * token, the words in one font and the buttons in another; a key cap and a glyphkit picture are quads without a
 * texture; HudCompHint_Draw (0x003110E0) adds an icon beside its text. Guessing from the quads' textures and
 * distances took each of those for a thing of its own, so a prompt across a third's border came apart, its button away
 * from its words. The game does know: each prompt is one call of the functions below, so what they draw is one item. */
#include "ngl_screen_item.h"

void sub_0030F900_lifted(void);         /* the game's own bodies (the recompiler's names for them) */
void sub_003110E0_lifted(void);

static unsigned open_pairs;
static uint32_t last_item;

void ngl_screen_item_begin(void)
{
    if (!open_pairs++ && !++last_item)
        last_item = 1;                  /* 0 means no item */
}

void ngl_screen_item_end(void)
{
    if (open_pairs)
        open_pairs--;
}

uint32_t ngl_screen_item_now(void)
{
    return open_pairs ? last_item : 0;
}

void bro_ui_text_lines_draw(void)
{
    ngl_screen_item_begin();
    sub_0030F900_lifted();
    ngl_screen_item_end();
}

void bro_hud_hint_draw(void)
{
    ngl_screen_item_begin();
    sub_003110E0_lifted();
    ngl_screen_item_end();
}
