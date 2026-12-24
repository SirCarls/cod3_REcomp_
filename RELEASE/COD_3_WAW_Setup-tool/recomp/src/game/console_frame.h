// cod3 - the console's drawn frame, for steps that must have the same speed at any frame rate.
//
// In several places the game moves something a fixed share of the way for each frame it draws, or rolls a die for each
// frame. Its makers watched it at the console's 60 frames a second, so that is the speed they meant. A frame of
// another length gets the share that the console's frames of the same time add up to:
//     left after one console frame     1 - share
//     left after n console frames      (1 - share) to the power n
//     share of a frame as long as n    1 - (1 - share) to the power n
// n need not be a whole number, and any way of cutting the same time into frames gives the same total.
#pragma once

#include <algorithm>
#include <cmath>

namespace cod3::console_frame {

inline constexpr double kPerSecond = 60.0;
inline constexpr double kMilliseconds = 1000.0 / kPerSecond;

// The share of the way (or the chance), 0 to 1, for a frame of `frame_ms`, when it is `console_share` for a frame of
// the console.
inline double ShareOf(double console_share, double frame_ms) {
  if (console_share >= 1.0) return 1.0;
  if (!(console_share > 0.0) || !(frame_ms > 0.0)) return 0.0;
  return 1.0 - std::pow(1.0 - console_share, frame_ms / kMilliseconds);
}

// How many of the console's frames have gone by, for steps that must be made whole: what is left over counts for the
// next picture.
class Frames {
 public:
  int Take(double seconds) {
    owed_ += seconds * kPerSecond;
    const int whole = static_cast<int>(owed_ + kTiny);
    owed_ = std::max(owed_ - whole, 0.0);
    return whole;
  }

 private:
  static constexpr double kTiny = 1e-6;  // a sixtieth of a second has no exact float

  double owed_ = 0.0;
};

}  // namespace cod3::console_frame
