#include "game/gloves/arms_mover.h"

#include <algorithm>
#include <utility>

namespace cod3::gloves {

ArmsMover::ArmsMover(std::shared_ptr<const ArmsModel> arms, const ArmsRig& rig) : arms_(std::move(arms)) {
  // Drivers 0 to 35 are the joints'; one that no corner needs costs nothing.
  for (const auto& driver : rig.joints()) drivers_.push_back(driver.value_or(JointDriver()));
  for (int side = 0; side < 2; ++side)
    for (const TwistDriver& twist : rig.twists(side)) {
      JointDriver driver = drivers_[size_t(side * ArmJoint::kASide + ArmJoint::kElbow)];
      driver.bone = twist.bone;
      drivers_.push_back(driver);
    }
  for (const ArmsSurface& surface : arms_->surfaces)
    for (const ArmsCorner& corner : surface.corners) {
      Corner kept;
      std::copy_n(corner.place, 3, kept.place);
      std::copy_n(corner.normal, 3, kept.normal);
      std::copy_n(corner.uv, 2, kept.uv);
      kept.first_pull = uint32_t(pulls_.size());
      AddPulls(corner, rig);
      kept.pulls = uint32_t(pulls_.size()) - kept.first_pull;
      corners_.push_back(kept);
    }
}

void ArmsMover::AddPulls(const ArmsCorner& corner, const ArmsRig& rig) {
  for (uint32_t k = 0; k < ArmsLimits::kMostJointsACorner; ++k) {
    if (corner.shares[k] <= 0) continue;
    const int joint = corner.joints[k], side = joint / ArmJoint::kASide;
    if (joint % ArmJoint::kASide == ArmJoint::kElbow && !rig.twists(side).empty())
      AddForearmPulls(corner, side, corner.shares[k], rig);
    else
      pulls_.push_back({uint32_t(joint), corner.shares[k]});
  }
}

// The forearm's skin turns with the hand a little more the nearer it is to the wrist. The game's skeleton has a few
// bones for that; a corner between two of them follows both, each by how near it is.
void ArmsMover::AddForearmPulls(const ArmsCorner& corner, int side, float share, const ArmsRig& rig) {
  const std::vector<TwistDriver>& twists = rig.twists(side);
  const uint32_t first_driver = uint32_t(ArmJoint::kCount) + (side == 0 ? 0u : uint32_t(rig.twists(0).size()));
  const Vec3 elbow = *arms_->joints[size_t(side * ArmJoint::kASide + ArmJoint::kElbow)];
  const Vec3 wrist = *arms_->joints[size_t(side * ArmJoint::kASide + ArmJoint::kWrist)];
  const Vec3 forearm = wrist - elbow;
  const Vec3 place{corner.place[0], corner.place[1], corner.place[2]};
  const double at = (place - elbow).Dot(forearm) / forearm.Dot(forearm);
  size_t next = 0;   // the first twist bone farther down than the corner
  while (next < twists.size() && twists[next].at <= at) ++next;
  if (next == 0 || next == twists.size()) {
    pulls_.push_back({first_driver + uint32_t(next == 0 ? 0 : next - 1), share});
    return;
  }
  const float nearer_the_wrist = float((at - twists[next - 1].at) / (twists[next].at - twists[next - 1].at));
  pulls_.push_back({first_driver + uint32_t(next - 1), share * (1.0f - nearer_the_wrist)});
  pulls_.push_back({first_driver + uint32_t(next), share * nearer_the_wrist});
}

ArmsMover::Carry ArmsMover::CarryOf(const SpaceMap& place) {
  Carry carry;
  const auto put = [](Vec3 from, float to[3]) { to[0] = float(from.x), to[1] = float(from.y), to[2] = float(from.z); };
  put(place.x, carry.place[0]), put(place.y, carry.place[1]), put(place.z, carry.place[2]);
  put(place.origin, carry.place[3]);
  const SpaceMap normals = place.ForNormals();
  put(normals.x, carry.normal[0]), put(normals.y, carry.normal[1]), put(normals.z, carry.normal[2]);
  return carry;
}

bool ArmsMover::Move(const std::vector<SpaceMap>& skin, std::vector<DrawnCorner>* corners) const {
  std::vector<Carry> carries;
  carries.reserve(drivers_.size());
  for (const JointDriver& driver : drivers_) {
    if (driver.bone < 0 || size_t(driver.bone) >= skin.size()) return false;
    const SpaceMap now = driver.onto_rest.Then(skin[size_t(driver.bone)]);
    if (!now.IsFinite()) return false;
    carries.push_back(CarryOf(now));
  }
  corners->resize(corners_.size());
  for (size_t number = 0; number < corners_.size(); ++number) {
    const Corner& corner = corners_[number];
    const float *p = corner.place, *n = corner.normal;
    float place[3] = {}, normal[3] = {};
    for (uint32_t k = 0; k < corner.pulls; ++k) {
      const Pull& pull = pulls_[corner.first_pull + k];
      const Carry& carry = carries[pull.driver];
      for (int c = 0; c < 3; ++c) {
        place[c] += pull.share * (p[0] * carry.place[0][c] + p[1] * carry.place[1][c] + p[2] * carry.place[2][c] +
                                  carry.place[3][c]);
        normal[c] += pull.share * (n[0] * carry.normal[0][c] + n[1] * carry.normal[1][c] + n[2] * carry.normal[2][c]);
      }
    }
    DrawnCorner& drawn = (*corners)[number];
    std::copy_n(place, 3, drawn.place);
    std::copy_n(corner.uv, 2, drawn.uv);
    std::copy_n(normal, 3, drawn.normal);
  }
  return true;
}

}  // namespace cod3::gloves
