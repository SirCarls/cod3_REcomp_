// [waw-decomp/mods2, checkins thread] 2026-11-24 round 9 candidate (not landed): World at War zombies fixes.
// waw_fix_wunderwaffe_jugg: the Wunderwaffe DG-2's self-hit takes away Juggernog's extra health for good.
//
// Cause (read; ZOMBIES-FIXES-2026-11-24.md): maps/_zombiemode_tesla.gsc tesla_pvp_thread, on the player's own
// Wunderwaffe hit ("weapon_pvp_attack"), does `self.health -= damage` (damage = max(25, int(maxhealth x 0.25))). The
// script field setter for `health`, Scr_SetHealth (360 0x821EAF18, PC 0x00530900), writes the value to BOTH
// health (+0x1C8) and maxhealth (+0x1CC). With Juggernog (maxhealth 160) one hit leaves health = maxhealth = 120, so
// health only ever regenerates to 120; each further hit lowers it again (120 -> 90 -> 67 -> 50 ...). The perk stays
// set (its HUD icon too), so the player keeps paying for a Juggernog that no longer gives 160.
//
// Fix: for a player entity, a script write of health above 1 and at or under the current maxhealth leaves maxhealth as
// it was (only health changes); a write above maxhealth still raises both (as the perk script's own `player.health =
// 160` after `player.maxhealth = 160` needs nothing more). Behind waw_fix_wunderwaffe_jugg (default on). Entities that
// aren't players (zombies, dogs, script models) keep the game's behavior exactly.

#include <cstdint>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

#include "generated/default/waw_pch.h"

REXCVAR_DEFINE_BOOL(waw_fix_wunderwaffe_jugg, true, "waw",
                    "Zombies: a player's own Wunderwaffe DG-2 hit no longer lowers their maximum health for good (with "
                    "Juggernog, 160 stays 160); the script's health writes on players keep the maximum unless they "
                    "raise it");

namespace {
constexpr uint32_t kEntityClient = 0x180;     // gentity_s.client (0: not a player): Scr_SetHealth's own test
constexpr uint32_t kEntityHealth = 0x1C8;     // gentity_s.health
constexpr uint32_t kEntityMaxHealth = 0x1CC;  // gentity_s.maxHealth

uint32_t LoadBe32(const uint8_t* base, uint32_t a) {
  return static_cast<uint32_t>(base[a]) << 24 | static_cast<uint32_t>(base[a + 1]) << 16 |
         static_cast<uint32_t>(base[a + 2]) << 8 | base[a + 3];
}
void StoreBe32(uint8_t* base, uint32_t a, uint32_t v) {
  base[a] = static_cast<uint8_t>(v >> 24);
  base[a + 1] = static_cast<uint8_t>(v >> 16);
  base[a + 2] = static_cast<uint8_t>(v >> 8);
  base[a + 3] = static_cast<uint8_t>(v);
}
}  // namespace

// Scr_SetHealth(ent in r3): the game's own function first (its checks and errors), then for players the old maximum
// back when the new health didn't exceed it. (Entity fields are in the program's heaps, below 0xE0000000, so plain
// base + address reads are right on every host; At() isn't needed here.)
REX_EXTERN(__imp__sub_821EAF18);
REX_HOOK_RAW(sub_821EAF18) {
  const uint32_t ent = ctx.r3.u32;
  const bool fix = REXCVAR_GET(waw_fix_wunderwaffe_jugg) && ent != 0 && LoadBe32(base, ent + kEntityClient) != 0;
  const uint32_t old_max = fix ? LoadBe32(base, ent + kEntityMaxHealth) : 0;
  __imp__sub_821EAF18(ctx, base);
  if (!fix) return;
  const int32_t health = static_cast<int32_t>(LoadBe32(base, ent + kEntityHealth));
  // health 1 keeps the game's behavior: last stand writes `self.health = 1` (_laststand.gsc) and the game's maxhealth
  // 1 there keeps a downed player from regenerating; the Wunderwaffe's own 1 (a hit at 25 or less) is the same case
  const int32_t new_max = static_cast<int32_t>(LoadBe32(base, ent + kEntityMaxHealth));
  const bool kept = health > 1 && health <= static_cast<int32_t>(old_max);
  if (kept) StoreBe32(base, ent + kEntityMaxHealth, old_max);
  // the first few writes that changed something, for the confirming run (health and the maximum, before and after)
  static int logged = 0;
  if (kept && new_max != static_cast<int32_t>(old_max) && logged < 8) {
    ++logged;
    REXLOG_INFO("waw: zombies: a player's health set to {}: the maximum stays {} (the game's own would be {})",
                health, old_max, new_max);
  }
}
