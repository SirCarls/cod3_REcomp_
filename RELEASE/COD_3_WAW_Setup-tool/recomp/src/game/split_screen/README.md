# Split screen: what belongs to one player stays with that player

Up to four people play on one screen in multiplayer. The game works for one of them at a time and draws one view after
another. These files keep apart what the game itself mixes up between the views.

| File | What it does |
|---|---|
| `local_players.h/.cpp` | `LocalPlayers`: which player the game works for now, and which player a soldier in the world is |
| `own_value.h/.cpp` | `OwnValue`: something the game remembers from picture to picture, kept once per player. The settings are here |
| `view_values.cpp` | The sprinting gun, the concussion fade and the mounted gun's tint, each an `OwnValue` (multiplayer) |
| `view_clock_watch.h/.cpp` | `ViewClockWatch`: checks that all views of a picture show the same moment (debug) |
| `tracer_count.h/.cpp` | `TracerCount`: counts the bullet tracers the game makes and draws in each view (debug, multiplayer) |

The vehicle camera (`game/vehicle_camera.cpp`) is an `OwnValue` too; it is outside this folder because the campaign
uses it for its speed.

To give another value to each player: find the word of memory the game keeps it in, make sure nothing else uses that
word, make an `OwnValue` for it, and run the game's function through `RunFor()`.

Settings: `cod3_split_screen_own_values` (on; off gives the console's picture) and `cod3_debug_split_screen_values`
(the log shows each player's values, the views' moments and the tracers).
