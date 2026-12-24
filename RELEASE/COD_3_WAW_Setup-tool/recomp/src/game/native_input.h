// cod3 - [native1201] 2026-12-01 UNTESTED (E-input, a patch for thread2, who owns input): the game's three XInput
// wrappers answered by the port's own code, without the SDK's XAM layer.
//
// The game reads and drives its controllers through three small XDK wrappers (campaign / cod3mp, the same
// instructions in both; dev: native1201 E PLAN 2.1):
//   0x82344F90 / 0x82314358  XInputGetCapabilities(user r3, flags r4, caps r5)  = b XamInputGetCapabilities
//   0x82344F98 / 0x82314360  XInputGetState(user r3, state r4)                  = XamInputGetState(user, 0, state)
//   0x82344FA8 / 0x82314370  XInputSetState(user r3, vibration r4)              = XamInputSetState(user, 0, vib)
// Today each goes through the SDK's XAM entry (kernel/xam/xam_input.cpp) to rex::input::InputSystem. With
// cod3_native_input on, this file calls InputSystem itself, with the same argument rules the XAM entries apply
// (read and re-derived, not copied): a query for a device kind other than a gamepad is "not connected"; user
// 0xFF (any user) and the ANY_USER flag mean user 0; a missing caps or vibration buffer is "bad arguments". So
// everything InputSystem does stays as it is: the SDL and XInput pads and the keyboard-and-mouse pad (SDK patches
// 0007, 0009, 0056), the controller kind (0067), the player order (0071), quick presses and high-rate pads
// (0073), the controller database (0078), the press latch from the first read (0323), the port's slot assignment
// (button_prompts.cpp NamedSlots) and the scripted test pads (test_input.cpp, cod3_test_input). Off: the SDK's XAM
// call, as before. Either way the port's own work after a read (button_prompts AfterPadRead) and before a
// vibration (rumble OnSetState) runs the same.
//
// Nothing here counts frames or keeps time: one read is one InputSystem call, whatever the frame rate.
// cod3_debug_input_trace logs each user's pad state when it changes (after the port's own changes), so two runs
// (on and off) can be compared button for button (W/native1201/handoff/E-input/PROOF-input.md).
//
// cod3_native_input is a test switch (cod3/Debug) and one for the whole screen: it picks the path for every player's
// pads at once (the project's split-screen rule: a path switch, not a per-player setting).
#pragma once

#include <cstdint>

struct PPCContext;

namespace cod3::native_input {

// cod3_native_input (restart).
bool Enabled();

// [microstutter] 2026-12-21 When the game last read a controller (steady clock, nanoseconds; 0: not yet)
int64_t LastReadNs();

// The game's XInputSetState call in ctx (r3 user, r4 XINPUT_VIBRATION*), sent: natively, or through the wrapper's
// original code (the SDK's XAM call) with the switch off. ctx.r3 gets the result. rumble.cpp's way out.
void SetStateRaw(PPCContext& ctx, uint8_t* base);

}  // namespace cod3::native_input
