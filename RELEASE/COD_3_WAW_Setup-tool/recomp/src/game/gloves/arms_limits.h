// The largest things a .c3arms file may hold. The setup tool writes within these
// (c3w/converters/gloves/arms_limits.py has the same numbers) and the game checks them again, because a file on disk
// is never trusted.
#pragma once

#include <cstdint>

namespace cod3::gloves {

struct ArmsLimits {
  static constexpr uint32_t kMostSurfaces = 16;
  static constexpr uint32_t kMostCornersASurface = 65535;
  static constexpr uint32_t kMostTrianglesASurface = 3 * kMostCornersASurface;
  static constexpr uint32_t kMostJointsACorner = 4;
  static constexpr uint64_t kLargestFileBytes = 32ull << 20;
  static constexpr float kLargestPlace = 1e4f;    // how far from the middle of the model anything may be
  static constexpr float kLargestNormal = 2.0f;
  static constexpr float kLargestUv = 1e3f;
  static constexpr float kLargestShare = 1.0002f;
  static constexpr float kMostSharesOff = 0.002f;   // how far from 1 a corner's shares may add up
};

}  // namespace cod3::gloves
