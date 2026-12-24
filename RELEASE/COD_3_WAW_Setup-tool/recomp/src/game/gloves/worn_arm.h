// One arm of the pair the player wears, by its joints.
#pragma once

#include <vector>

#include "game/gloves/arms_model.h"
#include "game/gloves/vec3.h"

namespace cod3::gloves {

// A finger's joints from the hand outwards.
struct WornFinger {
  std::vector<int> joints;           // their numbers (ArmJoint)
  std::vector<Vec3> places;
  std::vector<double> down;          // how far each lies from the wrist, measured along the finger's bones
  Vec3 tip_direction;                // from the last joint to the finger's tip
};

struct WornArm {
  // side: 0 the left arm, 1 the right one. False when the arms lack a joint that no arm can do without.
  static bool Read(const ArmsModel& arms, int side, WornArm* arm);

  int side = 0;
  Vec3 shoulder, elbow, wrist;
  WornFinger thumb;                  // without joints: the hand has none that bends
  std::vector<WornFinger> fingers;   // the others that bend, the one next to the thumb first

 private:
  static WornFinger ReadFinger(const ArmsModel& arms, int side, int finger, Vec3 wrist);
  static Vec3 TipDirection(const ArmsModel& arms, int last_joint, Vec3 place, Vec3 otherwise);
};

}  // namespace cod3::gloves
