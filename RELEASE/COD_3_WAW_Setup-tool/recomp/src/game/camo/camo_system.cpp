#include "game/camo/camo_system.h"

#include <algorithm>
#include <utility>

namespace cod3::camo {

CamoSystem::CamoSystem(TextureMaker* maker, std::filesystem::path folder, CamoStore::Log log)
    : folder_(std::move(folder)), log_(log), wear_log_(log), store_(maker, folder_, std::move(log)) {}

void CamoSystem::BeginFrame(const CamoSettings& settings, double seconds_since_last_frame) {
  SettleGunsInHand();
  on_ = settings.on;
  strength_ = std::clamp(settings.strength, 0.0f, 1.0f);
  if (settings.choices_text != choices_text_) {
    choices_text_ = settings.choices_text;
    choices_ = CamoChoices(choices_text_);
  }
  store_.BeginFrame(settings.store, seconds_since_last_frame);
}

// A player who shows no gun for a while (a film, a ladder) keeps the last one.
void CamoSystem::SettleGunsInHand() {
  for (size_t player = 0; player < guns_in_hand_.size(); ++player) {
    std::string& drawn = guns_of_this_picture_[player];
    if (!drawn.empty()) guns_in_hand_[player] = drawn;
    drawn.clear();
  }
}

bool CamoSystem::LayerFor(int player, std::string_view weapon, CamoLayer* layer) {
  if (!layer || !IsPlayer(player) || weapon.empty() || weapon.size() > kLongestWeaponName) return false;
  std::string& in_hand = guns_of_this_picture_[size_t(player - 1)];
  if (in_hand.empty() || weapon < in_hand) in_hand = weapon;
  // (a name the menu couldn't offer is not noted, but still wears the every-gun choice)
  if (seen_guns_.Note(weapon))
    log_("first-person gun seen: " + std::string(weapon) + " (the name its camo choice uses)");
  if (!on_ || strength_ <= 0.0f) return false;
  const std::string id = choices_.IdFor(player, weapon);
  if (id.empty()) return false;
  const LiveCamo* camo = store_.Wear(id);
  if (!camo) return false;
  *layer = camo->LayerNow();
  layer->strength = strength_;
  wear_log_.Note(player, weapon, id);
  return true;
}

// The list is read again, and files refused before get another try: the player may just have imported again.
void CamoSystem::Rescan() {
  index_.Reread(folder_);
  store_.RetryRefused();
}

}  // namespace cod3::camo
