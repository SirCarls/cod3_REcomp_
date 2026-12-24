#include "made_up_hand.h"

#include <cmath>
#include <numbers>

namespace cod3::gloves::tests {

Vec3 MadeUpHand::Turned(Vec3 v, Vec3 axis, double degrees) {
  const double angle = degrees * std::numbers::pi / 180.0, c = std::cos(angle), s = std::sin(angle);
  return v * c + axis.Cross(v) * s + axis * (axis.Dot(v) * (1.0 - c));
}

MadeUpHand::Arm MadeUpHand::Build(int side) const {
  const double out = side == 0 ? 1.0 : -1.0;   // which way along y the little finger is
  Arm arm;
  arm.wrist = Vec3{0, 6.0 * out, 0} * size;
  arm.elbow = arm.wrist - Vec3{forearm, 0, 0} * size;
  arm.shoulder = arm.elbow - Vec3{upper_arm, 0, 0} * size;

  const std::array<double, 3> bone_lengths{1.8, 1.2, 1.0};   // of a finger, from the knuckle to the tip
  const auto lay_finger = [&](int finger, Vec3 start, Vec3 direction, Vec3 hinge) {
    Vec3 at = arm.wrist + start * size;
    for (size_t joint = 0; joint < 3; ++joint) {
      arm.fingers[size_t(finger)][joint] = at;
      direction = Turned(direction, hinge, curl);
      at = at + direction * (bone_lengths[joint] * size);
    }
    arm.fingers[size_t(finger)][3] = at;
  };
  // The thumb points forward and away from the other fingers, and hangs a little towards the palm.
  const Vec3 thumb = Vec3{0.7, -0.6 * out, -0.35}.Direction();
  lay_finger(0, {1.0, -0.3 * palm_width * out, -0.4}, thumb, Vec3{0.3, 0.9 * out, 0}.Direction() * out);
  for (int finger = 1; finger <= 4; ++finger) {
    const double beside = (finger - 2.5) / 3.0;   // from -0.5 to 0.5 across the palm
    const Vec3 forward = Vec3{1.0, 0.25 * beside * out, 0}.Direction();
    lay_finger(finger, {palm_length, beside * palm_width * out, 0}, forward, Vec3{-forward.y, forward.x, 0});
  }
  return arm;
}

}  // namespace cod3::gloves::tests
