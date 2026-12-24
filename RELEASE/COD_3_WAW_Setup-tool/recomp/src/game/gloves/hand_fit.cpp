#include "game/gloves/hand_fit.h"

#include <algorithm>
#include <utility>

namespace cod3::gloves {

HandFit::HandFit(const WornArm& worn, const GameArm& game, const GameSkeleton& skeleton)
    : worn_(worn), game_(game), skeleton_(skeleton) {
  // The forearms say how large the two arms are; hands and fingers have shapes of their own.
  size_ = skeleton.Distance(game.forearm, game.hand) / (worn.wrist - worn.elbow).Length();
  ShareOutFingers();
  usable_ = LayPalm();
  if (usable_) MeasureMisfit();
}

// Each worn finger goes to the game's finger at the same place, counted from the thumb. Worn fingers that are left
// over share the game's last one: that is how the multiplayer's hands move the middle, ring and little finger.
void HandFit::ShareOutFingers() {
  std::vector<std::vector<const WornFinger*>> shared(game_.fingers.size());
  for (size_t number = 0; number < worn_.fingers.size(); ++number)
    shared[std::min(number, shared.size() - 1)].push_back(&worn_.fingers[number]);
  for (size_t number = 0; number < shared.size(); ++number)
    if (!shared[number].empty()) fingers_.push_back(MakeFinger(std::move(shared[number]), game_.fingers[number]));
  if (!worn_.thumb.joints.empty()) thumb_.push_back(MakeFinger({&worn_.thumb}, game_.thumb));
}

HandFit::Finger HandFit::MakeFinger(std::vector<const WornFinger*> worn, const std::vector<int>& bones) const {
  Finger finger;
  finger.worn = std::move(worn);
  finger.bones = &bones;
  int before = game_.hand;
  double down = 0;
  for (int bone : bones) {
    down += skeleton_.Distance(before, bone);
    finger.bones_down.push_back(down);
    before = bone;
  }
  size_t joints = ArmJoint::kJointsAFinger;
  for (const WornFinger* one : finger.worn) joints = std::min(joints, one->joints.size());
  std::vector<double> at_the_games_size;
  for (size_t joint = 0; joint < joints; ++joint) {
    double middle = 0;
    for (const WornFinger* one : finger.worn) middle += one->down[joint] / double(finger.worn.size());
    finger.joints_down.push_back(middle);
    at_the_games_size.push_back(middle * size_);
  }
  finger.pairs = JointPairing::Closest(at_the_games_size, finger.bones_down);
  finger.reach = finger.bones_down[size_t(finger.pairs.back().bone)] /
                 finger.joints_down[size_t(finger.pairs.back().joint)];
  return finger;
}

Vec3 HandFit::Finger::MiddleOf(int joint) const {
  Vec3 middle;
  for (const WornFinger* one : worn) middle = middle + one->places[size_t(joint)] * (1.0 / double(worn.size()));
  return middle;
}

// The palm, from the wrist to where the game's fingers bend first. Its length and its width are taken from there
// separately, because one game's hands are narrower than another's.
bool HandFit::LayPalm() {
  if (fingers_.size() < 2) return false;
  std::vector<Vec3> worn_knuckles, game_knuckles;
  for (const Finger& finger : fingers_) {
    worn_knuckles.push_back(finger.MiddleOf(0));
    game_knuckles.push_back(skeleton_.Place(finger.FirstBone()));
  }
  const Palm worn = Palm::Of(worn_.wrist, worn_knuckles), game = Palm::Of(skeleton_.Place(game_.hand), game_knuckles);
  if (!worn.IsUsable() || !game.IsUsable()) return false;

  // Where the game bends a finger first at its second joint, the worn finger is measured to its second joint, too, as
  // if it were stretched out: the game's fingers are straight at rest.
  double worn_length = 0, game_length = 0;
  for (size_t number = 0; number < fingers_.size(); ++number) {
    const Finger& finger = fingers_[number];
    worn_length += worn.Along(worn_knuckles[number]) + finger.joints_down[size_t(finger.pairs.front().joint)] -
                   finger.joints_down.front();
    game_length += game.Along(game_knuckles[number]);
  }
  const auto worn_side = [&](const Finger& finger) { return worn.Across(finger.MiddleOf(finger.pairs.front().joint)); };
  const double worn_width = worn_side(fingers_.back()) - worn_side(fingers_.front());
  const double game_width = game.Across(game_knuckles.back()) - game.Across(game_knuckles.front());
  if (worn_length < Vec3::kShortest || game_length < Vec3::kShortest || worn_width < Vec3::kShortest ||
      game_width < Vec3::kShortest)
    return false;
  const double length = game_length / worn_length, width = game_width / worn_width;

  const auto laid_down = [&](Vec3 v) {
    return game.axes.x * (v.Dot(worn.axes.x) * length) + game.axes.y * (v.Dot(worn.axes.y) * width) +
           game.axes.z * (v.Dot(worn.axes.z) * size_);
  };
  palm_map_ = {laid_down({1, 0, 0}), laid_down({0, 1, 0}), laid_down({0, 0, 1}), {}};
  palm_map_.origin = game.wrist - palm_map_.Direction(worn.wrist);
  palm_turn_ = Turn::BetweenFrames(worn.axes, game.axes);
  hand_ = game.axes;
  thickness_ = size_;
  return true;
}

void HandFit::MeasureMisfit() {
  misfit_ = 0;
  for (const std::vector<Finger>* fingers : {&fingers_, &thumb_})
    for (const Finger& finger : *fingers)
      for (const JointPair& pair : finger.pairs) {
        const Vec3 bone = skeleton_.Place((*finger.bones)[size_t(pair.bone)]);
        const Vec3 off = palm_map_.Place(finger.MiddleOf(pair.joint)) - bone;
        misfit_ += off.Dot(off);
      }
}

int HandFit::BoneFor(const Finger& finger, int joint) const {
  int bone = game_.hand;
  for (const JointPair& pair : finger.pairs)
    if (pair.joint <= joint) bone = (*finger.bones)[size_t(pair.bone)];
  return bone;
}

// Where the finger's joints lie once it is laid on the game's: a paired joint on its bone, one before the first pair
// in the palm, one between two pairs between them, and one past the last pair straight on.
std::vector<Vec3> HandFit::PlacesAtRest(const Finger& finger, const WornFinger& worn) const {
  // A finger that shares the game's with others keeps its own length and its place beside them: across the hand at
  // every joint, because fingers spread, but ahead of them and above them only as its knuckle lies.
  const auto from_the_middle = [&](size_t joint) {
    return palm_map_.Direction(worn.places[joint] - finger.MiddleOf(int(joint)));
  };
  const Vec3 knuckle = from_the_middle(0);
  std::vector<Vec3> places(worn.places.size());
  places.front() = palm_map_.Place(worn.places.front());
  for (const JointPair& pair : finger.pairs) {
    const size_t joint = size_t(pair.joint);
    const int bone = (*finger.bones)[size_t(pair.bone)];
    const double longer = (worn.down[joint] - worn.down[0]) - (finger.joints_down[joint] - finger.joints_down[0]);
    const double beside = from_the_middle(joint).Dot(hand_.y), above = knuckle.Dot(hand_.z);
    const double ahead = knuckle.Dot(hand_.x) + longer * finger.reach;
    places[joint] = skeleton_.Place(bone) + hand_.y * beside + hand_.z * above + skeleton_.Along(bone) * ahead;
  }
  const auto between = [&](size_t joint, size_t one, size_t other) {
    const double part = (worn.down[joint] - worn.down[one]) / (worn.down[other] - worn.down[one]);
    return places[one] + (places[other] - places[one]) * part;
  };
  size_t known = 0;   // the last joint before this one whose place is known
  for (const JointPair& pair : finger.pairs) {
    for (size_t joint = known + 1; joint < size_t(pair.joint); ++joint)
      places[joint] = between(joint, known, size_t(pair.joint));
    known = size_t(pair.joint);
  }
  const Vec3 onwards = skeleton_.Along((*finger.bones)[size_t(finger.pairs.back().bone)]);
  for (size_t joint = known + 1; joint < places.size(); ++joint)
    places[joint] = places[known] + onwards * ((worn.down[joint] - worn.down[known]) * finger.reach);
  return places;
}

void HandFit::AddFinger(const Finger& finger, const WornFinger& worn, JointDrivers* drivers) const {
  const std::vector<Vec3> places = PlacesAtRest(finger, worn);
  const Vec3 to_the_tip = skeleton_.Along((*finger.bones)[size_t(finger.pairs.back().bone)]);
  Turn turn = palm_turn_;
  for (size_t joint = 0; joint < places.size(); ++joint) {
    // The piece from this joint to the next, or to the finger's tip.
    const bool is_last = joint + 1 == places.size();
    const Vec3 worn_piece = is_last ? worn.tip_direction : worn.places[joint + 1] - worn.places[joint];
    const Vec3 game_piece = is_last ? to_the_tip * finger.reach : places[joint + 1] - places[joint];
    const Vec3 direction = worn_piece.Direction();
    if (game_piece.Length() > Vec3::kShortest) turn = turn.Then(Turn::Between(turn(direction), game_piece.Direction()));
    const double length = game_piece.Length() / worn_piece.Length();
    (*drivers)[size_t(worn.joints[joint])] = JointDriver{
        BoneFor(finger, int(joint)),
        JointDriver::LayPiece(worn.places[joint], direction, places[joint], turn, length, thickness_)};
  }
}

void HandFit::AddDrivers(JointDrivers* drivers) const {
  (*drivers)[size_t(worn_.side * ArmJoint::kASide + ArmJoint::kWrist)] = JointDriver{game_.hand, palm_map_};
  for (const std::vector<Finger>* fingers : {&fingers_, &thumb_})
    for (const Finger& finger : *fingers)
      for (const WornFinger* worn : finger.worn) AddFinger(finger, *worn, drivers);
}

}  // namespace cod3::gloves
