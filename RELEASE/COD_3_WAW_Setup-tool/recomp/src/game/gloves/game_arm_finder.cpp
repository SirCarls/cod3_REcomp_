#include "game/gloves/game_arm_finder.h"

#include <algorithm>
#include <utility>

namespace cod3::gloves {

bool GameArmFinder::Find(std::array<GameArm, 2>* arms, std::string* why) const {
  size_t found = 0;
  for (int bone = 0; bone < skeleton_.size(); ++bone) {
    std::vector<std::vector<int>> fingers;
    for (int child : skeleton_.Children(bone))
      if (std::vector<int> chain = ChainFrom(child); !chain.empty()) fingers.push_back(std::move(chain));
    GameArm arm;
    if (fingers.size() < kFewestFingers || fingers.size() > kMostFingers || !FindArm(bone, std::move(fingers), &arm))
      continue;
    if (found < arms->size()) (*arms)[found] = std::move(arm);
    ++found;
  }
  if (found != arms->size()) *why = "the game's arms have " + std::to_string(found) + " hands";
  return found == arms->size();
}

// The bones from this one outwards when they are a finger: a few of them, and no branch. Else none.
std::vector<int> GameArmFinder::ChainFrom(int bone) const {
  std::vector<int> chain{bone};
  while (skeleton_.Children(chain.back()).size() == 1 && chain.size() <= kMostBonesAFinger)
    chain.push_back(skeleton_.Children(chain.back()).front());
  const bool is_a_finger = skeleton_.Children(chain.back()).empty() && chain.size() >= kFewestBonesAFinger &&
                           chain.size() <= kMostBonesAFinger;
  return is_a_finger ? chain : std::vector<int>();
}

bool GameArmFinder::FindArm(int hand, std::vector<std::vector<int>> fingers, GameArm* arm) const {
  arm->hand = hand;
  arm->forearm = skeleton_.Parent(hand);
  if (arm->forearm == GameBone::kNoParent) return false;
  arm->upper_arm = skeleton_.Parent(arm->forearm);
  if (arm->upper_arm == GameBone::kNoParent) return false;
  if (skeleton_.Distance(arm->upper_arm, arm->forearm) < Vec3::kShortest ||
      skeleton_.Distance(arm->forearm, hand) < Vec3::kShortest)
    return false;

  // The thumb starts nearest the wrist, and its last bone lies nearest the finger next to it.
  std::sort(fingers.begin(), fingers.end(), [&](const std::vector<int>& one, const std::vector<int>& other) {
    return skeleton_.Distance(hand, one.front()) < skeleton_.Distance(hand, other.front());
  });
  arm->thumb = fingers.front();
  arm->fingers.assign(fingers.begin() + 1, fingers.end());
  const int thumb_end = arm->thumb.back();
  std::sort(arm->fingers.begin(), arm->fingers.end(), [&](const std::vector<int>& one, const std::vector<int>& other) {
    return skeleton_.Distance(thumb_end, one.front()) < skeleton_.Distance(thumb_end, other.front());
  });
  arm->forearm_twists = ForearmTwists(*arm);
  return true;
}

std::vector<int> GameArmFinder::ForearmTwists(const GameArm& arm) const {
  const Vec3 elbow = skeleton_.Place(arm.forearm), wrist = skeleton_.Place(arm.hand);
  const double length = (wrist - elbow).Length();
  const Vec3 along = (wrist - elbow).Direction();
  const auto distance_down = [&](int bone) { return (skeleton_.Place(bone) - elbow).Dot(along); };
  const auto is_twist = [&](int bone) {
    const double down = distance_down(bone), off = (skeleton_.Place(bone) - elbow).Without(along).Length();
    return off < kOnTheLine * length && down > -kOnTheLine * length && down < (1.0 - kOnTheLine) * length;
  };
  std::vector<int> twists;
  std::vector<int> to_look_at{arm.upper_arm, arm.forearm};   // their other children, and those bones' children
  while (!to_look_at.empty()) {
    const int bone = to_look_at.back();
    to_look_at.pop_back();
    for (int child : skeleton_.Children(bone))
      if (child != arm.forearm && child != arm.hand && is_twist(child))
        twists.push_back(child), to_look_at.push_back(child);
  }
  const auto nearer_the_elbow = [&](int one, int other) { return distance_down(one) < distance_down(other); };
  std::sort(twists.begin(), twists.end(), nearer_the_elbow);
  return twists;
}

}  // namespace cod3::gloves
