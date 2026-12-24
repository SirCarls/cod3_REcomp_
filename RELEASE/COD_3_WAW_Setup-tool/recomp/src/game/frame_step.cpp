// cod3 - how much game time each drawn frame is worth, from the game's one clock (game_time.h). Both programs.
//
// The game's Com_ModifyMsec (0x825298D8, cod3mp 0x825445D0) turns a frame's real milliseconds into game milliseconds.
// Voices and music play in real time, so any time it loses leaves the scene behind its sound for good. It loses:
//  - a long frame's time past 100 ms (cod3mp: 1000 ms), so that one frame isn't one giant game step;
//  - in slow motion (timescale below 1) the part under a millisecond, every frame, with at least 1 ms given.
// This port runs the game in fixed steps (server_step.cpp, mp/server_step_mp.cpp), so a long frame is worth all of its
// time and as many ordinary steps run as that is. Without the steps (hz 0, cod3mp when not hosting) the game's rule
// stays.

#include <algorithm>
#include <cstdint>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

#include "game/client_look.h"
#include "game/game_time.h"
#include "game/guest.h"
#include "game/program.h"
#include "game/server_step.h"
#include "game/test_hold.h"

REXCVAR_DEFINE_BOOL(cod3_exact_game_clock, true, "cod3/Game",
                    "Keep the game's clock in step with its sound: a frame is worth all of its time however long it "
                    "took, and slow motion loses no parts of a millisecond. Off: they are lost, as the game does")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_debug_game_clock, false, "cod3/Debug",
                    "Log real time against the game's clock and its fixed steps every 5 seconds")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_INT32(cod3_debug_hitch_ms, 0, "cod3/Debug",
                     "Tests only: hold the game's main thread this long every 10 seconds, as a long hitch would")
    .range(0, 1900)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

#ifdef COD3_MP
#include "game/mp/mode_clock_mp.h"
#endif

REX_EXTERN(__imp__Com_ModifyMsec);

namespace {
namespace g = cod3::guest;

constexpr uint32_t kFixedTimeCvar = COD3_ADDR(0x829BAAF0, 0x82B36B60);  // cvar pointers: integer +0x20, float +0x1C
constexpr uint32_t kTimeScaleCvar = COD3_ADDR(0x829BAB0C, 0x82B36B7C);
constexpr uint32_t kCvarFloat = 0x1C;
constexpr uint32_t kCvarInteger = 0x20;
constexpr uint32_t kComFrameTime = COD3_ADDR(0x829C2518, 0x82B3E8FC);  // Com_Frame's Sys_Milliseconds reading
// Com_Frame's own stop: while this is set it gives the frame 0 ms, whatever Com_ModifyMsec answered. Each program reads
// it in two places (Com_Frame, the effects' update) and never writes it: a switch for the developers' tools.
constexpr uint32_t kFrameStopped = COD3_ADDR(0x82A2ABD0, 0x82BCC89C);
constexpr int kLongFrameMs = 100;  // longer frames are logged one by one (the campaign's own limit)

// Why a frame was given less than its real time, for the log.
const char* Named(timing::FrameKind kind) {
  switch (kind) {
    case timing::FrameKind::kLoadEnded: return " (a load ended in it)";
    case timing::FrameKind::kFirstPicture: return " (the level's first picture)";
    case timing::FrameKind::kFreeze: return " (a freeze)";
    default: return "";
  }
}

// Compares real time, the game's clock and the steps run (cod3_debug_game_clock).
class ClockReport {
 public:
  void Add(const timing::FrameTime& frame, int real_ms, int original_ms) {
    if (!REXCVAR_GET(cod3_debug_game_clock)) return;
    if (real_ms > kLongFrameMs)
      REXLOG_INFO("cod3: game clock: a {} ms frame: {} ms given{}", real_ms, frame.step_ms, Named(frame.kind));
    if (frame.kind != timing::FrameKind::kWhole) return;  // the totals compare only time that is the game's
    ++frames_;
    real_ms_ += real_ms;
    due_ms_ += real_ms * frame.time_scale;
    given_ms_ += frame.step_ms;
    original_ms_ += original_ms;
    if (real_ms_ - reported_ms_ < 5000) return;
    reported_ms_ = real_ms_;
    REXLOG_INFO("cod3: game clock: {} frames, real {} ms, timescale {:.2f}: due {:.1f} ms, given {} ms (off by "
                "{:+.1f}), the game's own rule {} ms (off by {:+.1f}); game time {} ms, fixed steps {} at {} a second",
                frames_, real_ms_, frame.time_scale, due_ms_, given_ms_, given_ms_ - due_ms_, original_ms_,
                original_ms_ - due_ms_, frame.game_ms - frame.step_ms, cod3::server_step::UpdatesTotal(),
                cod3::server_step::UpdateRate());
  }

 private:
  int64_t frames_ = 0, real_ms_ = 0, given_ms_ = 0, original_ms_ = 0, reported_ms_ = 0;
  double due_ms_ = 0.0;
};
ClockReport g_report;

cod3::TestHold g_hitch;

// Multiplayer's match rules have a clock of their own, which goes by the same frames.
void BeginRulesFrame([[maybe_unused]] uint8_t* base, [[maybe_unused]] const timing::FrameTime& frame) {
#ifdef COD3_MP
  cod3::ModeClock::Get().BeginFrame(base, frame);
#endif
}

}  // namespace

// int Com_ModifyMsec(int real_ms)
REX_HOOK_RAW(Com_ModifyMsec) {
  const int real_ms = ctx.r3.s32;
  cod3::ClientLook::Get().BeginFrame();
  g_hitch.Hold(REXCVAR_GET(cod3_debug_hitch_ms));  // falls into this frame's real time
  __imp__Com_ModifyMsec(ctx, base);
  const int original_ms = ctx.r3.s32;

  const uint32_t fixed_time = g::ReadU32(base, kFixedTimeCvar);
  const uint32_t time_scale_cvar = g::ReadU32(base, kTimeScaleCvar);
  const double time_scale = time_scale_cvar ? double(g::ReadF32(base, time_scale_cvar + kCvarFloat)) : 0.0;
  const bool frame_stopped = g::ReadU32(base, kFrameStopped) != 0;
  const bool game_paused = original_ms == 0 || frame_stopped;
  const bool fixed = fixed_time && g::ReadU32(base, fixed_time + kCvarInteger) != 0;
  // Above 1 is the intro skip's fast-forward, which is meant to outrun the sound.
  const bool ordinary = time_scale > 0.0 && time_scale <= 1.0;
  const bool exact = REXCVAR_GET(cod3_exact_game_clock) && cod3::server_step::RunsFixedSteps();
  if (game_paused || fixed || !ordinary || !exact) {
    const int step_ms = frame_stopped ? 0 : original_ms;
    const int play_ms = fixed || time_scale <= 1.0 ? step_ms : std::min(real_ms, step_ms);
    BeginRulesFrame(base, cod3::GameTime().BeginOwnFrame(step_ms, play_ms));
    cod3::server_step::NoteEmptyFrame(false);
    return;
  }

  const bool slow_motion = time_scale < 1.0;
  const timing::FrameTime frame =
      cod3::GameTime().BeginFrame(g::ReadS32(base, kComFrameTime), real_ms, time_scale, slow_motion);
  cod3::server_step::NoteEmptyFrame(frame.step_ms == 0);
  BeginRulesFrame(base, frame);
  g_report.Add(frame, real_ms, original_ms);
  ctx.r3.s64 = frame.step_ms;
}
