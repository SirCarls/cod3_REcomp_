// waw - World at War's native renderer: the console's display gamma ramp, put over a picture.
//
// The game's picture reaches the screen through this ramp, and a picture taken of the game has it. The native window
// has it too; a native picture that is saved to be compared has to go through the same ramp, or it looks brighter.

#pragma once

#include <cstddef>
#include <cstdint>

namespace waw::native {

// One ramp: what the display shows for each 8-bit value of red, green and blue.
class DisplayRamp {
 public:
  // shown: must outlive this object.
  explicit DisplayRamp(const uint8_t (&shown)[3][256]) : shown_(shown) {}

  // Over a picture of 4 bytes a pixel, red first; the fourth byte stays.
  void PutOver(uint8_t* rgba, size_t pixel_count) const {
    for (size_t pixel = 0; pixel < pixel_count; ++pixel, rgba += 4)
      for (int channel = 0; channel < 3; ++channel) rgba[channel] = shown_[channel][rgba[channel]];
  }

 private:
  const uint8_t (&shown_)[3][256];
};

}  // namespace waw::native
