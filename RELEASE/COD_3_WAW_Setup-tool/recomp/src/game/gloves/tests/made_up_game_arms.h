// The game's own arms in the tests: a made-up skeleton in a pose the test picks.
#pragma once

#include <utility>
#include <vector>

#include "game/gloves/game_arms.h"
#include "made_up_skeleton.h"

namespace cod3::gloves::tests {

class MadeUpGameArms : public GameArms {
 public:
  explicit MadeUpGameArms(uint32_t number, const SkeletonShape& shape = {})
      : skeleton_(shape), number_(number), skin(skeleton_.Pose({}, {1, 0, 0}, 0)) {}

  uint32_t Skeleton() const override { return number_; }
  bool ReadBones(std::vector<GameBone>* bones) const override {
    ++bones_read;
    *bones = skeleton_.bones();
    return can_be_read;
  }
  bool ReadSkin(std::vector<SpaceMap>* now) const override {
    ++skins_read;
    *now = skin;
    return true;
  }
  const MadeUpSkeleton& skeleton() const { return skeleton_; }

 private:
  MadeUpSkeleton skeleton_;
  uint32_t number_;

 public:
  std::vector<SpaceMap> skin;   // the pose of this picture
  bool can_be_read = true;
  mutable int bones_read = 0, skins_read = 0;
};

}  // namespace cod3::gloves::tests
