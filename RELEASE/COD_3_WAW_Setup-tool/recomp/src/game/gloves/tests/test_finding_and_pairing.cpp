// Finding the arms in a skeleton by its shape, and pairing joints that lie at different places.
#include <array>
#include <string>
#include <vector>

#include "game/gloves/game_arm_finder.h"
#include "game/gloves/game_skeleton.h"
#include "game/gloves/joint_pairing.h"
#include "made_up_skeleton.h"
#include "test_kit.h"

namespace cod3::gloves::tests {
namespace {

bool Same(const GameArm& found, const MadeUpSkeleton::Arm& made) {
  return found.upper_arm == made.upper_arm && found.forearm == made.forearm && found.hand == made.hand &&
         found.thumb == made.thumb && found.fingers == made.fingers && found.forearm_twists == made.twists;
}

std::string RefusalOf(const std::vector<GameBone>& bones) {
  const GameSkeleton skeleton(bones);
  if (!skeleton.usable()) return "not usable";
  std::array<GameArm, 2> arms;
  std::string why;
  return GameArmFinder(skeleton).Find(&arms, &why) ? "" : why;
}

std::vector<std::pair<int, int>> Pairs(const std::vector<double>& joints, const std::vector<double>& bones) {
  std::vector<std::pair<int, int>> pairs;
  for (const JointPair& pair : JointPairing::Closest(joints, bones)) pairs.emplace_back(pair.joint, pair.bone);
  return pairs;
}

}  // namespace

TEST_CASE(a_skeletons_bones_lie_where_their_inverse_poses_say) {
  const MadeUpSkeleton made({});
  const GameSkeleton skeleton(made.bones());
  CHECK(run, skeleton.usable() && skeleton.size() == int(made.bones().size()));
  for (int bone = 0; bone < skeleton.size(); ++bone) CHECK(run, (skeleton.Place(bone) - made.Place(bone)).Length() < 1e-9);
  const int index = made.arm(0).fingers[0][0], next = made.arm(0).fingers[0][1];
  CHECK(run, skeleton.Children(index) == std::vector<int>{next} && skeleton.Parent(next) == index);
  CHECK(run, (skeleton.Along(index) - (skeleton.Place(next) - skeleton.Place(index)).Direction()).Length() < 1e-9);
}

TEST_CASE(both_arms_are_found_in_every_kind_of_skeleton) {
  for (bool few_fingers : {false, true})
    for (bool twist_bones : {false, true})
      for (bool right_arm_first : {false, true})
        for (double turned : {0.0, 75.0}) {
          SkeletonShape shape;
          shape.few_fingers = few_fingers, shape.twist_bones = twist_bones;
          shape.right_arm_first = right_arm_first, shape.turned = turned;
          const MadeUpSkeleton made(shape);
          const GameSkeleton skeleton(made.bones());
          std::array<GameArm, 2> arms;
          std::string why;
          CHECK(run, GameArmFinder(skeleton).Find(&arms, &why));
          CHECK(run, Same(arms[0], made.arm(right_arm_first ? 1 : 0)));
          CHECK(run, Same(arms[1], made.arm(right_arm_first ? 0 : 1)));
        }
}

TEST_CASE(a_skeleton_that_is_no_pair_of_arms_is_refused) {
  CHECK(run, RefusalOf({}) == "not usable");
  const MadeUpSkeleton made({});
  std::vector<GameBone> bones = made.bones();
  bones[5].parent = 9;   // a parent that comes later
  CHECK(run, RefusalOf(bones) == "not usable");
  bones = made.bones();
  bones[5].from_model.z = bones[5].from_model.x;   // a pose that flattens space
  CHECK(run, RefusalOf(bones) == "not usable");

  bones = made.bones();
  bones.resize(size_t(made.arm(1).hand));   // the second arm ends before its hand
  CHECK(run, RefusalOf(bones) == "the game's arms have 1 hands");
  bones.resize(size_t(made.arm(0).upper_arm));
  CHECK(run, RefusalOf(bones) == "the game's arms have 0 hands");
  // A hand right at the root has no forearm.
  std::vector<GameBone> only_a_hand{{GameBone::kNoParent, {}}};
  for (int finger = 0; finger < 3; ++finger) {
    only_a_hand.push_back({0, {}});
    only_a_hand.push_back({int(only_a_hand.size()) - 1, {}});
  }
  CHECK(run, RefusalOf(only_a_hand) == "the game's arms have 0 hands");
}

TEST_CASE(joints_pair_with_the_bones_nearest_to_them_in_order) {
  using P = std::vector<std::pair<int, int>>;
  CHECK(run, (Pairs({2, 3, 4}, {2.3, 3.4, 4.1}) == P{{0, 0}, {1, 1}, {2, 2}}));
  CHECK(run, (Pairs({4, 5.6, 6.8}, {5.5, 7.2}) == P{{1, 0}, {2, 1}}));      // the game bends at two joints only
  CHECK(run, (Pairs({4, 5.6, 6.8}, {4.1, 7.2}) == P{{0, 0}, {2, 1}}));
  CHECK(run, (Pairs({4, 5.6}, {3.9, 5.5, 6.9, 7.6}) == P{{0, 0}, {1, 1}}));   // the worn finger has fewer
  CHECK(run, (Pairs({5}, {1, 5.2, 9}) == P{{0, 1}}));
  CHECK(run, Pairs({}, {1, 2}).empty() && Pairs({1, 2}, {}).empty());
}

}  // namespace cod3::gloves::tests
