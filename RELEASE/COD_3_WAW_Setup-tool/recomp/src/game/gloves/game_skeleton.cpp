#include "game/gloves/game_skeleton.h"

#include <cmath>

namespace cod3::gloves {

GameSkeleton::GameSkeleton(const std::vector<GameBone>& bones) {
  bones_.resize(bones.size());
  for (size_t number = 0; number < bones.size(); ++number) {
    const GameBone& given = bones[number];
    if (given.parent < GameBone::kNoParent || given.parent >= int(number)) return;
    const double growth = given.from_model.Growth();
    if (!std::isfinite(growth) || std::fabs(growth) < Vec3::kShortest) return;
    const SpaceMap at_rest = given.from_model.Back();
    Bone& bone = bones_[number];
    bone.parent = given.parent;
    bone.place = at_rest.origin;
    bone.along = at_rest.x.Direction();
    if (!bone.place.IsFinite()) return;
    if (given.parent != GameBone::kNoParent) bones_[size_t(given.parent)].children.push_back(int(number));
  }
  usable_ = !bones.empty();
}

}  // namespace cod3::gloves
