// One camo map ready to become a texture: all its levels, down to 1 x 1, in the form the renderer takes.
#pragma once

#include <cstdint>
#include <vector>

#include "game/camo/pixel_format.h"

namespace cod3::camo {

struct GpuPicture {
  MapKind kind = MapKind::Colour;
  uint32_t frame = 0;          // which flip-book frame a colour map is
  // Blocks: `format` says which, and the levels are those blocks. Not blocks: the levels are plain pixels of four
  // bytes each in the renderer's order (blue, green, red, alpha).
  bool blocks = false;
  PixelFormat format = PixelFormat::Rgba8;
  uint32_t width = 0, height = 0;                 // of the first level
  std::vector<std::vector<uint8_t>> levels;       // largest first

  uint64_t Bytes() const {
    uint64_t total = 0;
    for (const auto& level : levels) total += level.size();
    return total;
  }
};

// Which block formats the renderer on this machine takes as they are stored.
struct BlockSupport {
  bool bc1 = false, bc2 = false, bc3 = false, bc7 = false;

  bool Takes(PixelFormat format) const {
    switch (format) {
      case PixelFormat::Bc1: return bc1;
      case PixelFormat::Bc2: return bc2;
      case PixelFormat::Bc3: return bc3;
      case PixelFormat::Bc7: return bc7;
      default: return false;
    }
  }
  static BlockSupport None() { return {}; }
  static BlockSupport All() { return {true, true, true, true}; }
};

}  // namespace cod3::camo
