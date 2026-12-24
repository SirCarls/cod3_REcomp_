# glyphkit

The button glyphs every game in the project shares: controller buttons for every family, keyboard keys and mouse
buttons, drawn from our own vector shapes straight at the size they are shown. [glyph-suite] 2026-12-01

Owner, 2026-12-01: "make ALL kinds of glyphs really make this a suite for the player to choose their customization.
This needs to apply to all games", "like alternate xbox types and playstation or nintendo".

## What is in it

| Families | Looks the player picks | Sizes |
|---|---|---|
| Xbox (original: BLACK / WHITE), Xbox 360, Xbox One, Xbox Series (SHARE), PlayStation 2, 3, 4, 5, Switch Pro, Joy-Con, GameCube, Steam Deck (L4 R4 L5 R5, trackpads), Generic (position diamond), Keyboard and mouse | color: original (close to the pad's own), mono (one color), theme (the game's accent on its fill: CoD3's gold), custom (theme plus four face colors), rainbow; shape: filled or outline; drop shadow on/off; size 0.6-2.0 of the text | any: a glyph is rasterized for the height it is drawn at in output pixels (4 px and up), never scaled from a bitmap |

Every button by position (south, east, west, north, shoulders, triggers, stick clicks, sticks and their directions,
D-pad and its directions, start, back, guide, touch pad, capture, BLACK / WHITE, back paddles), every mouse button
and wheel, and any key by name (`SPACE`, `F`, `LSHIFT` ... shortened to fit). A family without a button (a GameCube
has no BACK) draws the generic set's picture, so nothing is ever blank.

`auto` follows the device in the player's hands: `gk_family_from_device(vendor, product, name)` (USB ids and
names; Xbox 360 / One / Series, DualShock 3 / 4, DualSense, Switch Pro, Joy-Con, GameCube adapter, Steam Deck)
and the keyboard/mouse-in-use answer of `inputkit/activity.h`; `gk_resolve_family` gives what to draw.

## Using it

```cmake
if(NOT GLYPHKIT_DIR)
    get_filename_component(GLYPHKIT_DIR "${XPLAT_DIR}/../glyphkit" ABSOLUTE)
endif()
include("${GLYPHKIT_DIR}/cmake/Glyphkit.cmake")
glyphkit_add_library()
target_link_libraries(my_game PRIVATE glyphkit::glyphkit)   # C++ game
glyphkit_link_c(my_game)                                    # C game (links as C++)
```

```c
#include "glyphkit/glyphkit.h"
gk_style style;                       /* one per local player */
gk_style_default(&style);
gk_style_parse(&style, my_setting);   /* "family=ps5 color=original shape=filled size=1.0 ..." */
gk_family f = gk_resolve_family(&style, gk_family_from_device(vid, pid, name), on_keyboard, GK_FAMILY_XBOX360);
const gk_image* im = gk_cache_get(cache, &style, f, GK_BTN_SOUTH, NULL, text_px_in_output_pixels, now_ms);
/* im->rgba: premultiplied RGBA8, im->width x im->height; im->key: same key, same pixels (re-upload only on change).
   Draw it one texel per pixel at a whole-pixel position. Straight-alpha blending: divide by alpha first. */
```

Rules for the game side: hand in the text height in OUTPUT pixels (the live viewport mapping, never a fixed number);
draw at whole pixels with nearest filtering; pass a real-time clock in ms (the rainbow steps every 83 ms of it,
never per frame); keep one style per local player for split screen.

Menu rows: `gk_family_key/label`, `gk_color_key/label`, `gk_shape_key/label` list the choices; store the text from
`gk_style_format`. Suggested names: `<game>_glyphs` for player 1 and `<game>_glyphs_p2` .. `_p4` (empty: player 1's).

## Tests

```sh
cmake -S glyphkit -B build-glyphkit -DGLYPHKIT_BUILD_TESTS=ON && cmake --build build-glyphkit -j
ctest --test-dir build-glyphkit --output-on-failure
build-glyphkit/glyphkit_sheet OUT_DIR 40   # preview sheets: every set, every look, every size
```

`glyphkit_test`: every family x every button x 5 sizes and every look; heights follow the text, widths double with
it (drawn, not scaled); same inputs give the same bytes; style text round trip; device ids; the cache.
`glyphkit_test_frame_rate`: at 20, 30, 60, 144, 1000 fps and an uneven rate, the picture at each moment is the same,
the rainbow takes exactly 6 s a turn and 72 steps, a still look never changes.

## Art and license

All shapes are our own geometry and our own stroke font (src/font.cpp): circles, rounded boxes, strokes, triangles.
No console maker's logo, artwork, font or exact button outline is used; the PS button is a ring with "PS", the guide
button a ring with a dot, HOME a ring with a plain house. Colors only hint at which button to press. MIT, like the
rest of the project. CoD3's existing pictures (ui/hud_overlay.cpp `prompt_glyph`) were the visual starting point.
USB vendor and product ids are public facts; the table is our own (SDL_GameControllerDB consulted for ideas only).

## Who uses what

| Game | Where the glyph is drawn | Status |
|---|---|---|
| Call of Duty 3 (cod3, cod3mp) | ui/glyph_suite.cpp from hud_overlay.cpp DrawPromptKeyCaps (overlay textures through the SDK's ImmediateDrawer) | proof in a private tree; the CoD3 thread lands it |
| Finest Hour | fh_draw.c, the quad of a button picture placed by 0x0012A2C0 (see INTEGRATION.md) | FH thread |
| Big Red One | ngl_font.c add_text, the icon font's glyph quad (see INTEGRATION.md) | BRO thread |
| World at War, CoD2, BO1 | their prompt draw points, where they have them (see INTEGRATION.md) | their threads |
