// waw - World at War's native renderer: what a draw leaves behind, by the write bits of its pass's two state words.
#pragma once

#include <cstdint>

namespace waw::native {

// What a draw writes. The game also makes draws that only mark places in the stencil: a box around a landing craft
// (material "mc/water_cutaway") marks where the sea may not be drawn. Such a draw puts nothing in the picture; what
// it does to the stencil is told by StencilUse (waw_stencil_use.h).
class DrawWrites {
 public:
  static constexpr uint32_t kColor = 0x08000000u;  // the first word (IW3's GFXS0), as the mod tools' statemaps write it
  static constexpr uint32_t kAlpha = 0x10000000u;
  static constexpr uint32_t kDepth = 0x1u;         // the second word (GFXS1)

  constexpr DrawWrites(uint32_t first_word, uint32_t second_word)
      : color_((first_word & kColor) != 0), alpha_((first_word & kAlpha) != 0), depth_((second_word & kDepth) != 0) {}

  constexpr bool Color() const { return color_; }
  constexpr bool Nothing() const { return !color_ && !alpha_ && !depth_; }  // at most the stencil

 private:
  bool color_, alpha_, depth_;
};

}  // namespace waw::native
