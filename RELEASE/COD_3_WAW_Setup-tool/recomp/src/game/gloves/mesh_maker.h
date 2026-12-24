// What the glove classes need from the renderer for shapes, and nothing more (game/camo/texture_maker.h is the same
// for pictures). The game hands in one that calls ngl_vk; the tests hand in one that only counts.
#pragma once

#include <cstdint>
#include <span>

#include "game/gloves/drawn_corner.h"

namespace cod3::gloves {

class MeshMaker {
 public:
  virtual ~MeshMaker() = default;

  // Keeps a surface's triangles with the renderer, three corners each. `corners` are its corners at rest; a picture
  // is drawn with corners of its own (FrameCorners). Returns the renderer's number for it, 0 when it wasn't made.
  virtual uint32_t Make(std::span<const DrawnCorner> corners, std::span<const uint16_t> triangles) = 0;
  // Gives a surface's triangles back. The number must not be drawn with afterwards.
  virtual void Free(uint32_t mesh) = 0;
  // Hands over a surface's corners for the picture being made now. Returns the renderer's number for them, 0 when
  // this picture has no room left.
  virtual uint32_t FrameCorners(std::span<const DrawnCorner> corners) = 0;
};

}  // namespace cod3::gloves
