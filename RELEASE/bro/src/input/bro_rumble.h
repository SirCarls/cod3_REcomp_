/* Big Red One: the pad's rumble natively (bro_rumble.c). [waw-decomp/bro1-native1] 2026-12-01 */
#ifndef BRO_RUMBLE_H
#define BRO_RUMBLE_H

#include <stdint.h>

typedef struct SDL_Gamepad SDL_Gamepad;

int bro_rumble_enabled(void);                                   /* input.rumble [BRO_RUMBLE], default on */
void bro_rumble_feedback(SDL_Gamepad *pad, uint32_t feedback);  /* XInputSetState's XINPUT_FEEDBACK (guest address) */
void bro_rumble_stop(SDL_Gamepad *pad);                         /* the pad going away, the program ending */

#endif
