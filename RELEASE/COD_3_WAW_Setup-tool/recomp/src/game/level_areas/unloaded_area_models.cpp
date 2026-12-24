// cod3 - nothing in the level keeps using the models of an area that the game unloads (see unloaded_area_models.h).
//
// Read in the game (campaign addresses, the same in multiplayer): 0x8245A818 empties an area. It asks every manager to
// forget the area (0x82452F58): EntityManager (0x824720F8) removes the things that belong to it, XModelManager
// (0x820A5D60) only forgets its list. The memory is freed right after, and the script hears of it last
// ("unloaded_zn01").

#include "game/level_areas/unloaded_area_models.h"

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

#include "game/guest.h"
#include "game/level_areas/loaded_areas.h"
#include "game/program.h"
#include "game/split_screen/local_players.h"

REXCVAR_DEFINE_BOOL(cod3_fix_unloaded_models, true, "cod3/Game",
                    "When the game unloads an area of a level, things that stay get another area's copy of their "
                    "model or let go of it (off: as on the console, which can crash)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

namespace cod3::level_areas {
namespace {

// All things in the level: their addresses, one after another (0: a free place), and how many places there are.
constexpr uint32_t kEntities = COD3_ADDR(0x82A35CD4, 0x82BD9FC4);
constexpr uint32_t kEntityCount = COD3_ADDR(0x82A45CD4, 0x82BE9FC4);
constexpr uint32_t kHandle = COD3_ADDR(0x1F4, 0x1E4);  // in a thing's record

constexpr uint32_t kAreaNumber = 0x88;  // in an area's record

// Carries out what waits for the list of animated things: who joins it, who leaves it.
constexpr uint32_t kUpdateAnimatedList = COD3_ADDR(0x8253F5E0, 0x82560150);

}  // namespace

UnloadedAreaModels::UnloadedAreaModels(uint32_t area_record, PPCContext& ctx, uint8_t* base)
    : ctx_(ctx),
      base_(base),
      area_(guest::ReadU32(base, area_record + kAreaNumber)),
      assets_(area_, base) {}

void UnloadedAreaModels::Release() {
  const std::vector<uint32_t> users = Users();
  REXLOG_INFO("cod3: level areas: {} goes, {} things that stay use its models",
              LoadedAreas(base_).Name(area_), users.size());
  if (users.empty()) return;
  if (REXCVAR_GET(cod3_fix_unloaded_models)) {
    ReleaseAll(users);
    return;
  }
  for (const uint32_t handle : users) {
    const ModelUser user(split_screen::LocalPlayers(base_).EntityOf(handle), ctx_, base_);
    REXLOG_INFO("cod3: level areas:   {}, keeps it: the fix is off", user.Description());
  }
}

void UnloadedAreaModels::ReleaseAll(const std::vector<uint32_t>& users) {
  const ModelCopies copies(assets_, ctx_, base_);
  BringAnimatedListUpToDate();
  for (const uint32_t handle : users) {
    // Removing one thing can take others along, so each is looked up again.
    const uint32_t entity = split_screen::LocalPlayers(base_).EntityOf(handle);
    if (entity == 0) continue;
    ModelUser user(entity, ctx_, base_);
    const std::string thing = user.Description();
    REXLOG_INFO("cod3: level areas:   {}{}", thing, ReleaseFrom(user, copies));
  }
  BringAnimatedListUpToDate();
}

std::string UnloadedAreaModels::ReleaseFrom(ModelUser& user, const ModelCopies& copies) {
  if (!user.LosesBody(assets_, copies)) return user.Exchange(assets_, copies);
  if (user.IsPlayer()) return ", keeps it: a player can't be without a body";
  if (!user.NeedsBody()) return user.Exchange(assets_, copies);
  user.Remove();
  return ", is removed";
}

std::vector<uint32_t> UnloadedAreaModels::Users() const {
  std::vector<uint32_t> users;
  const uint32_t count = guest::ReadU32(base_, kEntityCount);
  for (uint32_t i = 0; i < count; ++i) {
    const uint32_t entity = guest::ReadU32(base_, kEntities + 4 * i);
    if (entity == 0) continue;
    const ModelUser user(entity, ctx_, base_);
    if (user.Area() != area_ && user.Uses(assets_)) users.push_back(guest::ReadU32(base_, entity + kHandle));
  }
  return users;
}

// A thing that got its model since the last update still waits to join the list. The game would let it join even after
// it left again (0x8253F720 looks for it among those that leave), and then reads its model object without a test
// (0x82421AA8). So those that wait join before the models go, and those that leave are off the list right after.
void UnloadedAreaModels::BringAnimatedListUpToDate() { guest::Call(ctx_, base_).Invoke(kUpdateAnimatedList); }

}  // namespace cod3::level_areas

// Empties an area of the level (r3: its record).
REX_EXTERN(__imp__sub_8245A818);
REX_HOOK_RAW(sub_8245A818) {
  cod3::level_areas::UnloadedAreaModels(ctx.r3.u32, ctx, base).Release();
  __imp__sub_8245A818(ctx, base);
}
