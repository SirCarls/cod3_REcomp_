// cod3mp - the stick turns the view for all of a long frame.
//
// CL_CreateNewCommands (0x8252C9E0) takes the client frame's milliseconds since its last usercmd and cuts them to 100,
// so below 10 fps CL_MouseMove turns the view by less time than passed: half speed at 5 fps. The movement of the same
// usercmd is not cut (Pmove runs a usercmd of up to a second in short pieces). Here CL_CreateCmd (0x8252C7A8), which
// reads the milliseconds, gets all of them. The campaign cuts a long frame into several usercmds instead
// (game/server_step.cpp, cod3_server_cmd_split).
// A split screen counts the time once, at its first player; the others read the same number, which stays right.

#include <cmath>
#include <cstdint>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

#include "game/game_time.h"
#include "game/guest.h"

REXCVAR_DEFINE_BOOL(cod3mp_debug_stick_turn, false, "cod3/Debug",
                    "Log every 5 seconds how fast the first player's view turned while it turned: the same at every "
                    "frame rate when no time is lost")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REX_EXTERN(__imp__CL_CreateNewCommands);
REX_EXTERN(__imp__CL_CreateCmd);

namespace {
namespace g = cod3::guest;

constexpr uint32_t kComFrameTime = 0x82B3E8FC;
constexpr uint32_t kClientFrameMsec = 0x82B40CBC;
constexpr uint32_t kClientOldFrameTime = 0x82B40C9C;  // the com frame time at the last usercmd
constexpr uint32_t kLocalClient = 0x82BCBE9C;         // the local player the client code is working on
constexpr uint32_t kViewYaw = 0x82C2F378;             // the first local player's view yaw, in degrees
constexpr uint32_t kLocalClientSize = 0x18D0;         // the next player's is this far on
constexpr int kGamesLongestUsercmdMs = 100;

// The usercmd being made.
struct Usercmd {
  int real_ms = 0;   // since the last one; 0 when this player doesn't count them, or after a load
  bool cut = false;  // the game cuts them to 100
};
Usercmd g_usercmd;

// The turn rate while turning, for the tests (cod3mp_debug_stick_turn).
class TurnReport {
 public:
  void Add(double degrees, const Usercmd& usercmd) {
    if (!REXCVAR_GET(cod3mp_debug_stick_turn) || usercmd.real_ms <= 0) return;
    since_report_ms_ += usercmd.real_ms;
    if (degrees != 0.0) {
      degrees_ += std::abs(degrees);
      turning_ms_ += usercmd.real_ms;
      if (usercmd.cut) ++long_usercmds_;
    }
    if (since_report_ms_ < 5000) return;
    since_report_ms_ = 0;
    const double degrees_a_second = turning_ms_ ? degrees_ * 1000.0 / double(turning_ms_) : 0.0;
    REXLOG_INFO("cod3mp: stick turn: {:.1f} degrees in {} ms of turning ({:.1f} a second); {} of those usercmds were "
                "longer than the game's {} ms",
                degrees_, turning_ms_, degrees_a_second, long_usercmds_, kGamesLongestUsercmdMs);
  }

 private:
  double degrees_ = 0.0;  // since the start, so the last line is the whole run's
  int64_t turning_ms_ = 0, long_usercmds_ = 0, since_report_ms_ = 0;
};
TurnReport g_turn_report;

}  // namespace

REX_HOOK_RAW(CL_CreateNewCommands) {
  const int since_last_ms = g::ReadS32(base, kComFrameTime) - g::ReadS32(base, kClientOldFrameTime);
  // Longer than the clock gives any frame: a load, not a frame.
  const bool a_frame = since_last_ms > 0 && since_last_ms <= timing::GameClock::kLongestFrameMs;
  g_usercmd.real_ms = a_frame ? since_last_ms : 0;
  g_usercmd.cut = g_usercmd.real_ms > kGamesLongestUsercmdMs;
  __imp__CL_CreateNewCommands(ctx, base);
  g_usercmd = Usercmd{};
}

REX_HOOK_RAW(CL_CreateCmd) {
  if (g_usercmd.cut) g::WriteU32(base, kClientFrameMsec, uint32_t(g_usercmd.real_ms));
  const uint32_t yaw_at = kViewYaw + g::ReadU32(base, kLocalClient) * kLocalClientSize;
  const double yaw_before = g::ReadF32(base, yaw_at);
  __imp__CL_CreateCmd(ctx, base);
  g_turn_report.Add(std::remainder(double(g::ReadF32(base, yaw_at)) - yaw_before, 360.0), g_usercmd);
}
