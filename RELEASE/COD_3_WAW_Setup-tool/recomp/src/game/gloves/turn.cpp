#include "game/gloves/turn.h"

#include <cmath>

namespace cod3::gloves {

Turn Turn::BetweenFrames(const Frame& from, const Frame& to) {
  // An axis seen from the first frame, put together again from the second.
  const auto carried = [&](double along_x, double along_y, double along_z) {
    return to.x * along_x + to.y * along_y + to.z * along_z;
  };
  return Turn(carried(from.x.x, from.y.x, from.z.x), carried(from.x.y, from.y.y, from.z.y),
              carried(from.x.z, from.y.z, from.z.z));
}

Turn Turn::Between(Vec3 from, Vec3 to) {
  const double cosine = from.Dot(to);
  const Vec3 axis = from.Cross(to);
  // Nearly opposite directions have no smallest turn of their own: half a turn about any axis at right angles does.
  if (cosine < -1.0 + 1e-9) {
    const Vec3 aside = std::fabs(from.x) < 0.9 ? Vec3{1, 0, 0} : Vec3{0, 1, 0};
    const Vec3 about = from.Cross(aside).Direction();
    const auto half_turn = [&](Vec3 v) { return about * (2.0 * about.Dot(v)) - v; };
    return Turn(half_turn({1, 0, 0}), half_turn({0, 1, 0}), half_turn({0, 0, 1}));
  }
  // Rodrigues' formula, with sine and cosine taken from the two directions themselves.
  const double rest = 1.0 / (1.0 + cosine);
  const auto turned = [&](Vec3 v) { return v * cosine + axis.Cross(v) + axis * (axis.Dot(v) * rest); };
  return Turn(turned({1, 0, 0}), turned({0, 1, 0}), turned({0, 0, 1}));
}

}  // namespace cod3::gloves
