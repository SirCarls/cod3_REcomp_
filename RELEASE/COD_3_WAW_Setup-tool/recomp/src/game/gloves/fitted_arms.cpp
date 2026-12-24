#include "game/gloves/fitted_arms.h"

#include <utility>
#include <vector>

#include "game/gloves/arms_rig.h"
#include "game/gloves/game_skeleton.h"

namespace cod3::gloves {

const ArmsMover* FittedArms::On(const GameArms& game, std::string* why_not) {
  if (const auto known = movers_.find(game.Skeleton()); known != movers_.end()) return known->second.get();
  if (movers_.size() >= kMostSkeletons) movers_.clear();
  std::unique_ptr<const ArmsMover> mover;
  std::vector<GameBone> bones;
  ArmsRig rig;
  if (!game.ReadBones(&bones))
    *why_not = "the skeleton of the game's arms can't be read";
  else if (ArmsRig::Fit(*arms_, GameSkeleton(bones), &rig, why_not))
    mover = std::make_unique<const ArmsMover>(arms_, rig);
  return (movers_[game.Skeleton()] = std::move(mover)).get();
}

}  // namespace cod3::gloves
