// cod3 - lets the game work for another of the players on this screen for a moment.
#pragma once

#include <cstdint>

#include "game/addresses.h"
#include "game/guest.h"

namespace cod3::split_screen {

// While this lives the game works for `player`; then again for the one it worked for before.
class WorkingFor {
 public:
  WorkingFor(int player, uint8_t* base) : base_(base), before_(guest::ReadU32(base, addr::kActiveLocalClient)) {
    guest::WriteU32(base_, addr::kActiveLocalClient, static_cast<uint32_t>(player));
  }
  ~WorkingFor() { guest::WriteU32(base_, addr::kActiveLocalClient, before_); }
  WorkingFor(const WorkingFor&) = delete;
  WorkingFor& operator=(const WorkingFor&) = delete;

 private:
  uint8_t* base_;
  uint32_t before_;
};

}  // namespace cod3::split_screen
