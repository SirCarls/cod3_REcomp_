// Shared by every Xbox 360 game's port - [split-detail] 2026-12-22: record_per_player.h tells what this is.

#include "split_screen/record_per_player.h"

namespace split_screen {

void RecordPerPlayer::TurnTo(const guest_memory::GuestWords& memory, int player) {
  if (player == player_ || player < 0 || player >= int(copies_.size())) return;
  Keep(memory, copies_[player_]);
  const std::vector<uint32_t>& own = copies_[player];
  for (size_t i = 0; i < own.size(); ++i) memory.SetWord(address_ + uint32_t(i) * 4, own[i]);
  player_ = player;
}

void RecordPerPlayer::GiveToAll(const guest_memory::GuestWords& memory) {
  for (std::vector<uint32_t>& copy : copies_) Keep(memory, copy);
}

void RecordPerPlayer::Keep(const guest_memory::GuestWords& memory, std::vector<uint32_t>& copy) const {
  for (size_t i = 0; i < copy.size(); ++i) copy[i] = memory.Word(address_ + uint32_t(i) * 4);
}

}  // namespace split_screen
