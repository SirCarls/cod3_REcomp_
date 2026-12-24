// Lays one hand of the worn arms on one hand of the game's skeleton at rest.
//
// The two hands differ in size, in the shape of the palm, in how far the fingers are curled at rest and even in how
// many fingers and joints they have. So the hand is laid down piece by piece: the palm by its length and its width,
// then each finger bone by bone, every joint on the game's bone that bends there. After that the game's own
// animation moves the pieces, and the worn fingers bend where the game's fingers bend.
#pragma once

#include <vector>

#include "game/gloves/game_arm_finder.h"
#include "game/gloves/game_skeleton.h"
#include "game/gloves/joint_driver.h"
#include "game/gloves/joint_pairing.h"
#include "game/gloves/palm.h"
#include "game/gloves/turn.h"
#include "game/gloves/worn_arm.h"

namespace cod3::gloves {

class HandFit {
 public:
  // All three must outlive this object.
  HandFit(const WornArm& worn, const GameArm& game, const GameSkeleton& skeleton);

  bool usable() const { return usable_; }
  // How badly the hand lies there, in square units: far worse for a left hand on a right one.
  double misfit() const { return misfit_; }
  // How many of the game's units one unit of the worn arms is.
  double size() const { return size_; }
  // How the palm was turned to lie down; the forearm goes on from there.
  const Turn& palm_turn() const { return palm_turn_; }
  // Adds the wrist's driver and one for each joint of the fingers.
  void AddDrivers(JointDrivers* drivers) const;

 private:
  // One finger of the game with the worn fingers it moves: one, or several where the game's hand has fewer fingers.
  struct Finger {
    std::vector<const WornFinger*> worn;
    const std::vector<int>* bones = nullptr;
    std::vector<double> bones_down;    // how far each bone lies from the hand, along the finger
    std::vector<double> joints_down;   // the same for the worn joints, the middle of the worn fingers
    std::vector<JointPair> pairs;      // in order, at least one
    double reach = 1;                  // the game's finger against the worn one, down to the last pair

    int FirstBone() const { return (*bones)[size_t(pairs.front().bone)]; }
    Vec3 MiddleOf(int joint) const;    // of the worn fingers' joints with this place in the finger
  };

  void ShareOutFingers();
  Finger MakeFinger(std::vector<const WornFinger*> worn, const std::vector<int>& bones) const;
  bool LayPalm();
  void MeasureMisfit();
  std::vector<Vec3> PlacesAtRest(const Finger& finger, const WornFinger& worn) const;
  void AddFinger(const Finger& finger, const WornFinger& worn, JointDrivers* drivers) const;
  // The bone that moves this joint: that of the last pair up to it, or the hand before the first.
  int BoneFor(const Finger& finger, int joint) const;

  const WornArm& worn_;
  const GameArm& game_;
  const GameSkeleton& skeleton_;
  double size_ = 1;
  std::vector<Finger> fingers_;   // the one next to the thumb first
  std::vector<Finger> thumb_;     // one, or none when the worn hand has no thumb that bends
  double thickness_ = 1;          // of the fingers
  Turn palm_turn_;
  SpaceMap palm_map_;
  Turn::Frame hand_;              // how the game's hand lies at rest (Palm::axes)
  double misfit_ = 0;
  bool usable_ = false;
};

}  // namespace cod3::gloves
