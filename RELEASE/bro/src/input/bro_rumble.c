/* Big Red One: the pad's rumble, natively (XInputSetState's motor speeds to SDL3).
 *
 * [waw-decomp/bro1-native1] 2026-12-01 (NOT-NATIVE.md: "XInputSetState only acknowledges: no rumble"). The game sets
 * its two motors through XInputSetState 0x007AC1BA from IN_SetRumbleMotor 0x00056A30 (explosions, hits, the MG),
 * IN_PadStopAllRumble 0x00056AE0 (pause, death, level end) and IN_PadInit 0x00055D10 (zero at start). Its
 * XINPUT_FEEDBACK is the XDK's: a 66-byte header (dwStatus, hEvent, reserved) then XINPUT_RUMBLE, the left (low
 * frequency) motor's speed at +0x42 and the right (high frequency) one's at +0x44, 0..65535: IN_SetRumbleMotor writes
 * them at 0x0090232A / 0x0090232C, 0x42 and 0x44 past the block it hands over (0x009022E8 + pad x 0x48).
 * Here: those two words go to SDL_RumbleGamepad on the pad bro_pad.c opened, the same 0..65535 scale. The console's
 * motors run until the next XInputSetState; SDL's rumble has a duration, so a speed is held for an hour, re-sent
 * only when it changes, and 0/0 stops it at once. Nothing here depends on the frame rate: the game sets speeds on its
 * events, and the motors follow them in real time.
 * input.rumble [BRO_RUMBLE] (default on; "0" off: XInputSetState is then acknowledged only, as before). Split screen:
 * one setting per player (input.rumble_p2..p4) once the multiplayer program is ported; the single-player program has
 * one pad. Called from bro_pad_set_state (bro_pad.c) for a connected pad. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#if defined(BRO_HAVE_SDL3)
#include <SDL3/SDL.h>
#endif

#include "recomp_types.h"
#include "bro_rumble.h"

#define FEEDBACK_LEFT_MOTOR   0x42u     /* XINPUT_FEEDBACK.Rumble.wLeftMotorSpeed */
#define FEEDBACK_RIGHT_MOTOR  0x44u     /* XINPUT_FEEDBACK.Rumble.wRightMotorSpeed */
#define RUMBLE_HOLD_MS        3600000u  /* "until the next call": an hour, re-sent on every change */

#if defined(BRO_HAVE_SDL3)
static int rumble_on = -1;
static uint16_t last_left, last_right;
static int last_valid;

int bro_rumble_enabled(void)
{
    if (rumble_on < 0) {
        const char *setting = getenv("BRO_RUMBLE");

        rumble_on = !(setting && setting[0] == '0');
    }
    return rumble_on;
}

void bro_rumble_feedback(SDL_Gamepad *pad, uint32_t feedback)
{
    uint16_t left, right;

    if (!feedback || !bro_rumble_enabled())
        return;
    left = MEM16(feedback + FEEDBACK_LEFT_MOTOR);
    right = MEM16(feedback + FEEDBACK_RIGHT_MOTOR);
    {   /* [bro1-native1] 2026-12-08 once, so a run shows the game's events reach here (with or without a pad) */
        static int said;

        if (!said && (left || right)) {
            said = 1;
            fprintf(stderr, "[rumble] the game's first motor speeds: left %u, right %u (%s)\n", left, right,
                    pad ? "sent to the controller" : "no controller connected");
        }
    }
    if (!pad)
        return;
    if (last_valid && left == last_left && right == last_right)
        return;
    last_left = left;
    last_right = right;
    last_valid = 1;
    SDL_RumbleGamepad(pad, left, right, (left || right) ? RUMBLE_HOLD_MS : 0u);
}

void bro_rumble_stop(SDL_Gamepad *pad)
{
    if (pad && last_valid && (last_left || last_right))
        SDL_RumbleGamepad(pad, 0, 0, 0);
    last_left = last_right = 0;
    last_valid = 0;
}
#else
int bro_rumble_enabled(void) { return 0; }
void bro_rumble_feedback(SDL_Gamepad *pad, uint32_t feedback) { (void)pad; (void)feedback; }
void bro_rumble_stop(SDL_Gamepad *pad) { (void)pad; }
#endif
