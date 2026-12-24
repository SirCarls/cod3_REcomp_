// One pair of worn arms laid on each of the game's skeletons it has met: the campaign has one, and in split screen
// every player's soldier has a skeleton of its own.
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <utility>

#include "game/gloves/arms_model.h"
#include "game/gloves/arms_mover.h"
#include "game/gloves/game_arms.h"

namespace cod3::gloves {

class FittedArms {
 public:
  explicit FittedArms(std::shared_ptr<const ArmsModel> arms) : arms_(std::move(arms)) {}

  // What moves the arms with this skeleton of the game's, worked out the first time. Null when they can't be laid on
  // it; `why_not` then says why, once.
  const ArmsMover* On(const GameArms& game, std::string* why_not);

 private:
  static constexpr size_t kMostSkeletons = 16;   // more at once than any level has; then all are worked out anew
  std::shared_ptr<const ArmsModel> arms_;
  std::map<uint32_t, std::unique_ptr<const ArmsMover>> movers_;   // by skeleton; null: can't be laid on it
};

}  // namespace cod3::gloves
