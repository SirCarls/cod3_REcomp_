#include "game/texture_loading/texture_memory.h"

#include <utility>

namespace texture_loading {

HoldId TextureMemory::Hold(std::vector<uint32_t> textures, uint64_t bytes) {
  held_.emplace(++last_id_, Held{std::move(textures), bytes, frame_});
  held_bytes_ += bytes;
  return last_id_;
}

void TextureMemory::Used(HoldId id) {
  if (const auto found = held_.find(id); found != held_.end()) found->second.last_used_frame = frame_;
}

bool TextureMemory::FitsWithoutUnused(uint64_t bytes) const {
  uint64_t in_use = 0;
  for (const auto& [id, held] : held_) {
    if (InUse(held)) in_use += held.bytes;
  }
  return bytes <= limit_ && in_use <= limit_ - bytes;
}

std::optional<HoldId> TextureMemory::LongestUnusedOverLimit() const {
  if (held_bytes_ <= limit_) return std::nullopt;
  std::optional<HoldId> longest;
  uint64_t longest_frame = 0;
  for (const auto& [id, held] : held_) {
    if (InUse(held)) continue;
    // equally long unused: the one held first, so the choice never depends on the table's order
    if (!longest || held.last_used_frame < longest_frame || (held.last_used_frame == longest_frame && id < *longest)) {
      longest = id;
      longest_frame = held.last_used_frame;
    }
  }
  return longest;
}

const std::vector<uint32_t>& TextureMemory::Textures(HoldId id) const {
  static const std::vector<uint32_t> kNone;
  const auto found = held_.find(id);
  return found == held_.end() ? kNone : found->second.textures;
}

void TextureMemory::Released(HoldId id) {
  const auto found = held_.find(id);
  if (found == held_.end()) return;
  held_bytes_ -= found->second.bytes;
  held_.erase(found);
}

void TextureMemory::ForgetEverything() {
  held_.clear();
  held_bytes_ = 0;
}

}  // namespace texture_loading
