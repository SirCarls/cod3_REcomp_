# World at War's moving water

World at War moves its water in ripple steps of 18 ms while it draws a view that fills the screen. In split screen the
game switches the moving water off, as on the console. Four things in the game's code depend on the frame rate; the
hooks here put the time that really went by in their place.

| What the game does | What goes wrong | Fixed by |
| --- | --- | --- |
| It has 96 spare tiles of memory for new water, and a used tile waits for three pictures | Below about 28 pictures a second it runs out and the ripples slow down: 72 % of their speed at 20, 36 % at 10, 18 % at 5 | `tile_store` keeps 2,384 tiles (10.5 MB, outside the game's own memory), enough for pictures of 0.7 seconds |
| It moves the water's height at the viewer, and how far the moving water reaches, a fixed share of the way for each picture | Both lag at a low frame rate, and the moving water shrinks to a small patch when the player runs | `round_viewer` |
| People and vehicles pull the water along by a fixed share for each picture | They stir it harder at a high frame rate and weaker at a low one | `water_hooks`, with the shared `timing/console_frame.h` |
| It draws the water part of the way between two states, in whole steps of 18 ms | The surface stands still for some pictures at a high frame rate | `water_hooks` |

- `water_hooks.cpp` holds the hooks and the settings. `waw_fix_water_pace` (on; off gives the console's behaviour; needs
  a restart), `waw_debug_water_speed` (off; logs every 5 seconds how many steps a second the water takes, 55.6 is right).
- `speed_log` writes the debug lines. The shared `guest_memory/guest_words.h` reads and writes the game's memory.
- Not covered: a picture longer than 0.7 seconds. The water then skips the rest of that time, as the game does.

The addresses are those of the campaign program (default.xex), the one this port plays.
