// A rotation.
#pragma once

#include "game/gloves/space_map.h"
#include "game/gloves/vec3.h"

namespace cod3::gloves {

class Turn {
 public:
  Turn() = default;   // no turn at all
  // The turn that takes the frame `from` to the frame `to`. A frame is three directions at right angles to each other.
  struct Frame {
    Vec3 x, y, z;
  };
  static Turn BetweenFrames(const Frame& from, const Frame& to);
  // The smallest turn that takes the direction `from` to the direction `to` (both one unit long).
  static Turn Between(Vec3 from, Vec3 to);

  Vec3 operator()(Vec3 v) const { return x_ * v.x + y_ * v.y + z_ * v.z; }
  // This turn first, then `next`.
  Turn Then(const Turn& next) const { return Turn(next(x_), next(y_), next(z_)); }

 private:
  Turn(Vec3 x, Vec3 y, Vec3 z) : x_(x), y_(y), z_(z) {}
  Vec3 x_{1, 0, 0}, y_{0, 1, 0}, z_{0, 0, 1};   // where the three axes go
};

}  // namespace cod3::gloves
