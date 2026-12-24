// How much may be handed to the renderer in one frame. Handing over a texture copies its bytes on the drawing
// thread, so too much in one frame shows as a hitch. The allowance is a share of the time the last frame took, so a
// camo takes about as long to appear at 5 frames a second as at 500; and at least one texture goes through every
// frame, so a texture larger than the allowance is not stuck.
#pragma once

#include <algorithm>
#include <cstdint>

namespace cod3::camo {

class UploadPacer {
 public:
  // Starts a frame that follows one of `seconds_since_last_frame`.
  void BeginFrame(double seconds_since_last_frame) {
    // (written so that a time that is not a number counts as no time)
    const double seconds = seconds_since_last_frame > 0.0 ? std::min(seconds_since_last_frame, kLongestFrame) : 0.0;
    allowance_ = uint64_t(seconds * kShareOfFrame * kCopyBytesPerSecond);
    uploaded_this_frame_ = false;
  }

  // May a texture of `bytes` go to the renderer now? The first one of a frame always may.
  bool Allows(uint64_t bytes) const { return !uploaded_this_frame_ || bytes <= allowance_; }

  void Spent(uint64_t bytes) {
    allowance_ = bytes < allowance_ ? allowance_ - bytes : 0;
    uploaded_this_frame_ = true;
  }

 private:
  // Memory is copied at a few gigabytes a second, and a twentieth of a frame's time may go to copying textures.
  static constexpr double kCopyBytesPerSecond = 4.0 * 1024 * 1024 * 1024;
  static constexpr double kShareOfFrame = 1.0 / 20.0;
  // After a stall (a level loading) the next frame gets a second's allowance, not the whole stall's.
  static constexpr double kLongestFrame = 1.0;
  uint64_t allowance_ = 0;
  bool uploaded_this_frame_ = false;
};

}  // namespace cod3::camo
