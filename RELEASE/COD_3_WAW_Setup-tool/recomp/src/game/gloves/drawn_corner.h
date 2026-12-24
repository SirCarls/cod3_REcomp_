// One corner of the arms as the renderer draws it: ngl_vk's mesh corner, float for float (NGL_VK_CORNER_FLOATS; the
// game's door to the gloves checks that the two stay the same).
#pragma once

#include <cstdint>

namespace cod3::gloves {

struct DrawnCorner {
  float place[3] = {};
  float uv[2] = {};
  float lightmap_uv[2] = {};          // the arms have no light map
  uint32_t colour = 0xFFFFFFFFu;      // white: the pictures alone give the colour
  float normal[3] = {};
};

}  // namespace cod3::gloves
