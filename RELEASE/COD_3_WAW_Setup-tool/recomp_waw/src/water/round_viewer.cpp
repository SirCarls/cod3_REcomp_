// waw - the water round the viewer, eased by time instead of by picture. [clock-effects-audit] 2026-12-22
// See water/round_viewer.h. The game's own steps are in its function 0x82415588.

#include "water/round_viewer.h"

#include <algorithm>
#include <cmath>

#include "timing/console_frame.h"

namespace waw::water {
namespace {

constexpr double kHeightShare = 0.125;    // of the way in one console picture
constexpr double kReachShare = 0.03125;

double Distance(Place a, Place b) { return std::hypot(double(a.x) - b.x, double(a.y) - b.y, double(a.z) - b.z); }

double Eased(double now, double goal, double share) { return now + (goal - now) * share; }

}  // namespace

RoundViewer RoundViewer::After(double picture_ms, Place viewer, double water_height, double spacing) const {
  namespace console = timing::console_frame;
  if (!(picture_ms > 0.0)) return {height_, reach_, viewer};   // no time went by
  const double points_a_console_picture =
      Distance(viewer, viewer_) / spacing * console::kMilliseconds / picture_ms;
  const double reach_goal = std::sqrt(1.0 - std::clamp(points_a_console_picture, 0.0, 1.0));
  return {float(Eased(height_, water_height, console::ShareOf(kHeightShare, picture_ms))),
          float(Eased(reach_, reach_goal, console::ShareOf(kReachShare, picture_ms))), viewer};
}

}  // namespace waw::water
