#include "game/gloves/arms_rig.h"

#include <array>

#include "game/gloves/worn_arm.h"

namespace cod3::gloves {

bool ArmsRig::Fit(const ArmsModel& arms, const GameSkeleton& skeleton, ArmsRig* rig, std::string* why) {
  *rig = ArmsRig();
  if (!skeleton.usable()) return *why = "the game's arms have no usable skeleton", false;
  std::array<GameArm, 2> game;
  if (!GameArmFinder(skeleton).Find(&game, why)) return false;
  std::array<WornArm, 2> worn;
  for (int side = 0; side < 2; ++side)
    if (!WornArm::Read(arms, side, &worn[size_t(side)]))
      return *why = side == 0 ? "the left arm lacks joints" : "the right arm lacks joints", false;

  // Which of the game's hands is the left one is told by laying both worn hands down both ways.
  const HandFit left_on_first(worn[0], game[0], skeleton), right_on_second(worn[1], game[1], skeleton);
  const HandFit left_on_second(worn[0], game[1], skeleton), right_on_first(worn[1], game[0], skeleton);
  if (!left_on_first.usable() || !right_on_second.usable() || !left_on_second.usable() || !right_on_first.usable())
    return *why = "a hand can't be laid on the game's", false;
  const bool first_is_left =
      left_on_first.misfit() + right_on_second.misfit() <= left_on_second.misfit() + right_on_first.misfit();
  rig->AddArm(worn[0], game[first_is_left ? 0 : 1], skeleton, first_is_left ? left_on_first : left_on_second);
  rig->AddArm(worn[1], game[first_is_left ? 1 : 0], skeleton, first_is_left ? right_on_second : right_on_first);
  return true;
}

void ArmsRig::AddArm(const WornArm& worn, const GameArm& game, const GameSkeleton& skeleton, const HandFit& hand) {
  hand.AddDrivers(&joints_);

  // The forearm goes on from the wrist and the upper arm from the elbow, each turned no more than it has to be, so the
  // skin isn't wrung where two pieces meet.
  const int first = worn.side * ArmJoint::kASide;
  const Vec3 forearm = (worn.wrist - worn.elbow).Direction(), upper_arm = (worn.elbow - worn.shoulder).Direction();
  const Vec3 elbow = skeleton.Place(game.forearm), wrist = skeleton.Place(game.hand);
  const Vec3 shoulder = skeleton.Place(game.upper_arm);
  const Turn forearm_turn =
      hand.palm_turn().Then(Turn::Between(hand.palm_turn()(forearm), (wrist - elbow).Direction()));
  joints_[size_t(first + ArmJoint::kElbow)] = JointDriver{
      game.forearm, JointDriver::LayPiece(worn.elbow, forearm, elbow, forearm_turn, hand.size(), hand.size())};
  const Turn upper_turn = forearm_turn.Then(Turn::Between(forearm_turn(upper_arm), (elbow - shoulder).Direction()));
  const double upper_length = (elbow - shoulder).Length() / (worn.elbow - worn.shoulder).Length();
  joints_[size_t(first + ArmJoint::kShoulder)] = JointDriver{
      game.upper_arm, JointDriver::LayPiece(worn.shoulder, upper_arm, shoulder, upper_turn, upper_length, hand.size())};

  AddTwists(worn.side, game, skeleton);
}

// A twist bone stands for the piece of the forearm from itself to the next one, so it moves the middle of that piece
// alone and shares the skin on either side with its neighbours. (The game's own arms are weighted that way: measured
// on its own forearm in play, this rule comes three times nearer to them than taking each bone's own place.)
void ArmsRig::AddTwists(int side, const GameArm& game, const GameSkeleton& skeleton) {
  const Vec3 elbow = skeleton.Place(game.forearm);
  const double length = skeleton.Distance(game.forearm, game.hand);
  const std::vector<int>& bones = game.forearm_twists;
  const auto starts_at = [&](size_t number) {
    return number < bones.size() ? (skeleton.Place(bones[number]) - elbow).Length() / length : 1.0;
  };
  for (size_t number = 0; number < bones.size(); ++number)
    twists_[size_t(side)].push_back({bones[number], (starts_at(number) + starts_at(number + 1)) / 2});
}

}  // namespace cod3::gloves
