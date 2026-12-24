// How the pixels of one camo picture are stored, and the sizes that follow from it.
#pragma once

#include <algorithm>
#include <cstdint>

namespace cod3::camo {

// The numbers are the ones a .c3camo file's table holds.
enum class PixelFormat : uint32_t { Rgba8 = 1, Bc1 = 2, Bc2 = 3, Bc3 = 4, Bc7 = 5 };

// A format's name, for a log line.
inline const char* NameOf(PixelFormat format) {
  switch (format) {
    case PixelFormat::Rgba8: return "RGBA8";
    case PixelFormat::Bc1: return "BC1";
    case PixelFormat::Bc2: return "BC2";
    case PixelFormat::Bc3: return "BC3";
    case PixelFormat::Bc7: return "BC7";
  }
  return "an unknown format";
}

// What a map is for (camo_maps.h says what each one holds). The numbers are the ones a .c3camo file's table holds.
enum class MapKind : uint32_t { Colour = 1, Specular = 2, Environment = 3, Glow = 4 };

// A map's name, for a log line.
inline const char* NameOf(MapKind kind) {
  switch (kind) {
    case MapKind::Colour: return "colour";
    case MapKind::Specular: return "specular";
    case MapKind::Environment: return "environment";
    case MapKind::Glow: return "glow";
  }
  return "an unknown map";
}

// Sizes of a picture's levels. Level 0 is the full picture; each next level is half as wide and high, down to 1 x 1.
class LevelMath {
 public:
  static bool IsBlocks(PixelFormat format) { return format != PixelFormat::Rgba8; }

  // Bytes of one 4 x 4 block (0 for a format that is not made of blocks).
  static uint32_t BlockBytes(PixelFormat format) {
    switch (format) {
      case PixelFormat::Bc1: return 8;
      case PixelFormat::Bc2:
      case PixelFormat::Bc3:
      case PixelFormat::Bc7: return 16;
      default: return 0;
    }
  }

  static uint32_t SideOfLevel(uint32_t side, uint32_t level) { return std::max<uint32_t>(1, side >> level); }

  // Bytes of one level that is width x height pixels.
  static uint64_t BytesOfLevel(PixelFormat format, uint32_t width, uint32_t height) {
    if (!IsBlocks(format)) return uint64_t(width) * height * 4;
    const uint64_t blocks_wide = (uint64_t(width) + 3) / 4, blocks_high = (uint64_t(height) + 3) / 4;
    return blocks_wide * blocks_high * BlockBytes(format);
  }

  // How many levels a full chain has: 1024 x 512 has 11 (1024, 512, ... 1).
  static uint32_t FullChainLength(uint32_t width, uint32_t height) {
    uint32_t count = 1;
    for (uint32_t side = std::max(width, height); side > 1; side >>= 1) ++count;
    return count;
  }
};

}  // namespace cod3::camo
