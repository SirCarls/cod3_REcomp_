// cod3 - where the console's programs keep what native code still has to ask them for.
//
// Native code holds its own data in memory that the operating system gives it, wherever that is. Until the last
// translated function is gone, some facts live only in the console program's own memory. Their addresses belong in this
// table, one column for each program, and nowhere in the logic.
#pragma once

#include <cstdint>

#include "game/program.h"

namespace cod3 {

struct ConsolePlaces {
  // While the render job draws a list:                          campaign    multiplayer
  static constexpr uint32_t kScene              = COD3_ADDR(0x8290E9AC, 0x82A8C134);  // the scene being drawn
  static constexpr uint32_t kPreviousNode       = COD3_ADDR(0x8290E9B4, 0x82A8C13C);  // 0 at a list's start
  static constexpr uint32_t kLightFeatures      = COD3_ADDR(0x8290F28C, 0x82A8C1A0);  // a change sets shaders up again
  static constexpr uint32_t kNoMovingTextures   = COD3_ADDR(0x829111C4, 0x82A8E0D4);  // the empty list
  static constexpr uint32_t kPatchesOn          = COD3_ADDR(0x82911240, 0x82A8E150);  // a byte
  // The shader parameter that all lightmaps are bound to
  static constexpr uint32_t kLightmapParameter  = COD3_ADDR(0x829114E0, 0x82A8E3F0);
};

}  // namespace cod3
