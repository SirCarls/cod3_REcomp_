#include "game/gloves/worn_arm.h"

#include <utility>

namespace cod3::gloves {

bool WornArm::Read(const ArmsModel& arms, int side, WornArm* arm) {
  const int first = side * ArmJoint::kASide;
  const auto& shoulder = arms.joints[size_t(first + ArmJoint::kShoulder)];
  const auto& elbow = arms.joints[size_t(first + ArmJoint::kElbow)];
  const auto& wrist = arms.joints[size_t(first + ArmJoint::kWrist)];
  if (!shoulder || !elbow || !wrist) return false;
  arm->side = side;
  arm->shoulder = *shoulder, arm->elbow = *elbow, arm->wrist = *wrist;
  arm->thumb = ReadFinger(arms, side, 0, *wrist);
  arm->fingers.clear();
  for (int finger = 1; finger < ArmJoint::kFingers; ++finger)
    if (WornFinger read = ReadFinger(arms, side, finger, *wrist); !read.joints.empty())
      arm->fingers.push_back(std::move(read));
  constexpr size_t kFewestFingers = 2;   // besides the thumb: fewer don't say how the palm lies
  return arm->fingers.size() >= kFewestFingers && (*elbow - *shoulder).Length() > Vec3::kShortest &&
         (*wrist - *elbow).Length() > Vec3::kShortest;
}

WornFinger WornArm::ReadFinger(const ArmsModel& arms, int side, int finger, Vec3 wrist) {
  WornFinger read;
  Vec3 before = wrist;
  double down = 0;
  for (int number = 0; number < ArmJoint::kJointsAFinger; ++number) {
    const int joint = ArmJoint::OfFinger(side, finger, number);
    const auto& place = arms.joints[size_t(joint)];
    if (!place || (*place - before).Length() < Vec3::kShortest) continue;
    down += (*place - before).Length();
    read.joints.push_back(joint), read.places.push_back(*place), read.down.push_back(down);
    before = *place;
  }
  if (!read.joints.empty()) {
    const Vec3 last_bone = (read.places.back() - (read.places.size() > 1 ? read.places.end()[-2] : wrist)).Direction();
    read.tip_direction = TipDirection(arms, read.joints.back(), read.places.back(), last_bone);
  }
  return read;
}

// An arms file has no joint at a finger's tip. The corners that only the last joint moves are the finger's end, so
// their middle lies between that joint and the tip.
Vec3 WornArm::TipDirection(const ArmsModel& arms, int last_joint, Vec3 place, Vec3 otherwise) {
  constexpr float kOnlyThisJoint = 0.9f;
  Vec3 sum;
  double corners = 0;
  for (const ArmsSurface& surface : arms.surfaces)
    for (const ArmsCorner& corner : surface.corners)
      for (size_t k = 0; k < ArmsLimits::kMostJointsACorner; ++k)
        if (corner.joints[k] == last_joint && corner.shares[k] > kOnlyThisJoint) {
          sum = sum + Vec3{corner.place[0], corner.place[1], corner.place[2]};
          ++corners;
        }
  const Vec3 direction = corners > 0 ? (sum * (1.0 / corners) - place).Direction() : Vec3();
  return direction.Length() > 0.5 ? direction : otherwise;   // (a direction is one long, or nothing)
}

}  // namespace cod3::gloves
