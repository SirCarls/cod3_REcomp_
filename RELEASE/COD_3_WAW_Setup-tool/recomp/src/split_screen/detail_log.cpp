// Shared by every Xbox 360 game's port - [split-detail] 2026-12-22, debug only: detail_log.h tells what this is.

#include "split_screen/detail_log.h"

#include <algorithm>
#include <format>

#include <rex/logging.h>

namespace split_screen {

void DetailLog::SawView(const guest_memory::GuestWords& words, int players) {
  ++views_;
  SawPools(words);
  if (std::chrono::steady_clock::now() - since_ < kReportEvery) return;
  REXLOG_INFO("{}: split detail: {} players, {} views drawn;{};{}", places_.game, players, views_, Settings(words),
              Pools());
  StartOver();
}

void DetailLog::SawPools(const guest_memory::GuestWords& words) {
  const uint32_t view = words.Word(places_.view_data);
  if (!view) return;   // before the first one
  for (size_t i = 0; i < places_.pools.size(); ++i) {
    const ViewPool& pool = places_.pools[i];
    const uint32_t place = pool.count_elsewhere ? words.Word(view + pool.used) : view + pool.used;
    if (!place) continue;
    const uint32_t used = words.Word(place);
    fullest_[i].used = std::max(fullest_[i].used, used);
    if (used >= pool.size) ++fullest_[i].times_full;
  }
}

std::string DetailLog::Settings(const guest_memory::GuestWords& words) const {
  // The value of the setting whose record is found through `address`, if the game has it and has made it already.
  const auto value_at = [&](uint32_t address) {
    return address ? words.AddressOf({address, places_.setting_value}) : 0;
  };
  std::string text;
  if (const uint32_t at = value_at(places_.lod_scale_rigid)) {
    text += std::format(" lodScaleRigid {:.2f}", words.Float(at));
  }
  if (const uint32_t at = value_at(places_.lod_scale_skinned)) {
    text += std::format(" lodScaleSkinned {:.2f}", words.Float(at));
  }
  if (const uint32_t at = value_at(places_.model_limit)) text += std::format(" modelLimit {}", words.Int(at));
  if (const uint32_t at = value_at(places_.brush_limit)) text += std::format(" brushLimit {}", words.Int(at));
  if (places_.bodies_allowed) text += std::format(" bodies {}", words.Int(places_.bodies_allowed));
  return text;
}

std::string DetailLog::Pools() const {
  std::string text = " fullest view:";
  for (size_t i = 0; i < places_.pools.size(); ++i) {
    text += std::format(" {} {}/{} (full {} times)", places_.pools[i].name, fullest_[i].used, places_.pools[i].size,
                        fullest_[i].times_full);
  }
  return text;
}

void DetailLog::StartOver() {
  std::fill(fullest_.begin(), fullest_.end(), Fullest{});
  views_ = 0;
  since_ = std::chrono::steady_clock::now();
}

void DetailLog::SawObjects(const guest_memory::GuestWords& words, std::string_view whose,
                           const ObjectList& objects) const {
  // Counts and marks are two bytes: the upper half of the big-endian word that starts there.
  const auto half = [&](uint32_t address) { return words.Word(address) >> 16; };
  const uint32_t count = half(objects.count), first = words.Word(objects.first);
  uint32_t kept = 0;
  for (uint32_t i = 0; i < count; ++i) kept += half(first + i * objects.place_bytes + objects.mark) != 0;
  REXLOG_INFO("{}: split detail: {}: {} small objects kept, {} left out", places_.game, whose, kept, count - kept);
}

}  // namespace split_screen
