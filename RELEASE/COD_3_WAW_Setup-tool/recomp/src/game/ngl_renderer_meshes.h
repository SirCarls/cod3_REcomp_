// The renderer's shapes, as the glove classes see them (game/gloves/mesh_maker.h).
#pragma once

#include <cstdint>
#include <span>

#include "game/gloves/mesh_maker.h"

namespace cod3::ngl_gloves {

class RendererMeshes : public gloves::MeshMaker {
 public:
  uint32_t Make(std::span<const gloves::DrawnCorner> corners, std::span<const uint16_t> triangles) override;
  void Free(uint32_t mesh) override;
  uint32_t FrameCorners(std::span<const gloves::DrawnCorner> corners) override;
};

}  // namespace cod3::ngl_gloves
