/* bro_script_globals.h: the level scripts' most used globals, kept outside the game's 32-bit memory
 * (tools/bro_decomp/script_globals.py rewrites the recompiled C to use them). [bro1-native1] 2026-12-15 */
#ifndef BRO_SCRIPT_GLOBALS_H
#define BRO_SCRIPT_GLOBALS_H
#include <math.h>
#include <stdint.h>

/* One state object a level (still an address in the game's memory): set by the level's main, 0 after its shutdown. */
extern uint32_t bro_level_state[14];

/* What the scripts compare an unset float with: the game computes 1.0f / 0.0f at start-up. */
#define BRO_SCRIPT_UNDEFINED_FLOAT ((float)INFINITY)
#endif
