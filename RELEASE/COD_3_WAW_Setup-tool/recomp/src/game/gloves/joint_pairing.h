// Which bone of a game's finger is which joint of a worn finger.
//
// The two need not have the same joints: the multiplayer's hands have two bones a finger, other games' three. What
// they share is how far from the wrist a finger bends. So joints and bones are paired in order, as many as both
// have, in the way that puts them nearest to each other.
#pragma once

#include <vector>

namespace cod3::gloves {

struct JointPair {
  int joint = 0;   // which of the worn finger's joints
  int bone = 0;    // which of the game finger's bones
};

class JointPairing {
 public:
  // Both lists hold distances from the wrist along the finger, growing, the worn ones already at the game's size.
  static std::vector<JointPair> Closest(const std::vector<double>& joints, const std::vector<double>& bones);

 private:
  JointPairing(const std::vector<double>& joints, const std::vector<double>& bones) : joints_(joints), bones_(bones) {}
  void Try(size_t next_joint, size_t next_bone, size_t still_to_pair, double apart);

  const std::vector<double>& joints_;
  const std::vector<double>& bones_;
  std::vector<JointPair> trying_, best_;
  double best_apart_ = 0;   // the sum of the squared distances of the best pairing so far
};

}  // namespace cod3::gloves
