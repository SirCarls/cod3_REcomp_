// The skeleton that moves the game's own arms, at rest.
#pragma once

#include <vector>

#include "game/gloves/space_map.h"
#include "game/gloves/vec3.h"

namespace cod3::gloves {

// One bone as the game holds it.
struct GameBone {
  static constexpr int kNoParent = -1;
  int parent = kNoParent;   // its number is always lower than the bone's own
  SpaceMap from_model;      // from the model's space at rest into the bone's own (its inverse bind pose)
};

class GameSkeleton {
 public:
  // Bones that make no sense (a parent that is not there, a pose that flattens space) leave the skeleton not usable.
  explicit GameSkeleton(const std::vector<GameBone>& bones);

  bool usable() const { return usable_; }
  int size() const { return int(bones_.size()); }
  int Parent(int bone) const { return bones_[size_t(bone)].parent; }
  const std::vector<int>& Children(int bone) const { return bones_[size_t(bone)].children; }
  // Where the bone starts, in the model's space.
  Vec3 Place(int bone) const { return bones_[size_t(bone)].place; }
  // Which way the bone points: along its own x axis, towards the next joint or, for a finger's last bone, its tip.
  Vec3 Along(int bone) const { return bones_[size_t(bone)].along; }
  double Distance(int one, int other) const { return (Place(one) - Place(other)).Length(); }

 private:
  struct Bone {
    int parent = GameBone::kNoParent;
    std::vector<int> children;
    Vec3 place, along;
  };
  std::vector<Bone> bones_;
  bool usable_ = false;
};

}  // namespace cod3::gloves
