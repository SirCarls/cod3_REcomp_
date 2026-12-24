// cod3 - each player's choice for the sprint button: Hold, or Tap or hold (sprint_latch.h). Both programs.
//
// Player 1's is cod3_sprint_toggle (its name and values are from before: false hold, true tap or hold). Split-screen
// players 2 to 4 have cod3_sprint_toggle_p2 .. _p4: -1 as player 1 (the start), 0 hold, 1 tap or hold. The campaign has
// player 1 only. F2, the game's own Options pages and the setup tool all read and change it here.
#pragma once

#include <string>

#include "game/movement/sprint_latch.h"

namespace cod3::movement {

// What each player picked for the sprint button: hold only, or tap or hold.
class SprintChoice {
 public:
  static constexpr int kPlayers = 4;
  enum Own { kAsPlayer1 = -1, kHold = 0, kTapOrHold = 1 };

  // `player` is the local player, 0 to 3. Any thread.
  static SprintMode For(int player);        // what the button does for them now
  static Own OwnOf(int player);             // what they picked themselves; player 1 always has their own
  static bool Pick(int player, Own own);    // true when it changed
  static bool Step(int player, bool right); // the next or previous choice in the row's order
  static const char* SettingName(int player);  // nullptr past the program's players
};

}  // namespace cod3::movement
