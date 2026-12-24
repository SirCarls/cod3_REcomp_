// Made-up arms for the tests: shapes like a person's, with numbers from no game. The same description gives a pair of
// worn arms (an arms file's model) and a skeleton like the game's.
#pragma once

#include <array>
#include <vector>

#include "game/gloves/vec3.h"

namespace cod3::gloves::tests {

// Where the joints of one arm are. The arm lies along x with the hand's back up (z); `side` 0 is a left arm, 1 a
// right one, its mirror image.
struct MadeUpHand {
  double size = 1.0;              // of everything
  double palm_length = 4.0;       // from the wrist to the knuckles
  double palm_width = 3.0;        // from the first finger's knuckle to the last's
  double curl = 0.0;              // how far each finger joint is bent towards the palm, in degrees
  double upper_arm = 12.0, forearm = 11.0;

  struct Arm {
    Vec3 shoulder, elbow, wrist;
    // The thumb first; three joints each and then the tip.
    std::array<std::array<Vec3, 4>, 5> fingers;
  };
  Arm Build(int side) const;

  // `v` turned about the unit axis `axis` by `degrees`.
  static Vec3 Turned(Vec3 v, Vec3 axis, double degrees);
};

}  // namespace cod3::gloves::tests
