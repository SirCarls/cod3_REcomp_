// cod3mp - who sees a bullet's tracer in split screen (see tracer_views.h).
//
// Read in the game (cod3mp): CG_BulletHitEvent (0x8246A038) leaves out the tracer when the shooter is the player the
// game works for; otherwise it draws lots by ammo type and calls CG_SpawnTracer (0x8244F728). That puts one entry into
// the list of short-lived things, which 0x82454140 draws in every view.

#include "game/split_screen/tracer_views.h"

#include <rex/hook.h>

#include "game/guest.h"
#include "game/split_screen/full_detail.h"
#include "game/split_screen/working_for.h"
#include "game/tracer_start.h"

#if defined(COD3_MP)  // only the multiplayer program has these functions and addresses

REX_EXTERN(__imp__sub_8246A038);
REX_EXTERN(__imp__sub_82454140);

namespace cod3::split_screen {
namespace {

constexpr uint32_t kNewestShortLived = 0x82BCCB3C;  // -> the short-lived thing made last (0x8244DDE0 sets it)

}  // namespace

TracerViews& TracerViews::Shared() {
  static TracerViews views;
  return views;
}

void TracerViews::BulletHit(PPCContext& ctx, uint8_t* base) {
  const LocalPlayers players(base);
  const int shooter = players.WhoHas(ctx.r3.u32);
  const bool own_bullet = shooter != kNotLocal && shooter == players.Current();
  const int viewer = own_bullet && FullDetail::Restores(base) ? AnotherPlayer(shooter, base) : kNotLocal;
  if (viewer == kNotLocal) {
    __imp__sub_8246A038(ctx, base);
    return;
  }
  const WorkingFor other(viewer, base);
  shooter_ = shooter;
  __imp__sub_8246A038(ctx, base);
  shooter_ = kNotLocal;
}

void TracerViews::TracerMade(uint8_t* base) {
  const uint32_t tracer = guest::ReadU32(base, kNewestShortLived);
  if (shooter_ == kNotLocal) {
    hidden_from_.erase(tracer);  // an earlier tracer at this place
  } else {
    hidden_from_[tracer] = shooter_;
  }
}

bool TracerViews::ViewShows(uint32_t tracer, uint8_t* base) const {
  const auto found = hidden_from_.find(tracer);
  return found == hidden_from_.end() || found->second != LocalPlayers(base).Current();
}

int TracerViews::AnotherPlayer(int player, uint8_t* base) {
  const LocalPlayers players(base);
  for (int other = 0; other < kMostPlayers; ++other) {
    if (other != player && players.Plays(other) && players.SoldierOf(other) != 0) return other;
  }
  return kNotLocal;
}

}  // namespace cod3::split_screen

// Draws one tracer (r3) in the view the game works on, once its flight has started (game/tracer_start.h).
REX_HOOK_RAW(sub_82454140) {
  if (!cod3::TracerStart::Started(base, ctx.r3.u32)) return;
  if (cod3::split_screen::TracerViews::Shared().ViewShows(ctx.r3.u32, base)) __imp__sub_82454140(ctx, base);
}

#endif  // COD3_MP
