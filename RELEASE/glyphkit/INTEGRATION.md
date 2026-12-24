# glyphkit: wiring notes for each game thread [glyph-suite] 2026-12-01

The shared suite (glyphkit/, README.md) gives the picture; each game thread owns where it is drawn. The rules are the
same everywhere:

1. **Size from the live output.** Hand `gk_cache_get` the text height in output pixels as the game's own mapping puts
   the line on screen now (window size, split-screen quarter, ultrawide squeeze). Never a fixed number.
2. **One texel per pixel.** Draw the picture at a whole-pixel position, `im->width x im->height` pixels, nearest
   filtering. Re-upload only when `im->key` changes (keep a small map key -> texture; let go of keys unused for a
   few seconds). glyphkit's pixels are premultiplied: if the renderer blends straight alpha, divide by alpha first.
3. **Any frame rate.** Pass a real-time clock in ms (`now_ms`); nothing may count frames. Fades come from the game's
   own text alpha as a vertex color.
4. **Per player.** One `gk_style` per local player (`<game>_glyphs`, `<game>_glyphs_p2` .. `_p4`, empty = player 1's)
   and that player's own device: `gk_resolve_family(&style, gk_family_from_device(vid, pid, name),
   keyboard_in_use_for_that_player, <console family>)`. Only the keyboard's player gets keys.
5. **F2 rows.** Family, Color, Shape, Size, Shadow, and the colors for theme/custom/mono: the choice words come from
   `gk_family_key/label`, `gk_color_key/label`, `gk_shape_key/label`; store `gk_style_format`'s text. A preview strip
   (`gk_cache_get` for SOUTH, EAST, WEST, NORTH, LT, DPAD_UP, START, a key) under the rows shows the choice live.
6. **Proof pictures:** `gk_write_png(path, rgba, stride, w, h)` writes any glyph to a PNG (the game's own
   screenshots usually leave the overlay out; dump what you drew, plus a whole-screen capture).
7. **Proof** in real gameplay: a level loaded, the scripted path, a prompt on screen, screenshots at 5, 20, 30, 60,
   144 fps and uncapped, Linux and Windows, plus a look and a size change mid-run.

**F2 settings for BRO and FH (2026-12-01, menus thread draft in W/results/menus-native/f2glyph/):** both games keep
dotted keys in bro.toml / fh.toml: `interface.glyph_suite` (bool), `interface.glyph_family` (a `gk_family_key` word,
default `auto`), `interface.glyph_shape` (`filled` / `outline`). The hook reads them: when glyph_suite is off, draw the
game's own icons; otherwise `gk_family_from_key(family)` and the shape go into the player's gk_style. CoD3 keeps
`cod3_glyph_suite` / `cod3_glyph_family` / `cod3_glyph_shape`.

## Call of Duty 3 (thread "CoD3")

- Draft adapter: `glyphkit/cod3/glyph_suite.{h,cpp}` -> `recomp/src/ui/`. cvars: `cod3_glyph_suite` (off until
  landed and proven); F2 rows (cod3/Interface) `cod3_glyph_family` (auto or one family for everyone) and
  `cod3_glyph_shape` (filled / outline); the colors are CoD3's existing rows (`cod3_glyph_color_mode`,
  `cod3_glyph_color`, `cod3_glyph_fill`, the PS colors) and the size is `cod3_key_cap_scale`, so there is one set of
  rows; `cod3_glyphs` adds glyphkit style words (advanced). `cod3_debug_glyph_suite` logs each new picture and a
  5 s count, and writes the pictures as PNGs to logs/screenshots/glyph-suite (proof runs).
- The hooks are applied by `run/gkpatch.py` to P's current files (anchored edits), so a rebase is just a rerun.
- Hooks (3 lines): `ui/hud_overlay.cpp` DrawPromptKeyCaps: before `if (cap.picture)`,
  `if (cod3::ui::glyph_suite::DrawCap(dl, cap, q0.x, q0.y, q1.x, q1.y, a)) continue;` and after the loop
  `cod3::ui::glyph_suite::EndFrame();`. `cod3_app.cpp` and `cod3mp_app.cpp` OnCreateDialogs:
  `cod3::ui::glyph_suite::SetDrawer(immediate_drawer());` (the SDK's ImGuiDrawer already reads an ImTextureID as an
  ImmediateTexture*, so no SDK patch). CMake: `ui/glyph_suite.cpp` in both programs, `glyphkit::glyphkit` linked.
- Later, in button_prompts.cpp (CoD3 thread): the Xbox style drawn as our pictures too (PadPictures for kXbox when
  the suite is on, so Xbox One / Series / original glyphs replace the game's font buttons), `cod3_glyphs_p2..p4`
  beside `cod3_glyph_style_p2..p4`, and `auto` from glyphkit's device ids for families the SDK's PadFamily doesn't
  tell apart (360 vs One vs Series, PS3 vs PS4 vs PS5, Joy-Con, Steam Deck).

## Finest Hour (thread "FH")

- Draw point (FH-HINTS-CATALOG notes, 08:03Z): 0x000A6700 (token -> action -> button, then the texture by name
  "%.4d" from the dictionary) and the 0x0012A5D2 path. Remember {RwTexture* -> action, button} there; in fh_draw.c,
  when a quad samples one of those textures, draw our glyph in the quad's screen rectangle instead.
- Button ids -> glyphkit: the shell's token characters 0x16 A = SOUTH, 0x14 B = EAST, 0x15 X = WEST, 0x17 Y = NORTH,
  0x19 D-pad left/right = DPAD_LEFTRIGHT, 0x1a up/down = DPAD_UPDOWN, 0x1b D-pad = DPAD, 0x1c / 0x1d = LT / RT (to be
  confirmed in the drawer, as the notes say), 0x18 unknown. Hints' Xbox_*_but pictures by name the same way.
  The original pad's BLACK / WHITE exist in glyphkit (GK_BTN_BLACK / WHITE; on any other family they draw as
  LB / RB). Console family: GK_FAMILY_XBOX.
- Keyboard: the bound key's name from inputkit (`ik_*` key names) as GK_BTN_KEY's label.
- C game: `glyphkit_link_c(fh)`; the C header is all it needs.

## Big Red One (thread "BRO")

- Draw point (HINT-INVENTORY.md section 1): `bro/src/ngl/ngl_font.c` add_text :638 -> lay_out :310, the glyph quad
  :363-385. Each button glyph is its own nglListAddText with the icon font `i_button_icons_xb_<lang>`: when that font
  is used, draw our picture in the quad's rectangle (its height = the line's height in output pixels) instead of the
  atlas cell.
- Tokens -> glyphkit: ~cross SOUTH, ~circle EAST, ~square WEST, ~triangle NORTH, the shoulder/trigger tokens LB RB LT
  RT, ~start START, ~select BACK, ~up/~down/~left/~right DPAD_*, ~l3 / ~r3 L3 / R3 (now words; a glyph is possible),
  the sticks LSTICK / RSTICK. Console family: GK_FAMILY_XBOX (the disc's icons are the original pad's).
- KBM: section 5's table (bro_binds action -> key) as GK_BTN_KEY labels; the caps can be wider than the icon's
  advance (gap G5): lay the line out with the glyph's real width (`gk_measure`).

- Menu footer buttons (BRO proof G6): `Xbox_AButton.dds`, `_B`, `_X`, `_Y` are their own textures, not the icon font.
  No glyphkit change is needed: where BRO's menu draws a quad with one of those textures, draw
  `gk_cache_get(cache, &style, family, SOUTH|EAST|WEST|NORTH, NULL, quad_height_in_output_px, now_ms)` at the quad's
  whole-pixel top-left instead (A SOUTH, B EAST, X WEST, Y NORTH). Do it per draw, not by overwriting the texture at
  load, so the size follows the window and a style or device change shows at once. Width comes from the image; center
  it on the old quad if the widths differ.
- Trigger letters: the disc's R/L, D/I, D/S per language belong to its own atlas. glyphkit draws each family's own
  names (LT/RT on Xbox, L2/R2 on PlayStation, ZL/ZR on Nintendo), the same in every language.

## World at War, CoD2, BO1 (their threads)

Checked 2026-12-01 (05:00 PT): the hand-written sources of acct2-waw/waw/src, acct2-cod2/cod2/src and bo1/src have
no prompt or glyph code yet, so every button prompt there is still drawn by the recompiled game code itself. Nothing
was decompiled for this note.

- **Where the hook goes (engine knowledge, not yet checked in these trees):** these IW-engine games put a button in
  text either as a key-binding token (`[{+usereload}]`, `[{+attack}]`, ...) that the localize pass swaps for the bound
  key's name, or as an inline material escape (`^B` / `^H` + material) that the text drawer turns into an icon quad.
  Both end in the engine's text draw (R_AddCmdDrawText and its font glyph loop). The hook belongs where that loop
  meets the icon escape: draw our picture in the icon's rectangle, height = the line's height in output pixels.
- **Token map:** the gamepad material names (`xenonbutton_a`, `_b`, `_x`, `_y`, `_lb`, `_rb`, `_lt`, `_rt`, `_back`,
  `_start`, `_ls`, `_rs`, `_dpad_*`) map to SOUTH, EAST, WEST, NORTH, LB, RB, LT, RT, BACK, START, L3, R3 and DPAD_*.
  Console family: GK_FAMILY_XBOX360. For key-binding tokens, use the bound key as a GK_BTN_KEY label when the player
  is on keyboard and mouse, and the bound pad button otherwise.
- **Settings:** the same `<game>_glyphs` / `_p2`..`_p4` text and the same F2 rows as CoD3 (copy CoD3's
  hud_overlay.cpp block; only the setting names change).
- **Build:** link glyphkit the same way inputkit is linked (`GLYPHKIT_DIR`, or copy glyphkit/ next to inputkit/).
- **Each thread checks first:** before hooking, confirm the icon escape and the draw function in that port's own decomp
  notes and existing decomp output (project rule: no new decompiles for things already done). If a port renders its
  prompts some other way, send the glyph-suite thread the file and line and we'll adapt the note.
