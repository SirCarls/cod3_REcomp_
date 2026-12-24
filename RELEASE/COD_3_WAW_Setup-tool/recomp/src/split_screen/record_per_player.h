// Shared by every Xbox 360 game's port - [split-detail] 2026-12-22: a record that the game keeps once for the whole
// screen, kept once for each player instead.
//
// The game goes on using its one record. TurnTo puts the player's own copy there before the game works for that player.
// Call of Duty 3's players lane has a sibling class, OwnValue (game/split_screen/own_value.h, not landed on
// 2026-12-22): whoever lands second can join the two.
#pragma once

#include <cstdint>
#include <vector>

#include "guest_memory/guest_words.h"

namespace split_screen {

// Keeps a record of the game, which has room for one, once for each player.
class RecordPerPlayer {
 public:
  // The record is `words` words long.
  RecordPerPlayer(uint32_t address, uint32_t words, int most_players)
      : address_(address), copies_(most_players, std::vector<uint32_t>(words)) {}

  // What the game does with its record from now on is for this player.
  void TurnTo(const guest_memory::GuestWords& memory, int player);

  // What the game's record holds now is for every player.
  void GiveToAll(const guest_memory::GuestWords& memory);

 private:
  void Keep(const guest_memory::GuestWords& memory, std::vector<uint32_t>& copy) const;

  const uint32_t address_;
  std::vector<std::vector<uint32_t>> copies_;   // the one whose turn it is has its values in the game's record
  int player_ = 0;
};

}  // namespace split_screen
