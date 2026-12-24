// How a moving camo moves: its pattern slides over the gun, its glow slides behind the pattern in two copies, and a
// flip book shows one frame after another. All of it follows real time, so it looks the same at 5 frames a second and
// at 500: each frame adds the time that really passed since the frame before, however long that was.
#pragma once

#include <cstdint>

#include "game/camo/camo_speeds.h"
#include "game/camo/slide.h"

namespace cod3::camo {

class CamoMotion {
 public:
  CamoMotion() = default;
  // frame_count: 0 or 1 for a camo that is not a flip book.
  CamoMotion(const CamoSpeeds& speeds, uint32_t frame_count);

  // Moves the camo on by `seconds` of real time. `speed_scale` is the player's speed setting (1: as imported,
  // 0: still); it slows or speeds every part alike.
  void Advance(double seconds, double speed_scale);

  const Slide& pattern() const { return pattern_; }
  const Slide& glow_first() const { return glow_first_; }
  const Slide& glow_second() const { return glow_second_; }
  uint32_t frame() const;                               // the flip-book frame to show now (0 without a flip book)
  bool is_flip_book() const { return frame_count_ > 1; }
  bool is_moving() const {
    return pattern_.is_moving() || glow_first_.is_moving() || glow_second_.is_moving() || is_flip_book();
  }
  // Real time given to Advance so far, whatever the speed setting was (the debug motion log's clock).
  double seconds_advanced() const { return seconds_advanced_; }

 private:
  Slide pattern_, glow_first_, glow_second_;
  double frames_per_second_ = 0;
  uint32_t frame_count_ = 0;
  double frame_position_ = 0;            // frames shown so far, kept within the flip book's length
  double seconds_advanced_ = 0;
};

}  // namespace cod3::camo
