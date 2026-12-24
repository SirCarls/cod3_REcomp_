// cod3 - nothing in the level keeps using the models of an area that the game unloads.
//
// The game removes things by the area they belong to, but frees models by the area they were loaded with, and never
// compares the two. A gun that a script put down for the whole level, with a model from the first area, stayed when
// that area went, and the game went on animating and drawing a model whose memory held something else by then: it
// crashed (Saint-Lo, in both programs' code; the console's game has the same fault).
//
// Just before an area's memory is freed, UnloadedAreaModels gives everything that stays a copy of its models from
// another area, and where there is none has it let go of the model. A soldier, a vehicle or a mounted gun can't be
// without a body, so one whose body goes for good is removed with the area.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <rex/ppc.h>

#include "game/level_areas/area_assets.h"
#include "game/level_areas/model_copies.h"
#include "game/level_areas/model_user.h"

namespace cod3::level_areas {

// Sees to it that nothing that stays in the level uses the models of one area any more, before the game frees them.
class UnloadedAreaModels {
 public:
  // `area_record`: the game's record of the area that goes.
  UnloadedAreaModels(uint32_t area_record, PPCContext& ctx, uint8_t* base);

  // Changes or lets go of all of them. With the setting off it only writes to the log what still uses them.
  void Release();

 private:
  std::vector<uint32_t> Users() const;  // the handles of the things that stay and use what the area brought along
  void ReleaseAll(const std::vector<uint32_t>& users);
  std::string ReleaseFrom(ModelUser& user, const ModelCopies& copies);
  void BringAnimatedListUpToDate();

  PPCContext& ctx_;
  uint8_t* base_;  // the game's memory
  uint32_t area_;
  AreaAssets assets_;
};

}  // namespace cod3::level_areas
