// bo1 - Black Ops title update 11's campaign/zombies fixes, rebuilt as our own code on the disc program. [tu-rebuild]
//
// The owner's rule (2026-11-09 17:28, repeated 2026-11-25): "replicate the patches without actually needing them".
// The port keeps running the disc's default.xex; nothing from the update is shipped, loaded or needed. What the
// update changed and how it was read: dev/agents/tu-rebuild/TITLE-UPDATES.md (studied on the developer's PC only).
//
// Fix 1, zombies finding a path from the wrong floor (bo1_tu_zombie_path, on; bo1_tu_zombie_path_minz_bias, 50).
// When the game looks for the path node nearest to a start point (the disc's 0x822E9FC8 calls 0x822E7990 with the
// point and a height), it searches a box from 120 units below the point, 184 units tall. On maps with floors close
// above each other a zombie standing on an upper floor could take a node on the floor below and path from there. The
// update, in zombie mode only (the game's "zombiemode" dvar), searches from minz_bias units below the point (its new
// dvar zombiemode_path_minz_bias, 50 by default, 0..200) with a height of minz_bias + 64. The hook below does the same
// at the same place in the disc code (0x822EA050, just before the lowered height is stored: f13 is the point's z,
// f10 the lowered z, f2 the height). Campaign (zombiemode off) keeps the disc's numbers, as in the update.

#include <cstdint>
#include <cstring>

#include <rex/cvar.h>
#include <rex/logging.h>

#include "generated/default/bo1_pch.h"

REXCVAR_DEFINE_BOOL(bo1_tu_zombie_path, true, "bo1",
                    "Zombies: title update 11's path fix, rebuilt: a zombie looks for its first path node only a "
                    "little below its feet (bo1_tu_zombie_path_minz_bias), so it doesn't path from the floor below");
REXCVAR_DEFINE_DOUBLE(bo1_tu_zombie_path_minz_bias, 50.0, "bo1",
                      "Zombies: how far below a zombie's feet the path search starts (title update 11's "
                      "zombiemode_path_minz_bias; its default 50, range 0-200)")
    .range(0.0, 200.0);

namespace {

// The disc's "zombiemode" dvar pointer (registered in 0x82332E20; the same global the disc's path code at 0x822EA0E0
// reads); a bool dvar's value is the byte at +24 (as the update's code reads it).
constexpr uint32_t kZombiemodeDvar = 0x83146A70;

uint32_t Load32(const uint8_t* base, uint32_t address) {
  uint32_t v;
  std::memcpy(&v, base + address, sizeof(v));
  return __builtin_bswap32(v);
}

}  // namespace

void bo1_tu_zombie_path(PPCContext& ctx, uint8_t* base) {
  if (!REXCVAR_GET(bo1_tu_zombie_path)) return;
  const uint32_t dvar = Load32(base, kZombiemodeDvar);
  if (dvar < 0x82000000u || base[dvar + 24] == 0) return;
  const float bias = static_cast<float>(REXCVAR_GET(bo1_tu_zombie_path_minz_bias));
  ctx.f10.f64 = static_cast<double>(static_cast<float>(ctx.f13.f64) - bias);
  ctx.f2.f64 = static_cast<double>(bias + 64.0f);
  static bool logged = false;
  if (!logged) {
    logged = true;
    REXLOG_INFO("bo1: tu fixes: zombie path: search from {:.0f} below, {:.0f} tall (disc: 120 below, 184 tall)", bias,
                bias + 64.0f);
  }
}
