// cod3 - the game's Use check, answered with the time a player's finger was really on the button (use_hold_clock.h).
// Both programs.
#pragma once

#include <array>
#include <cstdint>

#include "game/use_hold.h"
#include "game/use_hold_clock.h"

namespace cod3::use_hold {

// Answers the game's question "was Use held long enough?" for each player, in real time.
class UseHoldCheck {
 public:
  HoldClock& clock() { return clock_; }

  // The game compares the level time since the press with its hold time: what to give it for that hold time, so that the
  // hold ends `needed_ms` real milliseconds after the press. `entity` is local player `player`'s (0 to 3), `now` the
  // clock's time. With cod3_debug_use_hold, one line for each press that was held long enough.
  uint32_t HoldTimeForGame(uint8_t* base, uint32_t entity, int player, int needed_ms, const char* device, int32_t now);

 private:
  HoldClock clock_;
  std::array<int32_t, kPlayers> logged_press_{};  // the level time of the press logged last, for each player
};

}  // namespace cod3::use_hold
