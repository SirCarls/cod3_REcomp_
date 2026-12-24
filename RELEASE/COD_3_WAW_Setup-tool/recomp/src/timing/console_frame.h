// The console's drawn picture, for steps that must have the same speed at any frame rate. Every game's port can use it.
//
// In several places a game moves something a fixed share of the way for each picture it draws, or rolls a die for each
// picture. Its makers watched it at the console's 60 pictures a second, so that is the speed they meant. A picture of
// another length gets the share that the console's pictures of the same time add up to:
//     left after one console picture     1 - share
//     left after n console pictures      (1 - share) to the power n
//     share of a picture as long as n    1 - (1 - share) to the power n
// n need not be a whole number, and any way of cutting the same time into pictures gives the same total.
#pragma once

#include <cmath>

namespace timing::console_frame {

inline constexpr double kPerSecond = 60.0;
inline constexpr double kMilliseconds = 1000.0 / kPerSecond;

// The share of the way (or the chance), 0 to 1, for a picture of `picture_ms`, when it is `console_share` for a picture
// of the console.
inline double ShareOf(double console_share, double picture_ms) {
  if (console_share >= 1.0) return 1.0;
  if (!(console_share > 0.0) || !(picture_ms > 0.0)) return 0.0;
  return 1.0 - std::pow(1.0 - console_share, picture_ms / kMilliseconds);
}

}  // namespace timing::console_frame
