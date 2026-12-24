// Packs plain RGBA8 pixels into 4 x 4 blocks (BC1, BC2, BC3, BC7). The game needs this for one thing only: when a
// camo came without its smaller levels, the game makes them, and a texture's levels must all be stored the same way.
// Smaller levels are seen from further away, so a quick fit is enough: each block gets the two end colours that span
// its pixels along their main direction, and each pixel the nearest step between them.
#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include "game/camo/block_decoder.h"
#include "game/camo/pixel_format.h"

namespace cod3::camo {

class BlockEncoder {
 public:
  // One level of RGBA8 pixels (rows packed) as blocks of `format`, which must be a block format. Pixels past the
  // right or bottom edge of a picture whose side is not a multiple of 4 repeat the edge.
  static std::vector<uint8_t> FromRgba(PixelFormat format, std::span<const uint8_t> rgba, uint32_t width,
                                       uint32_t height);

  // One block of each kind; public so the tests can check single blocks.
  static void EncodeBc1Colour(const BlockPixels& pixels, uint8_t* block);   // 8 bytes, always four colours
  static void EncodeBc2Alpha(const BlockPixels& pixels, uint8_t* block);    // 8 bytes
  static void EncodeBc3Alpha(const BlockPixels& pixels, uint8_t* block);    // 8 bytes
  static void EncodeBc7(const BlockPixels& pixels, uint8_t* block);         // 16 bytes, the one-subset mode 6
};

}  // namespace cod3::camo
