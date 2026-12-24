// The joints of a pair of arms that an arms file knows, and their numbers in it: 18 on each side, the left arm's
// first. On a side: the shoulder, the elbow, the wrist, then three of each finger from the hand outwards, the thumb's
// before the others'. The setup tool keeps the same numbers (c3w/converters/gloves/arm_joint.py).
#pragma once

namespace cod3::gloves {

struct ArmJoint {
  static constexpr int kShoulder = 0, kElbow = 1, kWrist = 2;
  static constexpr int kFirstFinger = 3;
  static constexpr int kFingers = 5;            // the thumb is finger 0
  static constexpr int kJointsAFinger = 3;
  static constexpr int kASide = kFirstFinger + kFingers * kJointsAFinger;
  static constexpr int kCount = 2 * kASide;

  // side: 0 the left arm, 1 the right one. joint: 0 is the one nearest the hand.
  static constexpr int OfFinger(int side, int finger, int joint) {
    return side * kASide + kFirstFinger + finger * kJointsAFinger + joint;
  }
};

}  // namespace cod3::gloves
