# Full detail for every player of a split screen

The consoles had to draw a level two to four times a frame in split screen, so the games draw less of it there. A PC has
the speed, so here every player's view shows what a single player's view shows. So far this page covers Call of Duty 4's
multiplayer (its campaign has no split screen) and World at War's campaign and zombies.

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

## World at War: campaign and zombies

Two players share the screen here. Each sees what one player alone sees. World at War places the two views in its own
way, apart from its multiplayer's, and moves them together and apart when a player goes down (zombies, campaign). The
renderer takes the places from the game in every frame, so it follows.

### Settings

- `waw_split_screen_full_detail` (on): one setting for the whole screen, not one for each player, because the game
  decides these things for all views at once. It needs a restart. Off, the game leaves out what it left out on the
  console.
- `waw_debug_split_detail` (off): writes to the log every 5 seconds what detail is in use, how full the game's lists
  behind it get, and at a level's start how many small objects it has.

### What is restored

| | On the console, in split screen | Now |
|---|---|---|
| Simpler models | twice as near | as with one player |
| Models and brushes a view may have | 65 % | all |
| Glow, blur, water on the lens, streamed textures | off | on |
| Particles | half size | full size |
| Small objects of the level | every second one left out | all |
| Bodies that stay on the ground | half | all |
| Heat haze | none | as with one player |
| Bullet and blast marks | half for each player | all for each player |
| Model shadows | 24, shared out among the players | 24 for each player |
| Fog of the area a player is in | left out by the level scripts | each player has their own |
| Background soldiers | a quarter | all |
| Level fog and view distance | thicker and shorter | as with one player |
| Mortar blasts, anti-aircraft fire, far muzzle flashes, burning trees | drawn for player 1 alone | for every player |

What the console draws but our renderer doesn't draw yet, even for one player, doesn't show here either.

Each view also has its own color grading (the game's "film": the red when hurt, the look of a downed player). The
console applies a view's film inside that view. Before, our renderer took one view's film for the whole picture, so one
player's red covered both.

Each view's HUD and fades are drawn inside that view. The game draws them in the view's own pixels, with the graphics
card's viewport set to the view. Before, our renderer left the viewport out, so both players' HUD and fades landed in
the top left corner of the picture.

The bars above and below the two views are black, as on the console. Our renderer starts the picture in the level's fog
color, which showed there until the bars were painted over.

Not restored: after a teleport in `nazi_zombie_factory` the console leaves out the view that opens from 30 to 65 degrees
in split screen. It sets one field of view for the whole screen; it needs one for each player first. The moving water
for each view is separate work.

### Where the code is

| File | What it does |
|---|---|
| `recomp_waw/src/waw_split_screen_detail.cpp`, the last seven hooks in `recomp_waw/config/default.toml` | the console's cuts |
| `recomp_waw/src/waw_split_screen_scripts.cpp`, `waw_level_scripts.h/.cpp` | the level-script functions that are told the screen isn't split, or that show to player 1 alone |
| `recomp_waw/src/waw_split_screen_effects.cpp` | effects, tracers and moving things for every player |
| `recomp_waw/src/waw_split_screen_fog.cpp` | each player's own fog |
| `recomp_waw/src/waw_view_films.h/.cpp` | each view's own film |
| `recomp/src/split_screen/view_clip.h`, `ViewOf2D` in `recomp_waw/src/waw_native_side.cpp` | each view's HUD and fades; test: `tests/test_view_places.py` |
| `recomp/src/split_screen/` | what the games share: views' places, script functions, records for each player, logs |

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
