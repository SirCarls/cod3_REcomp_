// Turns one stored map into a GpuPicture, at full size.
//
// Why this class exists: the game used to decode every camo to plain pixels and shrink it to 1024, because plain
// pixels at full size take four to eight times the memory. Here a block-compressed map stays block-compressed (the
// GPU reads the blocks directly), so the full-size picture costs no more memory than the shrunken one did.
//
// Rules, in order:
//   1. Use the stored levels as they are, starting from the largest one the GPU can hold.
//   2. A picture stored without its smaller levels gets them made here, so it doesn't sparkle at a distance.
//   3. The levels are decoded to plain pixels only when the GPU can't take the blocks, or when levels have to be made
//      for a BC1 picture with see-through pixels (the BC1 blocks made here are always solid).
#pragma once

#include <cstdint>
#include <vector>

#include "game/camo/camo_file.h"
#include "game/camo/gpu_picture.h"

namespace cod3::camo {

struct PrepareRules {
  uint32_t largest_side = 0;    // the largest side to use, in pixels (0: no limit)
  BlockSupport block_support;   // which block formats may stay blocks
};

class PicturePreparer {
 public:
  explicit PicturePreparer(const PrepareRules& rules) : rules_(rules) {}

  GpuPicture Prepare(const StoredMap& map) const;

  // Half the size (each new pixel is the mean of a 2 x 2 square; an odd side repeats its last row or column).
  static std::vector<uint8_t> Halve(const std::vector<uint8_t>& rgba, uint32_t width, uint32_t height,
                                    uint32_t* new_width, uint32_t* new_height);

 private:
  bool CanStayBlocks(const StoredMap& map) const;
  uint32_t FirstLevelThatFits(const StoredMap& map) const;
  void AddLevel(GpuPicture* picture, const std::vector<uint8_t>& rgba, uint32_t width, uint32_t height) const;

  PrepareRules rules_;
};

}  // namespace cod3::camo
