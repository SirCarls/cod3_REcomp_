// Worn arms on the game's skeleton: every joint on the bone that bends there, at rest and in any pose.
#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <string>
#include <vector>

#include "game/gloves/arms_mover.h"
#include "game/gloves/arms_rig.h"
#include "made_up_arms.h"
#include "made_up_skeleton.h"
#include "test_kit.h"

namespace cod3::gloves::tests {
namespace {

// A made-up pair on a made-up skeleton, and where its corners go.
class WornOn {
 public:
  WornOn(ArmsModel arms, const SkeletonShape& shape) : skeleton(shape) {
    worn = std::make_shared<const ArmsModel>(std::move(arms));
    fits = ArmsRig::Fit(*worn, GameSkeleton(skeleton.bones()), &rig, &why);
    if (fits) mover = std::make_unique<ArmsMover>(worn, rig);
  }
  WornOn(const MadeUpHand& hand, const SkeletonShape& shape) : WornOn(MadeUpArms::Of(hand), shape) {}

  std::vector<DrawnCorner> Moved(const std::vector<SpaceMap>& skin) const {
    std::vector<DrawnCorner> corners;
    return mover && mover->Move(skin, &corners) ? corners : std::vector<DrawnCorner>();
  }
  std::vector<DrawnCorner> AtRest() const { return Moved(skeleton.Pose({}, {1, 0, 0}, 0)); }

