#include "game/camo/seen_guns.h"

#include "game/camo/gun_choices.h"

namespace cod3::camo {

bool SeenGuns::Note(std::string_view weapon) {
  if (noted_here_.size() >= kMostGuns || noted_here_.count(weapon)) return false;
  if (!GunChoices::IsWeaponName(weapon) || weapon == "*") return false;
  noted_here_.emplace(weapon);
  std::lock_guard<std::mutex> lock(guard_);
  names_.emplace(weapon);
  return true;
}

std::vector<std::string> SeenGuns::Names() {
  std::lock_guard<std::mutex> lock(guard_);
  return std::vector<std::string>(names_.begin(), names_.end());
}

}  // namespace cod3::camo
