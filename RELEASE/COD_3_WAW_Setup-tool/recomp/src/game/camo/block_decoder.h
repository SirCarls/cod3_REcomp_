// Turns block-compressed pixels (BC1, BC2, BC3, BC7) into plain RGBA8. Used when the GPU can't take the blocks
// themselves, and when smaller levels have to be made from a picture that came without them.
#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "game/camo/pixel_format.h"

namespace cod3::camo {

// The 16 pixels of one 4 x 4 block, row by row, each red, green, blue, alpha.
using BlockPixels = std::array<std::array<uint8_t, 4>, 16>;

class BlockDecoder {
 public:
  // One level (width x height pixels, stored in `format`) as RGBA8, rows packed. `level` must hold exactly the
  // level's bytes (LevelMath::BytesOfLevel). Any bit pattern is a valid block, so this cannot fail.
  static std::vector<uint8_t> ToRgba(PixelFormat format, std::span<const uint8_t> level, uint32_t width,
                                     uint32_t height);

  // One block of each kind; public so the tests can check single blocks.
  static void DecodeBc1Colour(const uint8_t* block, bool four_colours_always, BlockPixels* pixels);
  static void DecodeBc2Alpha(const uint8_t* block, BlockPixels* pixels);
  static void DecodeBc3Alpha(const uint8_t* block, BlockPixels* pixels);
  static void DecodeBc7(const uint8_t* block, BlockPixels* pixels);
};

}  // namespace cod3::camo
