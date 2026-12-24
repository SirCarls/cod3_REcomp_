# Full detail for every player of a split screen

The consoles had to draw a level two to four times a frame in split screen, so the games draw less of it there. A PC has
the speed, so here every player's view shows what a single player's view shows. So far this page covers Call of Duty 4's
multiplayer (its campaign has no split screen).

**Not drawn yet:** Call of Duty 4's native renderer draws neither soldiers' shadows nor heat haze, with one player or
with more. Every player does see what a single player sees, but the two cuts restored below don't show yet. The shadows
also need the game's own switch: `sc_enable` starts at 0 in multiplayer (so does `sm_enable`, the other kind), and no
code turns it on. In our test runs, with soldiers in view, the game never asked for one.

## Settings

- `cod4_split_screen_full_detail` (on): one setting for the whole screen, not one for each player, because the game
  decides these things for all views at once. It needs a restart. Off, the game leaves out what it left out on the
  console.
- `cod4_debug_split_detail` (off): writes to the log every 5 seconds what detail is in use and how full the game's
  lists behind it get.
- `debug_split_views` (off): writes to the log where the renderer puts each view, and names every 2D draw that covers
  much of one.

## What is restored in Call of Duty 4

| | On the console, in split screen | Now |
|---|---|---|
| Heat haze | none | as with one player |
| Model shadows, with `sc_enable` on | 24, shared out among the players | 24 for each player |

Both are what the game may ask for; see "Not drawn yet" above. Models, draw distance, small objects, glow, blur, textures,
bodies and marks are not cut in this game's split screen.

## For the renderer: what the game hands over

Addresses are cod4mp's.

- **Shadows:** 82166380 says which kind is in use: 2 for `sm_enable`, 1 for `sc_enable`, 0 for none, which is what
  multiplayer starts with. With 1, 82139A88 makes one list for each view: at most 24 records of 0xC0 bytes, their number
  at +0x1200 (it starts at 0 for each view). A record (82139780) has at +0x00 the matrix that finds a place in the
  shadow's picture, at +0x40 two corners (three floats each), at +0x58 the address of the matrices it is drawn with
  (0x140 bytes; 28 places for views and shadows together, their number at +0xB6008 of the frame's data), at +0x5C how
  strong it is, and at +0x60 the number of the object. Which of a view's bytes hold the list wasn't looked up.
- **Heat haze:** the byte 84CD38A8 says whether it is on (8216BC48 sets it from `r_distortion` and the number of
  players). 82361AB0, which draws a view, reads it and gives the picture at 8501AF14 to 82154AC0: by its place, the copy
  of the scene. The shaders get that picture through 8501CD18 (0 with haze off).

## Where each view is drawn

The game gives each view as a rectangle of the scene that it draws. `split_screen/view_places.h` turns it into the
view's place in the picture. It asks for the size of the scene that the game really picked (`f2::DrawSizesNow`):
1280 x 720, or the console's 1024 x 600 with `game_draw_size = "console"`. Before, the native renderer counted on
1024 x 600 always. At 1280 x 720 it then knew only the top left one of four views as a player's, and drew that one too
large and the others one at a time.

A view's matrix reaches the shaders as four registers, which are either its rows or its columns. The number of the
constant says which (`cod4_code_matrix.h`). Before, the renderer took the way that put more corners on the screen, and
with four players it sometimes guessed wrong: that player's world came out stretched or black.

## Where the code is

| File | What it does |
|---|---|
| `recomp_cod4/src/cod4_split_screen_detail.cpp`, the last two hooks in `recomp_cod4/mp/config/default.toml` | the console's two cuts |
| `recomp_cod4/src/cod4_code_matrix.h` | which way a matrix's registers go |
| `recomp/src/split_screen/view_places.h/.cpp` | the views' places; test: `tests/test_view_places.py` |
| `recomp/src/split_screen/detail_log.h/.cpp`, `view_log.h/.cpp` | the two logs |
