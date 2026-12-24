#include "game/camo/camo_system.h"

#include <algorithm>
#include <utility>

namespace cod3::camo {

CamoSystem::CamoSystem(TextureMaker* maker, std::filesystem::path folder, CamoStore::Log log)
    : folder_(std::move(folder)), log_(log), wear_log_(log), store_(maker, folder_, std::move(log)) {}

void CamoSystem::BeginFrame(const CamoSettings& settings, double seconds_since_last_frame) {
  on_ = settings.on;
  strength_ = std::clamp(settings.strength, 0.0f, 1.0f);
  if (settings.choices_text != choices_text_) {
    choices_text_ = settings.choices_text;
    choices_ = CamoChoices(choices_text_);
  }
  store_.BeginFrame(settings.store, seconds_since_last_frame);
}

bool CamoSystem::LayerFor(int player, std::string_view weapon, GunLayer* layer) {
  if (!layer || !IsPlayer(player) || weapon.empty() || weapon.size() > kLongestWeaponName) return false;
  guns_in_hand_[size_t(player - 1)] = weapon;
  // (a name the menu couldn't offer is not noted, but still wears the every-gun choice)
  if (seen_guns_.Note(weapon))
    log_("first-person gun seen: " + std::string(weapon) + " (the name its camo choice uses)");
  if (!on_ || strength_ <= 0.0f) return false;
  const std::string id = choices_.IdFor(player, weapon);
  if (id.empty()) return false;
  const LiveCamo* camo = store_.Wear(id);
  if (!camo) return false;
  layer->colour_texture = camo->ColourNow();
  layer->mean = camo->mean;
  layer->scale = camo->scale;
  layer->offset_u = camo->motion.offset_u();
  layer->offset_v = camo->motion.offset_v();
  layer->strength = strength_;
  if (!layer->colour_texture) return false;
  wear_log_.Note(player, weapon, id);
  return true;
}

// The list is read again, and files refused before get another try: the player may just have imported again.
void CamoSystem::Rescan() {
  index_.Reread(folder_);
  store_.RetryRefused();
}

}  // namespace cod3::camo
