# Split screen: what belongs to one player stays with that player

Up to four people play on one screen in multiplayer. The game works for one of them at a time and draws one view after
another. These files keep apart what the game itself mixes up between the views.

| File | What it does |
|---|---|
| `local_players.h/.cpp` | `LocalPlayers`: which player the game works for now, and which player a soldier in the world is |
| `view_owners.h` | `ViewOwners`: which player each quarter of the shared picture belongs to, from the game's layouts (multiplayer) |
| `own_value.h/.cpp` | `OwnValue`: something the game remembers from picture to picture, kept once per player. The settings are here |
| `view_values.cpp` | The sprinting gun, the concussion fade and the mounted gun's tint, each an `OwnValue` (multiplayer) |
| `upright_picture.h` | `UprightPicture`: a flat picture's corners in either of the game's two orders, for cutting it to a view |
| `view_clock_watch.h/.cpp` | `ViewClockWatch`: checks that all views of a picture show the same moment (debug) |
| `tracer_count.h/.cpp` | `TracerCount`: counts the bullet tracers the game makes and draws in each view (debug, multiplayer) |
| `full_detail.h/.cpp` | `FullDetail`: whether what the console left out for two or more players is shown again. The setting is here |
| `gun_effect_views.h/.cpp` | `GunEffectViews`: a shot's flash and smoke, on the shooter's own gun in their view and on the soldier's gun in the others' (multiplayer) |
| `tracer_views.h/.cpp` | `TracerViews`: the tracers of the players' bullets, in the others' views (multiplayer) |
| `working_for.h` | `WorkingFor`: lets the game work for another player for a moment |

The vehicle camera (`game/vehicle_camera.cpp`) is an `OwnValue` too; it is outside this folder because the campaign
uses it for its speed.

To give another value to each player: find the word of memory the game keeps it in, make sure nothing else uses that
word, make an `OwnValue` for it, and run the game's function through `RunFor()`.

`cod3_split_screen_full_detail` (on; off gives the console's picture) shows the players' muzzle flash, smoke and tracers;
`cod3_debug_split_screen_guns` writes to the log whose view leaves out which shot's flash.

Settings: `cod3_split_screen_own_values` (on; off gives the console's picture) and `cod3_debug_split_screen_values`
(the log shows each player's values, the views' moments and the tracers).
