// The renderer's textures, as the camo classes see them (game/camo/texture_maker.h). The guns' camos and the arms'
// pictures both go through this one class, so nothing else in the game's camo and glove code calls ngl_vk for a
// texture.
#pragma once

#include <cstdint>

#include "game/camo/texture_maker.h"

namespace cod3::ngl_camo {

class RendererTextures : public camo::TextureMaker {
 public:
  camo::BlockSupport Blocks() const override;
  // The device's largest picture side.
  uint32_t LargestSide() const override;
  camo::MakeOutcome Make(const camo::GpuPicture& picture) override;
  void Free(uint32_t texture) override;
};

}  // namespace cod3::ngl_camo