  MadeUpSkeleton skeleton;
  std::shared_ptr<const ArmsModel> worn;
  ArmsRig rig;
  std::unique_ptr<ArmsMover> mover;
  bool fits = false;
  std::string why;
};

Vec3 PlaceOf(const DrawnCorner& corner) { return {corner.place[0], corner.place[1], corner.place[2]}; }
Vec3 NormalOf(const DrawnCorner& corner) { return {corner.normal[0], corner.normal[1], corner.normal[2]}; }
Vec3 PlaceOf(const ArmsCorner& corner) { return {corner.place[0], corner.place[1], corner.place[2]}; }
Vec3 NormalOf(const ArmsCorner& corner) { return {corner.normal[0], corner.normal[1], corner.normal[2]}; }

// Arms that are nothing but one corner at each joint, which hangs on it.
ArmsModel JointsOnly(const MadeUpHand& hand) {
  ArmsModel arms = MadeUpArms::Of(hand);
  std::vector<ArmsCorner>& corners = arms.surfaces[0].corners;
  corners.clear();
  for (int joint = 0; joint < ArmJoint::kCount; ++joint) {
    const Vec3 place = *arms.joints[size_t(joint)];
    corners.push_back({{float(place.x), float(place.y), float(place.z)}, {0, 0, 1}, {0, 0}, {uint8_t(joint), 0, 0, 0}, {1, 0, 0, 0}});
  }
  return arms;
}

// The bone of the skeleton that bends where this finger joint bends.
int BoneOf(const MadeUpSkeleton& skeleton, int side, int finger, int joint) {
  const MadeUpSkeleton::Arm& arm = skeleton.arm(side);
  return finger == 0 ? arm.thumb[size_t(joint)] : arm.fingers[size_t(finger) - 1][size_t(joint)];
}

}  // namespace

TEST_CASE(arms_like_the_games_own_stay_as_they_are) {
  for (bool twist_bones : {false, true}) {
    SkeletonShape shape;
    shape.twist_bones = twist_bones;
    const WornOn arms(MadeUpHand{}, shape);
    CHECK(run, arms.fits && arms.why.empty());
    const std::vector<DrawnCorner> corners = arms.AtRest();
    const std::vector<ArmsCorner>& worn = arms.worn->surfaces[0].corners;
    CHECK(run, corners.size() == worn.size());
    for (size_t k = 0; k < corners.size(); ++k) {
      CHECK(run, (PlaceOf(corners[k]) - PlaceOf(worn[k])).Length() < 1e-4);
      CHECK(run, (NormalOf(corners[k]) - NormalOf(worn[k])).Length() < 1e-5);
      CHECK(run, corners[k].uv[0] == worn[k].uv[0] && corners[k].uv[1] == worn[k].uv[1]);
      CHECK(run, corners[k].colour == 0xFFFFFFFFu);
    }
  }
}

TEST_CASE(larger_and_turned_arms_are_laid_down_whole) {
  MadeUpHand small;
  small.size = 0.6;
  SkeletonShape shape;
  shape.hand = small, shape.turned = 75;
  const WornOn arms(MadeUpHand{}, shape);
  const std::vector<DrawnCorner> corners = arms.AtRest();
  const std::vector<ArmsCorner>& worn = arms.worn->surfaces[0].corners;
  CHECK(run, corners.size() == worn.size());
  for (size_t k = 0; k < corners.size(); ++k) {
    // The skeleton is the same shape, 0.6 times as large and turned about the axis the made-up skeleton uses.
    const Vec3 there = MadeUpHand::Turned(PlaceOf(worn[k]) * 0.6, {0.6, 0, 0.8}, 75);
    CHECK(run, (PlaceOf(corners[k]) - there).Length() < 1e-4);
    CHECK(run, (NormalOf(corners[k]) - MadeUpHand::Turned(NormalOf(worn[k]), {0.6, 0, 0.8}, 75)).Length() < 1e-5);
  }
}

TEST_CASE(every_joint_lies_on_the_bone_that_bends_there) {
  std::vector<MadeUpHand> hands(5);
  hands[1].palm_length = 5, hands[1].palm_width = 2.4;
  hands[2].curl = 25;
  hands[3].size = 2.5, hands[3].forearm = 9;
  hands[4].palm_length = 3.4, hands[4].palm_width = 3.6, hands[4].curl = 12, hands[4].upper_arm = 7;
  for (const MadeUpHand& hand : hands)
    for (bool right_arm_first : {false, true})
      for (double turned : {0.0, 140.0}) {
        SkeletonShape shape;
        shape.right_arm_first = right_arm_first, shape.turned = turned;
        const WornOn arms(JointsOnly(hand), shape);
        const std::vector<DrawnCorner> corners = arms.AtRest();
        CHECK(run, corners.size() == size_t(ArmJoint::kCount));
        if (corners.empty()) continue;
        for (int side = 0; side < 2; ++side) {
          const auto off = [&](int joint, int bone) {
            return (PlaceOf(corners[size_t(side * ArmJoint::kASide + joint)]) - arms.skeleton.Place(bone)).Length();
          };
          const MadeUpSkeleton::Arm& arm = arms.skeleton.arm(side);
          CHECK(run, off(ArmJoint::kShoulder, arm.upper_arm) < 1e-4);
          CHECK(run, off(ArmJoint::kElbow, arm.forearm) < 1e-4);
          CHECK(run, off(ArmJoint::kWrist, arm.hand) < 1e-4);
          for (int finger = 0; finger < ArmJoint::kFingers; ++finger)
            for (int joint = 1; joint < ArmJoint::kJointsAFinger; ++joint)
              CHECK(run, off(ArmJoint::OfFinger(0, finger, joint), BoneOf(arms.skeleton, side, finger, joint)) < 1e-4);
        }
      }
}

TEST_CASE(fingers_bend_with_their_own_bones) {
  SkeletonShape shape;
  shape.twist_bones = false;
  const WornOn arms(MadeUpHand{}, shape);
  const std::vector<ArmsCorner>& worn = arms.worn->surfaces[0].corners;
  for (int side = 0; side < 2; ++side)
    for (int finger = 0; finger < ArmJoint::kFingers; ++finger) {
      std::vector<int> bones;
      for (int joint = 0; joint < ArmJoint::kJointsAFinger; ++joint) bones.push_back(BoneOf(arms.skeleton, side, finger, joint));
      const std::vector<SpaceMap> skin = arms.skeleton.Pose(bones, {0, 1, 0}, 35);
      const std::vector<DrawnCorner> corners = arms.Moved(skin);
      CHECK(run, corners.size() == worn.size());
      for (size_t k = 0; k < corners.size(); ++k) {
        SpaceMap carried;   // a corner of this finger goes where its bone carries it; every other one stays
        for (int joint = 0; joint < ArmJoint::kJointsAFinger; ++joint)
          if (worn[k].joints[0] == ArmJoint::OfFinger(side, finger, joint)) carried = skin[size_t(bones[size_t(joint)])];
        CHECK(run, (PlaceOf(corners[k]) - carried.Place(PlaceOf(worn[k]))).Length() < 1e-4);
        CHECK(run, (NormalOf(corners[k]) - carried.Direction(NormalOf(worn[k]))).Length() < 1e-5);
      }
    }
}

// As in multiplayer: two chains for four fingers, which bend at the second and third joint.
TEST_CASE(fingers_share_bones_where_the_game_has_fewer) {
  SkeletonShape shape;
  shape.few_fingers = true, shape.twist_bones = false;
  const WornOn arms(MadeUpHand{}, shape);
  CHECK(run, arms.fits);
  const std::vector<ArmsCorner>& worn = arms.worn->surfaces[0].corners;
  const std::vector<DrawnCorner> at_rest = arms.AtRest();
  CHECK(run, at_rest.size() == worn.size());
  // The same hand, so at rest every finger keeps its place, though three of them hang on one chain of bones.
  double farthest = 0;
  for (size_t k = 0; k < at_rest.size(); ++k) farthest = std::max(farthest, (PlaceOf(at_rest[k]) - PlaceOf(worn[k])).Length());
  CHECK(run, farthest < 0.12);

  const MadeUpSkeleton::Arm& arm = arms.skeleton.arm(0);
  const std::vector<SpaceMap> skin = arms.skeleton.Pose({arm.fingers[1][0]}, {0, 1, 0}, 50);
  const std::vector<DrawnCorner> bent = arms.Moved(skin);
  CHECK(run, bent.size() == worn.size());
  for (size_t k = 0; k < bent.size(); ++k) {
    const int joint = worn[k].joints[0];
    bool bends = false;
    for (int finger = 2; finger <= 4; ++finger)
      for (int number : {1, 2}) bends = bends || joint == ArmJoint::OfFinger(0, finger, number);
    const double moved = (PlaceOf(bent[k]) - PlaceOf(at_rest[k])).Length();
    CHECK(run, bends ? moved > 0.1 : moved < 1e-5);
    if (bends) CHECK(run, (PlaceOf(bent[k]) - skin[size_t(arm.fingers[1][0])].Place(PlaceOf(at_rest[k]))).Length() < 1e-4);
  }
}

TEST_CASE(the_forearms_skin_turns_with_the_twist_bones) {
  const WornOn arms(MadeUpHand{}, {});
  const MadeUpSkeleton::Arm& arm = arms.skeleton.arm(1);
  // The three bones along the forearm turned a little farther each, about the forearm itself (the x axis).
  const std::vector<SpaceMap> skin = arms.skeleton.Pose(arm.twists, {1, 0, 0}, 20);
  const std::vector<DrawnCorner> corners = arms.Moved(skin);
  const std::vector<ArmsCorner>& worn = arms.worn->surfaces[0].corners;
  CHECK(run, corners.size() == worn.size());
  const int elbow = ArmJoint::kASide + ArmJoint::kElbow;
  int of_the_forearm = 0;
  for (size_t k = 0; k < corners.size(); ++k) {
    Vec3 there = PlaceOf(worn[k]);
    if (worn[k].joints[0] == elbow) {
      ++of_the_forearm;
      // The bones start at 0, 1/3 and 2/3 of the forearm, so the skin follows them alone at 1/6, 1/2 and 5/6: 0.4 lies
      // between the first two, 0.9 past the last.
      const bool near_the_elbow = worn[k].uv[0] < 0.5;
      const double nearer_the_wrist = near_the_elbow ? (0.4 - 1.0 / 6) * 3 : 1;
      const Vec3 one = skin[size_t(arm.twists[near_the_elbow ? 0 : 1])].Place(there);
      const Vec3 other = skin[size_t(arm.twists[near_the_elbow ? 1 : 2])].Place(there);
      there = one * (1 - nearer_the_wrist) + other * nearer_the_wrist;
    }
    CHECK(run, (PlaceOf(corners[k]) - there).Length() < 1e-4);
  }
  CHECK(run, of_the_forearm == 8);
}

// Between two pictures nothing is kept: the arms depend on this picture's bones alone, at any frame rate.
TEST_CASE(a_picture_owes_nothing_to_the_one_before) {
  const WornOn arms(MadeUpHand{}, {});
  const std::vector<int> bones{arms.skeleton.arm(0).hand, arms.skeleton.arm(0).fingers[1][1]};
  const std::vector<SpaceMap> there = arms.skeleton.Pose(bones, {0, 0, 1}, 33);
  const std::vector<DrawnCorner> straight_there = arms.Moved(there);
  for (double degrees = 0; degrees <= 33; degrees += 1.7) arms.Moved(arms.skeleton.Pose(bones, {0, 0, 1}, degrees));
  const std::vector<DrawnCorner> step_by_step = arms.Moved(there);
  CHECK(run, straight_there.size() == step_by_step.size() && !straight_there.empty());
  CHECK(run, std::equal(straight_there.begin(), straight_there.end(), step_by_step.begin(), [](const auto& one, const auto& other) {
          return PlaceOf(one).x == PlaceOf(other).x && PlaceOf(one).y == PlaceOf(other).y && PlaceOf(one).z == PlaceOf(other).z;
        }));
}

TEST_CASE(a_pose_that_makes_no_sense_draws_nothing) {
  const WornOn arms(MadeUpHand{}, {});
  std::vector<SpaceMap> skin = arms.skeleton.Pose({}, {1, 0, 0}, 0);
  CHECK(run, !arms.Moved(skin).empty());
  std::vector<SpaceMap> shorter(skin.begin(), skin.begin() + arms.skeleton.arm(1).hand);
  CHECK(run, arms.Moved(shorter).empty() && arms.Moved({}).empty());
  skin[size_t(arms.skeleton.arm(0).hand)].origin.y = std::numeric_limits<double>::quiet_NaN();
  CHECK(run, arms.Moved(skin).empty());
  skin[size_t(arms.skeleton.arm(0).hand)].origin.y = std::numeric_limits<double>::infinity();
  CHECK(run, arms.Moved(skin).empty());
}

TEST_CASE(arms_that_lack_something_are_refused_by_its_name) {
  const auto why_not = [](std::vector<int> missing) {
    ArmsModel arms = MadeUpArms::Of({});
    for (int joint : missing) arms.joints[size_t(joint)].reset();
    return WornOn(std::move(arms), {}).why;
  };
  const int right = ArmJoint::kASide;
  CHECK(run, why_not({}).empty());
  CHECK(run, why_not({ArmJoint::kElbow}) == "the left arm lacks joints");
  CHECK(run, why_not({right + ArmJoint::kWrist}) == "the right arm lacks joints");
  std::vector<int> three_fingers;
  for (int finger = 2; finger <= 4; ++finger)
    for (int joint = 0; joint < 3; ++joint) three_fingers.push_back(ArmJoint::OfFinger(1, finger, joint));
  CHECK(run, why_not(three_fingers) == "the right arm lacks joints");
  std::vector<int> two_fingers(three_fingers.begin() + 3, three_fingers.end());
  CHECK(run, why_not(two_fingers).empty());                                      // a thumb and two fingers will do
  CHECK(run, why_not({ArmJoint::OfFinger(0, 0, 0), ArmJoint::OfFinger(0, 0, 1), ArmJoint::OfFinger(0, 0, 2)}).empty());
  ArmsRig rig;
  std::string why;
  CHECK(run, !ArmsRig::Fit(MadeUpArms::Of({}), GameSkeleton({}), &rig, &why) && why == "the game's arms have no usable skeleton");
}

// The thumb of some games has no joint in the middle of the hand; the fingers of others end early.
TEST_CASE(fingers_with_fewer_joints_still_bend_where_the_game_bends) {
  ArmsModel arms = JointsOnly({});
  const int gone[] = {ArmJoint::OfFinger(0, 1, 2), ArmJoint::OfFinger(0, 0, 0), ArmJoint::OfFinger(1, 3, 1)};
  for (int joint : gone) arms.joints[size_t(joint)].reset();
  std::erase_if(arms.surfaces[0].corners, [&](const ArmsCorner& corner) {
    return std::find(std::begin(gone), std::end(gone), int(corner.joints[0])) != std::end(gone);
  });
  const WornOn worn(std::move(arms), {});
  const std::vector<DrawnCorner> corners = worn.AtRest();
  CHECK(run, worn.fits && corners.size() == size_t(ArmJoint::kCount) - 3);
  for (size_t k = 0; k < corners.size(); ++k) {   // the same hand otherwise, so every joint left stays where it was
    const Vec3 place = *worn.worn->joints[worn.worn->surfaces[0].corners[k].joints[0]];
    CHECK(run, (PlaceOf(corners[k]) - place).Length() < 1e-4);
  }
}

}  // namespace cod3::gloves::tests
