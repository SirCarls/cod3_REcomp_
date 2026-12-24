// cod3 - the people who play on this screen.
//
// Up to four people share the screen in multiplayer. The game numbers them from 0 and works for one of them at a time:
// it reads that player's pad, draws that player's view. This class says, from the game's own tables, which of them it
// works for now and which of them a soldier in the world is.
#pragma once

#include <cstdint>

namespace cod3::split_screen {

inline constexpr int kMostPlayers = 4;
inline constexpr int kNotLocal = -1;  // nobody on this screen: a soldier from another machine, or no one at all

// Which of the players on this screen the game works for now, and which of them a soldier in the world is.
class LocalPlayers {
 public:
  explicit LocalPlayers(uint8_t* base) : base_(base) {}

  // The player the game works for now.
  int Current() const;

  // The player who is the soldier `entity` (its place in the game's memory).
  int WhoIs(uint32_t entity) const;

  // The same for a soldier named by a handle, the way things in the world name each other.
  int WhoHas(uint32_t handle) const;

  // The thing in the world a handle names (its place in the game's memory); 0 when it is gone.
  uint32_t EntityOf(uint32_t handle) const;

  // How many people share the screen.
  int Count() const;

  // Whether this player is in the match, and the soldier they are (0: none).
  bool Plays(int player) const;
  uint32_t SoldierOf(int player) const;

 private:

  uint8_t* base_;  // the game's memory
};

}  // namespace cod3::split_screen
