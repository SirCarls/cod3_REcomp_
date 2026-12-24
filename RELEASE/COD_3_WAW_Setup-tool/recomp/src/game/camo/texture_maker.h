// What the camo code needs from the renderer, and nothing more. The game hands in one that calls ngl_vk; the tests
// hand in one that only counts. So none of the camo classes includes the renderer.
#pragma once

#include <cstdint>

#include "game/camo/gpu_picture.h"

namespace cod3::camo {

// What came of making one texture.
struct MakeOutcome {
  uint32_t texture = 0;      // the renderer's number for it; 0 when it wasn't made
  bool table_full = false;   // not made because the renderer has no place left for another texture
};

class TextureMaker {
 public:
  virtual ~TextureMaker() = default;

  // Which block formats the renderer takes as stored, right now.
  virtual BlockSupport Blocks() const = 0;
  // The largest texture side the GPU can hold, in pixels (0: not known).
  virtual uint32_t LargestSide() const = 0;
  // Makes a texture from a prepared picture.
  virtual MakeOutcome Make(const GpuPicture& picture) = 0;
  // Gives one texture back to the renderer. Its number must not be drawn with afterwards.
  virtual void Free(uint32_t texture) = 0;
};

}  // namespace cod3::camo
