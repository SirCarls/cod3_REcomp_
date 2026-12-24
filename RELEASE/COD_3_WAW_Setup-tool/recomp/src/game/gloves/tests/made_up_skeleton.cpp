#include "made_up_skeleton.h"

#include <cmath>

namespace cod3::gloves::tests {

MadeUpSkeleton::MadeUpSkeleton(const SkeletonShape& shape) : whole_turned_(shape.turned) {
  const int root = Add(GameBone::kNoParent, {-30, 0, -20}, {-30, 0, 0});
  const int chest = Add(root, {-30, 0, 0}, {-20, 0, 0});
  Add(Add(chest, {-28, 0, 6}, {-28, 0, 9}), {-28, 0, 9}, {-28, 0, 12});   // a neck and a head
  for (int side : {shape.right_arm_first ? 1 : 0, shape.right_arm_first ? 0 : 1}) AddArm(side, chest, shape);
}

// A bone whose x axis points at `points_to`.
int MadeUpSkeleton::Add(int parent, Vec3 place, Vec3 points_to) {
  const Vec3 at = Moved(place), x = (Moved(points_to) - at).Direction();
  const Vec3 other = std::fabs(x.z) < 0.9 ? Vec3{0, 0, 1} : Vec3{0, 1, 0};
  const Vec3 y = other.Cross(x).Direction();
  bones_.push_back({parent, SpaceMap{x, y, x.Cross(y), at}.Back()});
  places_.push_back(at);
  return int(bones_.size()) - 1;
}

void MadeUpSkeleton::AddArm(int side, int parent, const SkeletonShape& shape) {
  const MadeUpHand::Arm lay = shape.hand.Build(side);
  Arm& arm = arms_[side];
  const int collar = Add(parent, lay.shoulder - Vec3{3, 0, 0} * shape.hand.size, lay.shoulder);
  arm.upper_arm = Add(collar, lay.shoulder, lay.elbow);
  arm.forearm = Add(arm.upper_arm, lay.elbow, lay.wrist);
  arm.hand = Add(arm.forearm, lay.wrist, lay.fingers[2][0]);
  const auto add_finger = [&](const std::array<Vec3, 4>& places, size_t first_joint) {
    std::vector<int> bones;
    for (size_t joint = first_joint; joint < 3; ++joint)
      bones.push_back(Add(bones.empty() ? arm.hand : bones.back(), places[joint], places[joint + 1]));
    return bones;
  };
  arm.thumb = add_finger(lay.fingers[0], 0);
  if (shape.few_fingers) {
    arm.fingers.push_back(add_finger(lay.fingers[1], 1));
    std::array<Vec3, 4> middle{};
    for (size_t joint = 0; joint < 4; ++joint)
      for (size_t finger = 2; finger <= 4; ++finger) middle[joint] = middle[joint] + lay.fingers[finger][joint] * (1.0 / 3);
    arm.fingers.push_back(add_finger(middle, 1));
  } else {
    for (size_t finger = 1; finger <= 4; ++finger) arm.fingers.push_back(add_finger(lay.fingers[finger], 0));
  }
  Add(arm.hand, lay.wrist + Vec3{2, 0, -1} * shape.hand.size, lay.wrist + Vec3{5, 0, -1} * shape.hand.size);   // what it holds
  int before = arm.upper_arm;
  for (int part = 0; shape.twist_bones && part < 3; ++part) {
    const Vec3 forearm = lay.wrist - lay.elbow;
    before = Add(before, lay.elbow + forearm * (part / 3.0), lay.wrist);
    arm.twists.push_back(before);
  }
}

SpaceMap MadeUpSkeleton::TurnAbout(Vec3 place, Vec3 axis, double degrees) {
  SpaceMap turn{MadeUpHand::Turned({1, 0, 0}, axis, degrees), MadeUpHand::Turned({0, 1, 0}, axis, degrees),
                MadeUpHand::Turned({0, 0, 1}, axis, degrees), {}};
  turn.origin = place - turn.Direction(place);
  return turn;
}

std::vector<SpaceMap> MadeUpSkeleton::Pose(const std::vector<int>& turned, Vec3 axis, double degrees) const {
  std::vector<SpaceMap> skin(bones_.size());
  for (size_t bone = 0; bone < bones_.size(); ++bone) {
    SpaceMap own;
    for (int number : turned)
      if (number == int(bone)) own = TurnAbout(places_[bone], axis, degrees);
    skin[bone] = bones_[bone].parent == GameBone::kNoParent ? own : own.Then(skin[size_t(bones_[bone].parent)]);
  }
  return skin;
}

}  // namespace cod3::gloves::tests
