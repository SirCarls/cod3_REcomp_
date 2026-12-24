// cod3 - the same model from another area of the level (see model_copies.h).
//
// The game's own search by name (0x8242F4A8) is used, as when a script sets or attaches a model. It begins with the
// area it is given and goes on with others, which may be about to go: only the given area's own model is taken.

#include "game/level_areas/model_copies.h"

#include "game/guest.h"
#include "game/level_areas/loaded_areas.h"
#include "game/program.h"

namespace cod3::level_areas {
namespace {

constexpr uint32_t kModelBooks = COD3_ADDR(0x82A2ABB8, 0x82BCC88C);  // XModelManager
constexpr uint32_t kModelName = 0x48;                                // in a model: -> its name

// r3: where the model's address goes, r4: the books, r5: the area, r6: the name.
constexpr uint32_t kFindModel = COD3_ADDR(0x8242F4A8, 0x82446EA0);

}  // namespace

ModelCopies::ModelCopies(const AreaAssets& going, PPCContext& ctx, uint8_t* base)
    : going_(going), ctx_(ctx), base_(base) {
  const LoadedAreas areas(base);
  const uint32_t levels_own = areas.LevelsOwn();
  staying_.push_back({levels_own, AreaAssets(levels_own, base)});
  for (uint32_t area = 0; area < LoadedAreas::kMost; ++area) {
    if (area != levels_own && areas.Stays(area)) staying_.push_back({area, AreaAssets(area, base)});
  }
}

ModelCopy ModelCopies::For(uint32_t model, uint32_t owner) const {
  ModelCopy first;
  for (const StayingArea& area : staying_) {
    const uint32_t found = Find(area, model);
    if (found == 0) continue;
    if (area.number == owner) return {found, owner};
    if (first.model == 0) first = {found, area.number};
  }
  return first;
}

uint32_t ModelCopies::Find(const StayingArea& area, uint32_t model) const {
  guest::Call call(ctx_, base_);
  const uint32_t answer = call.PushString("room for a word");  // on the game's stack
  guest::WriteU32(base_, answer, 0);
  call.Invoke(kFindModel, {answer, guest::ReadU32(base_, kModelBooks), area.number,
                           guest::ReadU32(base_, model + kModelName)});
  const uint32_t found = guest::ReadU32(base_, answer);
  return area.assets.ListsModel(found) && !going_.GiveModel(found) ? found : 0;
}

}  // namespace cod3::level_areas
