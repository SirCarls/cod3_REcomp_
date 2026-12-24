// cod3 - the game's one clock (timing/game_clock.h) and its Sys_Milliseconds. Both programs (campaign, cod3mp).
//
// The console's Sys_Milliseconds turns 50 MHz ticks into milliseconds through a 32-bit float. A float keeps 24 bits, so
// the clock's steps grow with uptime: 1.3 ms at 6 hours, 2.6 ms at 12. The SDK's console tick count under it loses a
// part of a tick on every read, so it also runs slow. Here the milliseconds come straight from the game's clock.
#pragma once

#include <cstdint>

#include "timing/game_clock.h"

namespace cod3 {

timing::GameClock& GameTime();

// The console's own rule for Sys_Milliseconds, kept to compare with: fcfid, frsp, fmuls by 2e-5, fctiwz.
inline int32_t ConsoleMilliseconds(uint64_t ticks) {
  const float rounded_ticks = static_cast<float>(static_cast<double>(static_cast<int64_t>(ticks)));
  const float milliseconds = rounded_ticks * 2e-5f;
  return static_cast<int32_t>(milliseconds);
}

}  // namespace cod3
