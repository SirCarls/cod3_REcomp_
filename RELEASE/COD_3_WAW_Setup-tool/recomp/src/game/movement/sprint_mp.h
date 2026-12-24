// cod3mp - each split-screen player's sprint button (sprint_mp.cpp).
#pragma once

#include <cstdint>

#include <rex/hook.h>

namespace cod3::movement {

// The game finished usercmd `cmd` of the active local client: keeps or ends the sprint a tap started.
void FinishSprint(PPCContext& ctx, uint8_t* base, uint32_t cmd);

}  // namespace cod3::movement
