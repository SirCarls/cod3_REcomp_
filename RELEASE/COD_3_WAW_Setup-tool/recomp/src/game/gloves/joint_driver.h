// What moves the corners that hang on one joint of the worn arms: a bone of the game, once the joint's part of the
// arms has been laid on the game's skeleton at rest.
#pragma once

#include <array>
#include <optional>

#include "game/gloves/arm_joint.h"
#include "game/gloves/space_map.h"
#include "game/gloves/turn.h"
#include "game/gloves/vec3.h"

namespace cod3::gloves {

struct JointDriver {
  int bone = 0;            // the game's bone
  SpaceMap onto_rest;      // from where the worn arms are at rest to where the game's are

  // The map that lays a piece of an arm which starts at `from` and points along `direction` down at `to`: turned by
  // `turn`, `length` times as long and `thickness` times as thick.
  static SpaceMap LayPiece(Vec3 from, Vec3 direction, Vec3 to, const Turn& turn, double length, double thickness) {
    const auto carried = [&](Vec3 v) {
      const Vec3 along = direction * v.Dot(direction);
      return turn(along * length + (v - along) * thickness);
    };
    SpaceMap map{carried({1, 0, 0}), carried({0, 1, 0}), carried({0, 0, 1}), {}};
    map.origin = to - map.Direction(from);
    return map;
  }
};

using JointDrivers = std::array<std::optional<JointDriver>, ArmJoint::kCount>;   // by joint number

}  // namespace cod3::gloves
