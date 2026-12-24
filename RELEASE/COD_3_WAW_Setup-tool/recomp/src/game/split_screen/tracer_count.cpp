// cod3mp - counts the bullet tracers the game makes and draws (see tracer_count.h).

#include "game/split_screen/tracer_count.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

#include "game/guest.h"
#if defined(COD3_MP)
#include "game/split_screen/tracer_views.h"
#endif

REXCVAR_DECLARE(bool, cod3_debug_split_screen_values);  // own_value.cpp

namespace cod3::split_screen {
namespace {

constexpr uint32_t kLineEveryMs = 2'000;
constexpr uint32_t kDescribedMost = 24;  // tracers with a line of their own

}  // namespace

TracerCount& TracerCount::Shared() {
  static TracerCount count;
  return count;
}

void TracerCount::BulletHit(const Bullet& bullet) {
  const size_t place = PlaceOf(bullet.shooter);
  ++hits_[place];
  if (described_[place] == bullet.ammo_type + 1) return;  // one line for each gun a player takes
  described_[place] = bullet.ammo_type + 1;
  REXLOG_INFO("cod3: tracers: a bullet of player {} hit while the game works for player {}: ammo type {}, chance "
              "{:.2f}, the setting for tracers is {:.2f}",
              bullet.shooter + 1, bullet.worked_for + 1, bullet.ammo_type, bullet.chance, bullet.tracers_on);
}

void TracerCount::Made(float distance, uint32_t ammo_type) {
  ++made_;
  longest_ = std::max(longest_, distance);
  if (made_ <= kDescribedMost) {
    REXLOG_INFO("cod3: tracers: number {} is made: {:.0f} units from the gun to the hit, ammo type {}", made_, distance,
                ammo_type);
  }
}

void TracerCount::SawView(const ViewTime& time) {
  if (time.GameMs() - line_ms_ < kLineEveryMs) return;
  line_ms_ = time.GameMs();
  std::string text = Text();
  if (text == written_) return;
  REXLOG_INFO("cod3: tracers: {}", text);
  written_ = std::move(text);
}

std::string TracerCount::Text() const {
  return "bullets that hit: " + Text(hits_) + "; tracers made: " + std::to_string(made_) + ", the longest " +
         std::to_string(static_cast<int>(longest_)) + " units; draws in the view of: " + Text(draws_);
}

std::string TracerCount::Text(const PerPlayer& counts) {
  std::string text;
  for (int player = 0; player < kMostPlayers; ++player) {
    text += "player " + std::to_string(player + 1) + ": " + std::to_string(counts[player]) + ", ";
  }
  return text + "others: " + std::to_string(counts[kMostPlayers]);
}

}  // namespace cod3::split_screen

#if defined(COD3_MP)  // only the multiplayer program has these functions and addresses

namespace {
using cod3::split_screen::LocalPlayers;
using cod3::split_screen::TracerCount;
using cod3::split_screen::TracerViews;
// The game's own numbers behind its choice (CG_BulletHitEvent, 0x8246A038).
constexpr uint32_t kTracersOn = 0x82BA0C08;      // the value of a setting
constexpr uint32_t kWeapons = 0x82BCBF9C;        // points at the list of all weapons
constexpr uint32_t kWeaponAmmoType = 0xC0;       // in a weapon
constexpr uint32_t kFirstChance = 0x825D8874;    // the chance of ammo type 0
constexpr uint32_t kAmmoTypeSize = 0x10;         // from one ammo type's row to the next

TracerCount::Bullet BulletOf(uint8_t* base, uint32_t shooter, uint32_t weapon) {
  using cod3::guest::ReadF32;
  using cod3::guest::ReadU32;
  const LocalPlayers players(base);
  const uint32_t ammo_type = ReadU32(base, ReadU32(base, ReadU32(base, kWeapons) + 4 * weapon) + kWeaponAmmoType);
  const float chance = ReadF32(base, kFirstChance + kAmmoTypeSize * ammo_type);
  return {players.WhoHas(shooter), players.Current(), ammo_type, chance, ReadF32(base, kTracersOn)};
}

bool Counting() { return REXCVAR_GET(cod3_debug_split_screen_values); }

float Distance(uint8_t* base, uint32_t from, uint32_t to) {  // between two places of three floats each
  double sum = 0.0;
  for (uint32_t axis = 0; axis < 3; ++axis) {
    const double step = double(cod3::guest::ReadF32(base, to + 4 * axis)) - cod3::guest::ReadF32(base, from + 4 * axis);
    sum += step * step;
  }
  return static_cast<float>(std::sqrt(sum));
}
}  // namespace

// A bullet hit something: r3 names the shooter, r7 the weapon by its number. The game makes a tracer for some of these.
REX_HOOK_RAW(sub_8246A038) {
  if (Counting()) TracerCount::Shared().BulletHit(BulletOf(base, ctx.r3.u32, ctx.r7.u32));
  TracerViews::Shared().BulletHit(ctx, base);
}

// Makes a tracer from the place at r3 to the place at r4 for the ammo type r5.
REX_EXTERN(__imp__sub_8244F728);
REX_HOOK_RAW(sub_8244F728) {
  if (Counting()) {
    const float distance = Distance(base, ctx.r3.u32, ctx.r4.u32);
    TracerCount::Shared().Made(distance, ctx.r5.u32);
  }
  __imp__sub_8244F728(ctx, base);
  TracerViews::Shared().TracerMade(base);
}

// Draws a tracer in the view the game works on.
REX_EXTERN(__imp__sub_8244EB38);
REX_HOOK_RAW(sub_8244EB38) {
  if (Counting()) TracerCount::Shared().Drawn(LocalPlayers(base).Current());
  __imp__sub_8244EB38(ctx, base);
}

#endif  // COD3_MP
