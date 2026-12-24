// cod3 - the test log of the sprint button (cod3_debug_sprint, off): one line whenever something changes for a player,
// so a run shows for each split-screen player what their button did and whether the game sprinted. Both programs.
#pragma once

#include <array>

#include "game/movement/sprint_choice.h"
#include "game/movement/sprint_latch.h"

namespace cod3::movement {

// Writes each change of a player's sprint to the log, for tests (cod3_debug_sprint).
class SprintLog {
 public:
  // Once per finished usercmd of `player` (0 to 3).
  void Note(int player, const CommandView& command, const PlayerView& view, const SprintLatch& latch);

 private:
  struct Shown {
    int button = -1, tap = -1, sprinting = -1, moving = -1, mode = -1;
    bool operator==(const Shown&) const = default;
  };
  std::array<Shown, SprintChoice::kPlayers> last_{};
};

}  // namespace cod3::movement
