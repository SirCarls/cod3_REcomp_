// cod3mp - match clock, respawn countdown, bleed-out and weapon recharge keep real time in slow motion.
//
// The match rules read the time in one place, 0x824B50E0, and it answers the world's time. The world's time runs at
// timescale's speed, so in slow motion every timer slowed down with it, as on the console. The owner wants them at a
// constant pace (2026-12-21), so the rules now read a clock that keeps real time. The rules still decide by the clock
// they read, so a match ends when the clock on the screen reaches 0:00.
//
// The screen's own timers compare a stored moment with the game's time (cg.time or the world's). There are few of
// them, and each frame of slow motion moves them back by what the game's time lost against real time. The code that
// draws them stays the game's own.
//
// At normal speed nothing changes: both clocks show the same. The pace can't hold where the rules wait for a number of
// game updates instead of a time (Broc_Wait), and it stops where the game stops: in the pause menu, in loads and in
// freezes of more than 2 seconds.

#include "game/mp/mode_clock_mp.h"

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

#include "game/guest.h"

REXCVAR_DEFINE_BOOL(cod3_timers_keep_real_time, true, "cod3/Game",
                    "Multiplayer: the match clock, the respawn countdown and the other timers on the screen keep real "
                    "time in slow motion. Off: they slow down with the game, as on the console")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_debug_mode_clock, false, "cod3/Debug",
                    "Multiplayer: log the match clock on the screen against real time every 5 seconds")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REX_EXTERN(__imp__sub_824B5410);
REX_EXTERN(__imp__sub_824BB280);
REX_EXTERN(__imp__sub_820C6688);

namespace {
namespace g = cod3::guest;

constexpr uint32_t kWorldTime = 0x82C2826C;
constexpr uint32_t kClientTime = 0x82BA13E8;  // cg.time
constexpr uint32_t kMatchStart = 0x80;        // in the rules' level object
constexpr uint32_t kRulesLevel = 0x82A99494;  // address of it

// The match clock on the screen: seconds to count down (float, 0 = none) and the cg.time it started at (float). The
// rules leave a new one in the first pair, the widget takes it into its own.
struct CountdownPair {
  uint32_t seconds, start;
};
constexpr CountdownPair kNewCountdown = {0x82BA13FC, 0x82BA1400};
constexpr CountdownPair kShownCountdown = {0x82BCBF24, 0x82BCBF20};

// The recharge of each local player's special weapon: the cg.time at which it is full, 0 = none.
constexpr uint32_t kRechargeEnd = 0x82C7D490 + 0x1890;
constexpr uint32_t kLocalPlayerSize = 0x18E0;
constexpr int kLocalPlayers = 4;

// A dying player's world time of the respawn; their team-mates' icons fade towards it. 0 = none.
constexpr uint32_t kPlayerEntities = 0x82BCC7FC;  // address of a list of entities; the first player's is at 1
constexpr int kPlayers = 24;
constexpr uint32_t kEntityClient = 0x200;
constexpr uint32_t kClientRespawnTime = 0x88;

void MoveCountdown(uint8_t* base, const CountdownPair& countdown, int gained_ms) {
  if (g::ReadF32(base, countdown.seconds) <= 0.0f) return;
  g::WriteF32(base, countdown.start, float(double(g::ReadF32(base, countdown.start)) - gained_ms));
}

void MoveMoment(uint8_t* base, uint32_t address, int gained_ms) {
  const int32_t moment = g::ReadS32(base, address);
  if (moment != 0) g::WriteU32(base, address, uint32_t(moment - gained_ms));
}

}  // namespace

namespace cod3 {

ModeClock& ModeClock::Get() {
  static ModeClock clock;
  return clock;
}

void ModeClock::BeginFrame(uint8_t* base, const timing::FrameTime& frame) {
  if (REXCVAR_GET(cod3_debug_mode_clock)) Log(base);  // the frame before is done: its steps ran and it was drawn
  frame_ = frame;
  const int gained_ms =
      clock_.BeginFrame(frame, g::ReadS32(base, kWorldTime), REXCVAR_GET(cod3_timers_keep_real_time));
  if (gained_ms != 0) MoveTimersOnScreen(base, gained_ms);
}

int32_t ModeClock::Now(uint8_t* base) const { return clock_.At(g::ReadS32(base, kWorldTime)); }

void ModeClock::MoveTimersOnScreen(uint8_t* base, int gained_ms) {
  MoveCountdown(base, kNewCountdown, gained_ms);
  MoveCountdown(base, kShownCountdown, gained_ms);
  for (int player = 0; player < kLocalPlayers; ++player)
    MoveMoment(base, kRechargeEnd + uint32_t(player) * kLocalPlayerSize, gained_ms);
  const uint32_t entities = g::ReadU32(base, kPlayerEntities);
  for (int player = 0; entities && player < kPlayers; ++player) {
    const uint32_t entity = g::ReadU32(base, entities + uint32_t(player + 1) * 4);
    const uint32_t client = entity ? g::ReadU32(base, entity + kEntityClient) : 0;
    if (client) MoveMoment(base, client + kClientRespawnTime, gained_ms);
  }
}

// cod3_debug_mode_clock: tools/timers.py reads these lines.
void ModeClock::Log(uint8_t* base) {
  if (frame_.play_ms - logged_play_ms_ < 5000) return;
  logged_play_ms_ = frame_.play_ms;
  const double shown_s = g::ReadF32(base, kShownCountdown.seconds);
  const uint32_t level = g::ReadU32(base, kRulesLevel);
  if (shown_s <= 0.0 || !level) return;
  const double left_s =
      shown_s - (g::ReadS32(base, kClientTime) - double(g::ReadF32(base, kShownCountdown.start))) * 0.001;
  REXLOG_INFO("cod3mp: mode clock: real {} ms, world {} ms, time scale {:.2f}; the rules count {} ms of match, the "
              "screen shows {:.2f} s left of {:.0f}",
              frame_.play_ms, g::ReadS32(base, kWorldTime), frame_.time_scale,
              Now(base) - g::ReadS32(base, level + kMatchStart), left_s, shown_s);
}

}  // namespace cod3

// int: the match rules' clock
REX_HOOK_RAW(sub_824B50E0) { ctx.r3.s64 = cod3::ModeClock::Get().Now(base); }

// void (start, duration, kind, local player): a special weapon recharges. 0, 0 clears it.
REX_HOOK_RAW(sub_824B5410) {
  if (ctx.r3.s32 != 0 || ctx.r4.s32 != 0) ctx.r3.s64 = cod3::ModeClock::Get().ForScreen(ctx.r3.s32);
  __imp__sub_824B5410(ctx, base);
}

// void (entity, time): a dying player's respawn time. 0 clears it.
REX_HOOK_RAW(sub_824BB280) {
  if (ctx.r4.s32 != 0) ctx.r4.s64 = cod3::ModeClock::Get().ForScreen(ctx.r4.s32);
  __imp__sub_824BB280(ctx, base);
}

// void (entity, time): when an objective was last fought over; its bar shows for a second after it.
REX_HOOK_RAW(sub_820C6688) {
  if (ctx.r4.s32 != 0) ctx.r4.s64 = cod3::ModeClock::Get().ForScreen(ctx.r4.s32);
  __imp__sub_820C6688(ctx, base);
}
