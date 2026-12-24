#include "game/camo/gun_choices.h"

#include <algorithm>
#include <cctype>

namespace cod3::camo {

bool GunChoices::IsWeaponName(std::string_view weapon) {
  return !weapon.empty() && weapon.size() <= 64 &&
         std::all_of(weapon.begin(), weapon.end(),
                     [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '*'; });
}

GunChoices::GunChoices(std::string_view text, IdRule is_id) : is_id_(is_id) {
  size_t at = 0;
  while (at < text.size() && choices_.size() < kMostChoices) {
    const size_t end = std::min(text.find(';', at), text.size());
    ReadOne(WithoutSpaces(text.substr(at, end - at)));
    at = end + 1;
  }
}

std::string_view GunChoices::WithoutSpaces(std::string_view text) {
  while (!text.empty() && text.front() == ' ') text.remove_prefix(1);
  while (!text.empty() && text.back() == ' ') text.remove_suffix(1);
  return text;
}

// One choice: "p1 springfield=camo_0123456789ab", or with ":" behind the player.
void GunChoices::ReadOne(std::string_view choice) {
  const bool names_a_player = choice.size() >= 4 && choice[0] == 'p' && choice[1] >= '1' &&
                              choice[1] < '1' + kMostPlayers && (choice[2] == ' ' || choice[2] == ':');
  const size_t equals = choice.find('=');
  if (!names_a_player || equals == std::string_view::npos || equals < 4) return;
  std::string_view weapon = WithoutSpaces(choice.substr(3, equals - 3));
  if (weapon == "all") weapon = "*";
  const std::string_view id = WithoutSpaces(choice.substr(equals + 1));
  if (!id.empty()) Set(choice[1] - '0', weapon, id);
}

std::string GunChoices::Exact(int player, std::string_view weapon) const {
  const auto found = choices_.find({player, std::string(weapon)});
  return found == choices_.end() ? std::string() : found->second;
}

std::string GunChoices::IdFor(int player, std::string_view weapon) const {
  const std::string own = Exact(player, weapon);
  const std::string id = own.empty() ? Exact(player, "*") : own;
  return id == kNothing ? std::string() : id;
}

bool GunChoices::Set(int player, std::string_view weapon, std::string_view id) {
  if (player < 1 || player > kMostPlayers || !IsWeaponName(weapon)) return false;
  if (!id.empty() && id != kNothing && !is_id_(id)) return false;
  if (id.empty()) choices_.erase({player, std::string(weapon)});
  else choices_[{player, std::string(weapon)}] = std::string(id);
  return true;
}

std::string GunChoices::Text() const {
  std::string text;
  for (const auto& [key, id] : choices_) {
    if (!text.empty()) text += "; ";
    text += "p" + std::to_string(key.first) + " " + key.second + "=" + id;
  }
  return text;
}

}  // namespace cod3::camo
