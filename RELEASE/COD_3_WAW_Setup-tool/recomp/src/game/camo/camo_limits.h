// The largest things a .c3camo file may hold. The setup tool writes within these (c3w/converters/camos) and the game
// checks them again, because a file on disk is never trusted.
#pragma once

#include <cstdint>

namespace cod3::camo {

struct CamoLimits {
  uint32_t largest_side;        // pixels, of a map's full picture
  uint64_t largest_map_bytes;   // version 1 and 2: of a map's full picture; version 3: of a map with all its levels
  uint64_t largest_file_bytes;
  uint32_t most_levels;
  uint32_t most_frames;         // flip-book frames; each is a texture of its own (0: this version has no flip books)

  // Versions 1 and 2 are the files written before December 2026; their limits stay as they were.
  static constexpr CamoLimits OfVersion(uint32_t version) {
    if (version >= 3) return {8192, 96ull << 20, 288ull << 20, 14, 128};
    return {4096, 16ull << 20, 64ull << 20, 13, 0};
  }

  // The largest file of any version, for refusing a file by its size before it is read.
  static constexpr uint64_t kLargestFileBytes = 288ull << 20;
};

// Limits of the settings every version carries.
struct MotionLimits {
  static constexpr float kFastestCrawl = 16.0f;        // pattern widths a second, either way
  static constexpr float kSmallestScale = 1.0f / 16.0f;
  static constexpr float kLargestScale = 64.0f;
  static constexpr float kSlowestFrames = 0.1f;        // flip-book frames a second
  static constexpr float kFastestFrames = 120.0f;
};

// A colour map whose mean is darker than this in every channel is refused: the camo pass multiplies the gun by the
// colour map over its mean, so an all but black map would turn the gun black.
struct ColourLimits {
  static constexpr float kDarkestMean = 4.0f / 255.0f;
};

}  // namespace cod3::camo
