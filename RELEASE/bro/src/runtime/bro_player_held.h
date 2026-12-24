/* Whether the player is being held in place, measured in time instead of frames (bro_player_held.c). */
#pragma once
#include <stdint.h>

/* ClientThink_real 0x00271C30 found a moving player's origin unchanged by this frame's Pmove. Returns 1 once that has
 * gone on for an Xbox frame: only then does the game push him out of what holds him. */
int bro_player_held_unstick_due(uint32_t ps);

/* How far that push moved him, so that Player_Touch doesn't take it for his own walking. */
void bro_player_held_note_push(uint32_t ps, const float before[2]);
