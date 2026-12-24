// Finds the two arms in the skeleton of the game's own arms.
//
// The game's bones carry no names, and the campaign's arms, the multiplayer's and other models' number them
// differently. So the arms are found by their shape: a hand is a bone with fingers on it, a finger is a chain of
// bones with no branch, and above a hand come the forearm and the upper arm.
#pragma once

#include <array>
#include <string>
#include <vector>

#include "game/gloves/game_skeleton.h"

namespace cod3::gloves {

struct GameArm {
  int upper_arm = 0, forearm = 0, hand = 0;
  std::vector<int> thumb;                  // its bones from the hand outwards
  std::vector<std::vector<int>> fingers;   // the others the same way, the one next to the thumb first
  // Bones that lie on the line from the elbow to the wrist and spread the hand's twist along the forearm, the one
  // nearest the elbow first. Empty: the forearm is one piece.
  std::vector<int> forearm_twists;
};

class GameArmFinder {
 public:
  explicit GameArmFinder(const GameSkeleton& skeleton) : skeleton_(skeleton) {}

  // The skeleton's two arms, in no set order (which one is the left is not known here). False and why not when the
  // skeleton doesn't have exactly two.
  bool Find(std::array<GameArm, 2>* arms, std::string* why) const;

 private:
  static constexpr size_t kFewestFingers = 3;        // the multiplayer's hands move a thumb and two fingers
  static constexpr size_t kMostFingers = 5;
  static constexpr size_t kFewestBonesAFinger = 2;   // a single bone on a hand holds something, it is no finger
  static constexpr size_t kMostBonesAFinger = 4;     // three joints and the tip
  static constexpr double kOnTheLine = 0.02;         // of the forearm's length: how far off it a twist bone may lie

  std::vector<int> ChainFrom(int bone) const;
  bool FindArm(int hand, std::vector<std::vector<int>> fingers, GameArm* arm) const;
  std::vector<int> ForearmTwists(const GameArm& arm) const;

  const GameSkeleton& skeleton_;
};

}  // namespace cod3::gloves
