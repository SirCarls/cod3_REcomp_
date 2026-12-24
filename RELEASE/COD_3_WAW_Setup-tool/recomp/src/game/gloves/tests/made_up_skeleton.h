// A made-up skeleton like that of the game's own arms, and poses of it.
#pragma once

#include <vector>

#include "game/gloves/game_skeleton.h"
#include "game/gloves/space_map.h"
#include "made_up_hand.h"

namespace cod3::gloves::tests {

struct SkeletonShape {
  MadeUpHand hand;
  // Every finger but the thumb with bones of its own, or (as in multiplayer) one for the finger next to the thumb
  // and one for all others, both bending at the second and third joint only.
  bool few_fingers = false;
  bool twist_bones = true;       // three along each forearm, on the upper arm
  bool right_arm_first = false;  // the order of the two arms in the skeleton
  double turned = 0;             // the whole skeleton about a slanted axis, in degrees
};

class MadeUpSkeleton {
 public:
  explicit MadeUpSkeleton(const SkeletonShape& shape);

  // One arm's bones (side 0: the left one).
  struct Arm {
    int upper_arm = 0, forearm = 0, hand = 0;
    std::vector<int> thumb;
    std::vector<std::vector<int>> fingers;
    std::vector<int> twists;
  };
  const Arm& arm(int side) const { return arms_[side]; }
  const std::vector<GameBone>& bones() const { return bones_; }
  Vec3 Place(int bone) const { return places_[size_t(bone)]; }

  // How each bone carries its corners when the bones in `turned` are turned about their own places by `degrees`
  // about `axis` (in the model's space at rest), with everything that hangs on them.
  std::vector<SpaceMap> Pose(const std::vector<int>& turned, Vec3 axis, double degrees) const;
  static SpaceMap TurnAbout(Vec3 place, Vec3 axis, double degrees);

 private:
  int Add(int parent, Vec3 place, Vec3 points_to);
  void AddArm(int side, int parent, const SkeletonShape& shape);
  Vec3 Moved(Vec3 v) const { return MadeUpHand::Turned(v, kSlanted, whole_turned_); }

  static constexpr Vec3 kSlanted{0.6, 0.0, 0.8};
  double whole_turned_ = 0;
  std::vector<GameBone> bones_;
  std::vector<Vec3> places_;
  Arm arms_[2];
};

}  // namespace cod3::gloves::tests
