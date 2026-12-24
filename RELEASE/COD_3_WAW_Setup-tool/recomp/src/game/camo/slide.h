// A picture that slides, by real time. It repeats, so a slide of a whole width shows the same as none: only the part
// within one width is kept, and the numbers never grow however long the game runs.
#pragma once

#include <cmath>

#include "game/camo/camo_speeds.h"

namespace cod3::camo {

// How far a picture has slid to the right and down, in its own widths, always within -1 to 1.
struct SlidSoFar {
  float right = 0, down = 0;
};

class Slide {
 public:
  Slide() = default;
  explicit Slide(const Crawl& speed) : speed_u_(speed.u), speed_v_(speed.v) {}

  void Advance(double seconds) {
    u_ = std::fmod(u_ + speed_u_ * seconds, 1.0);
    v_ = std::fmod(v_ + speed_v_ * seconds, 1.0);
  }

  SlidSoFar so_far() const { return {float(u_), float(v_)}; }
  bool is_moving() const { return speed_u_ != 0 || speed_v_ != 0; }

 private:
  double speed_u_ = 0, speed_v_ = 0;
  double u_ = 0, v_ = 0;
};

}  // namespace cod3::camo
