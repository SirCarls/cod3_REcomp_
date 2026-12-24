#include "counting_texture_maker.h"

namespace cod3::camo::tests {

MakeOutcome CountingTextureMaker::Make(const GpuPicture& picture) {
  MakeOutcome outcome;
  if (live_.size() >= table_room) {
    outcome.table_full = true;
    return outcome;
  }
  if (refuse_everything || (picture.blocks && refuse_blocks)) return outcome;
  if (most_bytes_a_texture && picture.Bytes() > most_bytes_a_texture) return outcome;
  Made made;
  made.blocks = picture.blocks, made.format = picture.format;
  made.width = picture.width, made.height = picture.height;
  made.levels = picture.levels;
  made.bytes = picture.Bytes();
  made_bytes_in_order_.push_back(made.bytes);
  outcome.texture = next_number_++;
  live_[outcome.texture] = std::move(made);
  ++made_count_;
  return outcome;
}

void CountingTextureMaker::Free(uint32_t texture) {
  if (live_.erase(texture)) ++freed_count_;
  else ++wrong_frees_;
}

uint64_t CountingTextureMaker::live_bytes() const {
  uint64_t total = 0;
  for (const auto& [number, made] : live_) total += made.bytes;
  return total;
}

}  // namespace cod3::camo::tests
