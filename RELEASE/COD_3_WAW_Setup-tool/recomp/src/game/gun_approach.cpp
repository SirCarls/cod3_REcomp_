// cod3 / cod3mp - [rexglue-native thread2 helper] 2026-12-01 V2: the gun's stance offsets approach their target at
// the console's speed at any frame rate (both programs). DRAFT rev 3: syntax-checked only, never built or run.
//
// What the game does. Each drawn frame and each local player's view, the client game moves the held gun's angle
// offset (0x82437108, cod3mp 0x824504B8) and position offset (0x82437490, cod3mp 0x82450850) towards a target set
// by the stance and the speed. Per axis the step is the gap times K (the weapon's rate plus a dvar) times the frame's
// whole milliseconds times 0.001, then raised to a minimum speed of 0.0001 a millisecond, then clamped so the
// offset never passes the target. The first part is an Euler step on the drawn frame's time (FRAME-AUDIT part 10
// item 2): faster than the console below 60 fps (a snap at 5), slower above (-2.5% at 1000). README has the table.
//
// The fix: only that proportional step changes. The console drew at 60 fps, so it closed a share q = K / 60 of the
// gap per 1/60 s. After a frame of frame_ms the share becomes 1 - (1 - q)^(frame_ms / (1000/60)): the console's
// curve at any frame time, and the same total for any split of the same time. The minimum speed (already linear in
// time), the no-pass clamp, the target and how the offsets reach the gun stay the game's.
//
// How: a mid-function hook (config/default.toml and mp/config/codmp.toml, one per function) at the branch that
// follows the step's last multiply. There f0 holds the game's step, f11 the offset, f12 the target and f13 the
// frame's milliseconds as a float (tr8 generated cod3_recomp.13.cpp:23225-23238, cod3_recomp.48.cpp:24788-24799,
// cod3mp_recomp.56.cpp:26747-26758, cod3mp_recomp.43.cpp:25168-25173). The game's step divided by the gap is K times
// the frame's seconds, so q comes from the registers themselves: no game memory is written, no state is kept between
// calls, and the branch's condition (cr6, set before) is left alone. Only f0 changes.
//
// Split screen (1-4 players): the offsets are per local player in the game's own cg blocks and the hook works on the
// registers of the one call, so every view gets its own curve. The only things this file keeps are the log's
// once-a-second timers, per player and function (the player read from the game's active-view index, for the log
// only). One setting for the whole screen: it fixes the game's arithmetic; it isn't a per-player preference.
//
// Proof switch: cod3_debug_gun_approach_old true = the game's own Euler step (f0 untouched). Removed at landing.
// Log: cod3_debug_gun_approach 1 = once a second per player and function: frame ms, q, the share closed (new) and
// the game's share (old). 2 = also one line per axis and frame while an offset moves, on both paths: the test's
// offset-vs-time curve.

#include <chrono>
#include <cmath>
#include <cstdint>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/ppc.h>

#include "game/guest.h"

REXCVAR_DEFINE_BOOL(cod3_debug_gun_approach_old, false, "cod3/Debug",
                    "The held gun's stance offsets move towards their target with the game's own per-frame step, "
                    "which is faster below 60 fps and slower above it (the old behavior, for comparison). Off: the "
                    "console's speed at any frame rate")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_INT32(cod3_debug_gun_approach, 0, "cod3/Debug",
                     "Log how the held gun's position and angle offsets approach their target, per local player: "
                     "1 = once a second (the frame's ms, q, the share of the gap closed by the new and the old step); "
                     "2 = also every axis and frame while an offset moves (the test's curve). 0: off")
    .range(0, 2)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

