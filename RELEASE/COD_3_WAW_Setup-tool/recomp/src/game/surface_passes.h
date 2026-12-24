// cod3 - leaves out the part of a surface's draw that only the console's graphics chip used.
//
// The game draws each surface of each view through one function (campaign 0x82143F70, cod3mp 0x8215BD78). For every
// one it works out the surface's light, fills its shader's values and sends both to Direct3D. With the native renderer
// nobody sees that draw, and the native side makes the same values itself, from the list (takelight, takepass in
// ngl_side). With four players that is about 5000 surfaces a picture and a fifth of the game's own thread.
//
// What later code still reads is kept: a surface that sets up something shared is drawn in full, as before.
#pragma once

#include <cstdint>

namespace cod3 {

class SurfacePasses {
 public:
  // On the render job's thread, before the game draws the surface `node` of the current list.
  static bool CanLeaveOut(uint8_t* base, uint32_t node);

 private:
  static bool StartsOrEndsRun(uint8_t* base, uint32_t node);
  static bool SetsUpShader(uint8_t* base, uint32_t shader, uint32_t material);
  static bool HasMovingTextures(uint8_t* base, uint32_t material);
  static bool DrawnAsPatches(uint8_t* base, uint32_t shader);
  static bool HasOneReadyPass(uint8_t* base, uint32_t technique);
};

}  // namespace cod3
