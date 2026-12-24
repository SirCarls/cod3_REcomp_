#include "game/gloves/joint_pairing.h"

#include <algorithm>

namespace cod3::gloves {

std::vector<JointPair> JointPairing::Closest(const std::vector<double>& joints, const std::vector<double>& bones) {
  JointPairing pairing(joints, bones);
  pairing.Try(0, 0, std::min(joints.size(), bones.size()), 0.0);
  return pairing.best_;
}

// Tries every way to pair the joints and bones from the given ones on. Fingers are short: at most a few tries.
void JointPairing::Try(size_t next_joint, size_t next_bone, size_t still_to_pair, double apart) {
  if (still_to_pair == 0) {
    if (best_.empty() || apart < best_apart_) best_ = trying_, best_apart_ = apart;
    return;
  }
  for (size_t joint = next_joint; joint + still_to_pair <= joints_.size(); ++joint)
    for (size_t bone = next_bone; bone + still_to_pair <= bones_.size(); ++bone) {
      const double off = joints_[joint] - bones_[bone];
      trying_.push_back({int(joint), int(bone)});
      Try(joint + 1, bone + 1, still_to_pair - 1, apart + off * off);
      trying_.pop_back();
    }
}

}  // namespace cod3::gloves
