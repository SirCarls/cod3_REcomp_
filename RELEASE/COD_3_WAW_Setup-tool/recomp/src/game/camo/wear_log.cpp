#include "game/camo/wear_log.h"

namespace cod3::camo {

void WearLog::Note(int player, std::string_view weapon, std::string_view camo_id) {
  key_.assign(std::to_string(player)).append(" ").append(weapon).append(" ").append(camo_id);
  if (said_.count(key_) || said_.size() >= kMostLines) return;
  said_.insert(key_);
  log_("player " + std::to_string(player) + ": " + std::string(weapon) + " wears " + std::string(camo_id));
}

}  // namespace cod3::camo
