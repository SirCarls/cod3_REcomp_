// cod3 - something the game remembers from one picture to the next, kept apart for each player on this screen.
//
// Call of Duty 3's pictures were written for one player. Several of its functions remember a value (how far the gun is
// lowered, how pale the picture is) in one fixed place of the game's memory. With split screen they run once for every
// player's view, so each player gets what the player before them left there, and a value that moves a step per picture
// moves a step per view.
//
// An OwnValue knows those places. RunFor() runs one of the game's functions with a player's own value in them; what
// was there is kept for the player it belongs to. With one player the game finds the same values as before.
#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include <rex/ppc.h>
#include <rex/ppc/func.h>

#include "game/split_screen/local_players.h"

namespace cod3::split_screen {

// One word of the game's memory, and the bits it holds when the program starts.
struct SharedWord {
  uint32_t address;
  uint32_t first_bits;
};

// A value the game remembers from picture to picture, kept apart for each player on this screen.
class OwnValue {
 public:
  // The first word is the value itself, a float; the log shows it under `name`.
  OwnValue(const char* name, std::vector<SharedWord> words);

  // Runs the game's `function` for `player`. kNotLocal has a value of its own that no view shows: what a soldier from
  // another machine does then changes nobody's picture here.
  void RunFor(int player, PPCFunc* function, PPCContext& ctx, uint8_t* base);

 private:
  static constexpr int kKeepers = kMostPlayers + 1;  // the players, and one for everybody else
  static constexpr int kNoKeeper = -1;

  void HandTo(int keeper, uint8_t* base);
  void Log(int keeper, uint8_t* base);

  const char* name_;
  std::vector<SharedWord> words_;
  std::array<std::vector<uint32_t>, kKeepers> kept_;  // each keeper's words while another's are in place
  std::array<uint32_t, kKeepers> logged_ms_{};        // the game's time of each keeper's last line in the log
  int holder_ = kNoKeeper;                            // whose words are in place
};

}  // namespace cod3::split_screen