namespace {

namespace g = cod3::guest;
using Clock = std::chrono::steady_clock;

#if defined(COD3_MP)
constexpr uint32_t kActiveView = 0x82BCBE9C;  // the local player whose view is being built (log only)
#else
constexpr uint32_t kActiveView = 0x82A2A1C8;
#endif
constexpr uint32_t kMaxLocalPlayers = 4;
constexpr double kConsoleFrameMs = 1000.0 / 60.0;  // the console drew at 60 fps (cod3_app.cpp ApplyGpuDefaults)
constexpr double kTinyGap = 1e-20;                 // below this the game's minimum speed decides the step anyway

enum Which { kAngles = 0, kPosition = 1 };
constexpr const char* kWhichName[] = {"angles", "position"};

Clock::time_point g_log_since[2][kMaxLocalPlayers];

// The console's share of the gap for a frame of frame_ms, given the game's Euler share (K * frame_ms * 0.001).
// Returns the game's share unchanged when there is no sensible q (no rate, NaN).
double ConsoleShare(double euler_share, double frame_ms) {
  const double q = euler_share * (kConsoleFrameMs / frame_ms);  // K / 60: the console's share per frame
  if (!(q > 0.0)) return euler_share;
  if (q >= 1.0) return 2.0;  // the console passes the target every frame: twice the gap, the game's clamp lands it
  return 1.0 - std::pow(1.0 - q, frame_ms / kConsoleFrameMs);
}

void Approach(Which which, PPCRegister& f0, const PPCRegister& f11, const PPCRegister& f12, const PPCRegister& f13,
              uint8_t* base) {
  const bool old_path = REXCVAR_GET(cod3_debug_gun_approach_old);
  const double frame_ms = f13.f64;
  const double gap = static_cast<float>(f12.f64 - f11.f64);  // the game's own float gap
  const double game_step = f0.f64;
  const bool usable = frame_ms > 0.0 && std::fabs(gap) > kTinyGap && !std::isnan(game_step);
  const double euler_share = usable ? game_step / gap : 0.0;
  const double share = usable ? ConsoleShare(euler_share, frame_ms) : euler_share;
  if (!old_path && usable) f0.f64 = static_cast<float>(gap * share);

  const int log_level = REXCVAR_GET(cod3_debug_gun_approach);
  if (log_level <= 0) return;
  const uint32_t player = g::ReadU32(base, kActiveView);
  if (player >= kMaxLocalPlayers) return;
  const char* path = old_path ? "old" : (usable ? "new" : "game");
  if (log_level >= 2) {
    static const Clock::time_point start = Clock::now();
    const double t_ms = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    REXLOG_INFO("cod3: gun curve player {} {} {}: t {:.1f} ms, frame {:.0f} ms, offset {:.4f}, target {:.4f}, step "
                "{:.5f}",
                player + 1, kWhichName[which], path, t_ms, frame_ms, f11.f64, f12.f64, f0.f64);
  }
  const auto now = Clock::now();
  Clock::time_point& since = g_log_since[which][player];
  if (now - since < std::chrono::seconds(1)) return;
  since = now;
  REXLOG_INFO("cod3: gun approach player {} {}: frame {:.0f} ms, q {:.4f}, share new {:.4f}, old {:.4f} ({})", player + 1,
              kWhichName[which], frame_ms, usable ? euler_share * kConsoleFrameMs / frame_ms : 0.0, share, euler_share,
              path);
}

}  // namespace

// Mid-function hooks (config/default.toml; cod3mp: mp/config/codmp.toml). Before the branch after the step's last
// multiply: SP 0x824373A0 (angles), 0x824377CC (position); cod3mp 0x82450760, 0x82450B9C.
void Cod3GunAnglesApproach(PPCRegister& f0, PPCRegister& f11, PPCRegister& f12, PPCRegister& f13, uint8_t* base) {
  Approach(kAngles, f0, f11, f12, f13, base);
}

void Cod3GunPositionApproach(PPCRegister& f0, PPCRegister& f11, PPCRegister& f12, PPCRegister& f13, uint8_t* base) {
  Approach(kPosition, f0, f11, f12, f13, base);
}
