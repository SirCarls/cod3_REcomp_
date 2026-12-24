// A stand-in for the renderer in the tests: it makes no texture, it hands out numbers and remembers what it was
// given, and it can be told to refuse the way a real GPU might.
#pragma once

#include <cstdint>
#include <map>
#include <vector>

#include "game/camo/texture_maker.h"

namespace cod3::camo::tests {

class CountingTextureMaker : public TextureMaker {
 public:
  // What the tests set.
  BlockSupport block_support = BlockSupport::All();
  uint32_t largest_side = 0;
  uint32_t table_room = 2048;      // how many textures the table holds
  bool refuse_blocks = false;      // refuses every block picture although it said it takes them
  bool refuse_everything = false;
  uint64_t most_bytes_a_texture = 0;   // not 0: a larger picture is refused, as by a GPU short of memory

  // One texture as it was handed over.
  struct Made {
    bool blocks = false;
    PixelFormat format = PixelFormat::Rgba8;
    uint32_t width = 0, height = 0;
    std::vector<std::vector<uint8_t>> levels;
    uint64_t bytes = 0;
  };

  BlockSupport Blocks() const override { return block_support; }
  uint32_t LargestSide() const override { return largest_side; }
  MakeOutcome Make(const GpuPicture& picture) override;
  void Free(uint32_t texture) override;

  // The renderer forgot everything (a new level): every number is gone.
  void ForgetAll() { live_.clear(); }

  const std::map<uint32_t, Made>& live() const { return live_; }
  uint64_t live_bytes() const;
  uint32_t made_count() const { return made_count_; }
  uint32_t freed_count() const { return freed_count_; }
  uint32_t wrong_frees() const { return wrong_frees_; }   // a number that was not live given back
  const std::vector<uint64_t>& made_bytes_in_order() const { return made_bytes_in_order_; }

 private:
  std::map<uint32_t, Made> live_;
  uint32_t next_number_ = 2;   // (the real renderer keeps number 1 for itself)
  uint32_t made_count_ = 0, freed_count_ = 0, wrong_frees_ = 0;
  std::vector<uint64_t> made_bytes_in_order_;
};

}  // namespace cod3::camo::tests
