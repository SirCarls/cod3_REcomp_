// How the game's skeleton moves a pair of worn arms: a driver for every joint of the arms.
//
// It is worked out once for a pair and a skeleton, from the two shapes at rest alone. Nothing in it knows which game
// the arms are from or which of Call of Duty 3's skeletons they are laid on.
#pragma once

#include <string>
#include <vector>

#include "game/gloves/arms_model.h"
#include "game/gloves/game_arm_finder.h"
#include "game/gloves/game_skeleton.h"
#include "game/gloves/hand_fit.h"
#include "game/gloves/joint_driver.h"

namespace cod3::gloves {

// A bone that turns the forearm's skin with the hand, and where along the forearm the skin follows it alone: 0 is the
// elbow, 1 the wrist.
struct TwistDriver {
  int bone = 0;
  double at = 0;
};

class ArmsRig {
 public:
  // False and why not when the skeleton isn't that of two arms or the worn arms lack something.
  static bool Fit(const ArmsModel& arms, const GameSkeleton& skeleton, ArmsRig* rig, std::string* why);

  // The driver of each joint the arms have.
  const JointDrivers& joints() const { return joints_; }
  // Each side's twist bones, the one nearest the elbow first. They move the forearm in place of its one bone.
  const std::vector<TwistDriver>& twists(int side) const { return twists_[size_t(side)]; }

 private:
  void AddArm(const WornArm& worn, const GameArm& game, const GameSkeleton& skeleton, const HandFit& hand);
  void AddTwists(int side, const GameArm& game, const GameSkeleton& skeleton);

  JointDrivers joints_;
  std::array<std::vector<TwistDriver>, 2> twists_;
};

}  // namespace cod3::gloves
