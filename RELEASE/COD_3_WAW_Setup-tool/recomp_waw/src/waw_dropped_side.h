// waw - World at War's native renderer: which side of its triangles a draw drops.
//
// A thin thing seen from both sides, such as the thatch of a hut's roof, is in the level twice in the same place: one
// sheet wound each way, each lit for the side it faces. The console draws only the sheet that faces the eye. Drawn
// without that, both lie at the same depth and the sheet lit for outside can win indoors.

#pragma once

#include <cstdint>

#include "ngl_vk.h"
#include "waw_native_layout.h"

namespace waw::native {

// The game's choice of side, read from a draw's first state word.
class DroppedSide {
 public:
  // NGL_VK_CULL_*, for ngl_vk_mesh_draw's cull. Bits 14 and 15 of the word pick the console's cull register from the
  // game's own table (82432E68; it holds 0, 0, 6, 2). The register is the chip's PA_SU_SC_MODE_CNTL: bit 0 drops the
  // front and bit 1 the back; bit 2: the front is the side that winds clockwise on the screen.
  static uint32_t Of(const uint8_t* base, uint32_t state_bits) {
    const uint32_t mode = Load32(base, kCullModes + 4u * ((state_bits >> 14) & 3u));
    const bool front = (mode & 1u) != 0, back = (mode & 2u) != 0, front_is_clockwise = (mode & 4u) != 0;
    if (front == back) return NGL_VK_CULL_NONE;
    return front == front_is_clockwise ? NGL_VK_CULL_CW : NGL_VK_CULL_CCW;
  }

  // Makes a draw drop its side, whether it is blended or not.
  static void Give(const uint8_t* base, uint32_t state_bits, ngl_vk_mesh_draw& draw) {
    draw.cull = Of(base, state_bits);
    draw.blended_cull = 1;
  }

 private:
  static constexpr uint32_t kCullModes = 0x820AD160u;
};

}  // namespace waw::native
