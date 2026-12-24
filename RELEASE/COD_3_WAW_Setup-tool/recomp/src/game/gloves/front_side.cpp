#include "game/gloves/front_side.h"

#include <cmath>

#include "game/gloves/vec3.h"

namespace cod3::gloves {

Winding FrontSide::OnTheScreen(const float world[16], const float view_projection[16]) {
  // How a step in the arms' space changes one number of the clip space: a column of the two matrices' product.
  const auto change = [&](int column) {
    double along[3] = {};
    for (int row = 0; row < 3; ++row)
      for (int k = 0; k < 4; ++k) along[row] += double(world[4 * row + k]) * view_projection[4 * k + column];
    return Vec3{along[0], along[1], along[2]};
  };
  constexpr int kX = 0, kY = 1, kW = 3;
  const double mirror = change(kX).Dot(change(kY).Cross(change(kW)));
  if (!std::isfinite(mirror) || mirror == 0) return Winding::Unknown;
  return mirror > 0 ? Winding::Clockwise : Winding::CounterClockwise;
}

}  // namespace cod3::gloves
