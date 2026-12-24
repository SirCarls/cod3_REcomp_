// cod2 - the frame rate: the guest vblank and the frame limit. [acct2-cod2]
//
// The Xbox 360's Direct3D waits for a vblank before it shows each frame (the
// Swap 0x820A7F98 passes the device's interval to VdSwap). At the video mode's
// 60 Hz that is a hidden 60 fps cap, and a frame just over 16.7 ms waits for
// the next vblank (30 fps for that frame). The port runs the guest vblank at
// 1000 Hz, as Call of Duty 3's does (owner 2026-11-07: every game free of the
// 360's limits), so the wait never holds a frame back by more than a
// millisecond, and paces the frames itself:
//
//   cod2_max_fps  0-1000, default 60: before each Com_Frame (0x8233CEF8) the
//                 host waits until the next frame is due (a sleep, then yields
//                 for the last 1.5 ms). 0: no limit.
//
// Why 60 for now: the player's movement steps by each frame's time (Pmove
// 0x82469C18, at most 66 ms a step), so jump heights and speeds change with
// the frame rate (the PC's "125/250/333 fps jumps"). The fixed movement step
// (cod2_move_hz, PLAN.md decision 5, 11-12) makes them the same at any rate;
// the default then becomes 0. The game's own com_maxfps (campaign default 0,
// 0-1000, in whole milliseconds, so 60 there is 62.5 fps) still applies too.
// The game's clock is real time at every rate (the server's fixed 50 ms
// steps; runs 20261107-190000 to -191442).
//
// Both programs: the campaign's Com_Frame is 0x8233CEF8, cod2mp's 0x82368E00
// (the decompile, dev/waw-decomp/cod2_360/mp). cod2mp's own com_maxfps
// defaults to 85 (11 ms, 90.9 fps), so there the port's 60 is the limit too.

#include "game/frame_rate.h"

#include <algorithm>
#include <chrono>
#include <cmath>    // [acct2-main] 2026-11-28 cod2_stick_turn_subms
#include <cstdint>
#include <cstring>  // [acct2-main] 2026-11-28 cod2_stick_turn_subms
#include <string>
#include <thread>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

#include "game/frame_time.h"

#ifdef _WIN32
#include <windows.h>
#endif

REXCVAR_DEFINE_INT32(cod2_max_fps, 60, "cod2/Display",
                     "Frame limit, frames a second (0: none). 60 until the fixed movement step "
                     "keeps jumps the same at any rate")
    .range(0, 1000);
// [acct2-main] 2026-11-28 (owner 14:26 "you should be able to run any of these at any framerate without problems"): the
// stick's turn by each frame's real time, as Call of Duty 3's cod3_server_client_subms_dt and World at War's
// waw_stick_turn_subms. The game's frame time is whole milliseconds (Com_Frame's msec), so at 144 fps its frames are
// 7, 7, 7, 6 ms and the right stick's turn (CL_GamepadMove gives the aim assist's update deltaTime = msec x 0.001)
// jolts by a seventh from frame to frame while the pictures come evenly: a quarter at 240 fps, a third at 300.
REXCVAR_DEFINE_BOOL(cod2_stick_turn_subms, true, "cod2",
                    "The right stick's turn (and the aim assist's pull) by each frame's real time to a fraction of a "
                    "millisecond, so the view turns evenly at any frame rate; over time it adds up to the game's own "
                    "milliseconds. Every player's stick in split screen. Off: the game's whole milliseconds (up to a "
                    "third more or less from one frame to the next above 144 fps)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_INT32(cod2_debug_stick_time, 0, "cod2/Debug",
                     "Debug: every this many seconds, how far the stick's frame time was from each frame's real time "
                     "with the game's whole milliseconds and with cod2_stick_turn_subms (0: off)");

namespace cod2::frame_rate {

namespace {

using Clock = std::chrono::steady_clock;

// Sleeps can wake up to about a millisecond late, so the last stretch before
// a frame is due is waited out by yielding instead.
constexpr auto kSpinMargin = std::chrono::microseconds(1500);

Clock::time_point g_next_frame{};  // when the next frame may start
int g_paced_fps = 0;               // the limit g_next_frame was planned with

#ifdef _WIN32
// A high-resolution waitable timer (Windows 10 1803 and later) wakes within a
// fraction of a millisecond whatever the system timer's tick is; nullptr on
// older Windows, which then yields the whole wait.
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif
HANDLE LimiterTimer() {
  static const HANDLE timer = CreateWaitableTimerExW(
      nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_MODIFY_STATE | SYNCHRONIZE);
  return timer;
}
#endif

// Sleeps about `d` (WaitUntil yields through the last stretch).
void SleepFor(Clock::duration d) {
#ifdef _WIN32
  if (HANDLE timer = LimiterTimer()) {
    LARGE_INTEGER due;  // relative, in 100 ns units
    due.QuadPart = -std::max<int64_t>(
        1, std::chrono::duration_cast<std::chrono::nanoseconds>(d).count() / 100);
    if (SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE))
      WaitForSingleObject(timer, INFINITE);
  }
#else
  std::this_thread::sleep_for(d);
#endif
}

void WaitUntil(Clock::time_point deadline) {
  for (;;) {
    const auto now = Clock::now();
    if (now >= deadline) return;
    const auto left = deadline - now;
    if (left > kSpinMargin)
      SleepFor(left - kSpinMargin);
    else
      std::this_thread::yield();
  }
}

// "1000.000000" -> "1000".
std::string ShortNumber(std::string text) {
  if (text.find('.') != std::string::npos) {
    while (!text.empty() && text.back() == '0') text.pop_back();
    if (!text.empty() && text.back() == '.') text.pop_back();
  }
  return text;
}

// [acct2-main] 2026-11-28 cod2_stick_turn_subms (see its definition). Each frame's real time is from one frame start
// to the next (BeginFrame, right after the frame limit's wait, so it is the limiter's even spacing); the stick's
// deltaTime is scaled from the game's whole milliseconds to it. The difference between the two clocks is carried from
// frame to frame and kept within a millisecond either way, so over any stretch the stick turns as far as the game's
// own milliseconds would have turned it. A frame after one without a stick update (a menu, a load) or after a hitch
// longer than 250 ms takes the game's own time. Every local player's update in one frame gets the same factor (split
// screen). Only the main thread runs these. (World at War's waw_hooks.cpp has the same.)
namespace stick_time {
Clock::time_point g_start{}, g_prev_start{};  // this frame's start and the last one's
uint64_t g_frame = 0;                         // frames started
uint64_t g_scaled_frame = ~0ull;              // the frame g_factor was worked out for
uint64_t g_used_frame = ~0ull;                // the last frame that asked for the stick's time
double g_carry_ms = 0.0;                      // the real time less the game's, carried (within +-1 ms)
double g_factor = 1.0;
struct Window {                               // cod2_debug_stick_time
  Clock::time_point since{};
  uint64_t frames = 0;
  double game_ms = 0.0, ours_ms = 0.0, real_ms = 0.0, game_off = 0.0, ours_off = 0.0;
} g_window;

void FrameStart(Clock::time_point now) {
  g_prev_start = g_start;
  g_start = now;
  ++g_frame;
}

void Note(double game_ms, double ours_ms, double real_ms) {
  const int32_t every = REXCVAR_GET(cod2_debug_stick_time);
  if (every <= 0) return;
  Window& w = g_window;
  if (w.since == Clock::time_point{}) w.since = g_start;
  ++w.frames;
  w.game_ms += game_ms;
  w.ours_ms += ours_ms;
  w.real_ms += real_ms;
  w.game_off = std::max(w.game_off, std::fabs(game_ms - real_ms));
  w.ours_off = std::max(w.ours_off, std::fabs(ours_ms - real_ms));
  if (g_start - w.since < std::chrono::seconds(every)) return;
  const double mean = w.real_ms / double(w.frames);
  REXLOG_INFO("cod2: stick time: {} frames, {:.2f} ms a frame; the game's ms {:.0f}, ours {:.1f}, real {:.1f}; a "
              "frame's time off its real time by up to {:.2f} ms ({:.0f} %) with the game's, {:.2f} ms ({:.0f} %) "
              "with cod2_stick_turn_subms {}",
              w.frames, mean, w.game_ms, w.ours_ms, w.real_ms, w.game_off, 100.0 * w.game_off / mean, w.ours_off,
              100.0 * w.ours_off / mean, REXCVAR_GET(cod2_stick_turn_subms) ? "on" : "off");
  w = Window{};
  w.since = g_start;
}

// The stick's deltaTime (seconds; the game's msec x 0.001) for this frame
float Scaled(float delta_time) {
  const double game_ms = double(delta_time) * 1000.0;
  const double msec = std::round(game_ms);
  if (msec < 1.0 || msec > 250.0 || std::fabs(game_ms - msec) > 0.01) return delta_time;  // not whole ms: as it is
  if (g_scaled_frame != g_frame) {  // the frame's first stick update
    const double real_ms = std::chrono::duration<double, std::milli>(g_start - g_prev_start).count();
    double frame_ms = msec;
    if (g_used_frame + 1 != g_frame || g_prev_start == Clock::time_point{} || real_ms <= 0.0 || real_ms > 250.0) {
      g_carry_ms = 0.0;  // the first frame after a pause in the stick's updates, a load or a hitch: the game's time
    } else {
      const double before = g_carry_ms;
      g_carry_ms = std::clamp(g_carry_ms + real_ms - msec, -0.999, 0.999);
      frame_ms = msec + (g_carry_ms - before);  // the real time, unless the carry is at its limit
    }
    g_factor = (REXCVAR_GET(cod2_stick_turn_subms) && frame_ms > 0.0) ? frame_ms / msec : 1.0;
    g_scaled_frame = g_frame;
    Note(msec, msec * g_factor, real_ms);
  }
  g_used_frame = g_frame;
  return float(double(delta_time) * g_factor);
}

// The input's deltaTime (its first float, guest memory, big-endian) by Scaled
void ScaleInput(uint8_t* base, uint32_t input) {
  uint32_t bits;
  std::memcpy(&bits, base + input, sizeof(bits));
  bits = __builtin_bswap32(bits);
  float delta_time;
  std::memcpy(&delta_time, &bits, sizeof(delta_time));
  const float scaled = Scaled(delta_time);
  if (scaled == delta_time) return;
  std::memcpy(&bits, &scaled, sizeof(bits));
  bits = __builtin_bswap32(bits);
  std::memcpy(base + input, &bits, sizeof(bits));
}
}  // namespace stick_time

}  // namespace

void ApplyGpuDefaults() {
  static bool logged = false;
  if (!rex::cvar::GetFlagInfo("guest_vblank_rate")) return;
  // Only while nobody chose a rate: a later call finds the source kRuntime and
  // leaves it alone, and a rate from the command line or cod2.toml stays.
  if (rex::cvar::GetFlagSource("guest_vblank_rate") == rex::cvar::Source::kDefault)
    rex::cvar::SetFlagByName("guest_vblank_rate", "1000");
  if (logged) return;
  logged = true;
  const int max_fps = REXCVAR_GET(cod2_max_fps);
  REXLOG_INFO("cod2: guest vblank {} Hz (the 360's is 60), frame limit {}",
              ShortNumber(std::string(rex::cvar::GetFlagByName("guest_vblank_rate"))),
              max_fps > 0 ? std::to_string(max_fps) + " fps (cod2_max_fps)" : std::string("none"));
}

void BeginFrame() {
  const int max_fps = std::clamp(REXCVAR_GET(cod2_max_fps), 0, 1000);
  if (max_fps <= 0) {
    g_paced_fps = 0;
    g_next_frame = {};
    stick_time::FrameStart(Clock::now());  // [acct2-main] 2026-11-28 cod2_stick_turn_subms: the frame's real time
    return;
  }
  const auto period = std::chrono::duration_cast<Clock::duration>(
      std::chrono::duration<double>(1.0 / max_fps));
  const auto now = Clock::now();
  // Start over (no catch-up burst) on the first frame, after the limit
  // changed, and after a frame that ran more than one period late (a level
  // load, the window dragged).
  if (g_paced_fps != max_fps || g_next_frame == Clock::time_point{} || now > g_next_frame + period)
    g_next_frame = now;
  g_paced_fps = max_fps;
  if (now < g_next_frame) WaitUntil(g_next_frame);
  g_next_frame += period;
  stick_time::FrameStart(Clock::now());  // [acct2-main] 2026-11-28 cod2_stick_turn_subms: the frame's real time
}

}  // namespace cod2::frame_rate

#if defined(COD2_MP)

// cod2mp's Com_Frame, once a frame on the game's main thread: the frame
// limit, then the frame (cod2mp has no frame-time test).
REX_EXTERN(__imp__sub_82368E00);
REX_HOOK_RAW(sub_82368E00) {
  cod2::frame_rate::BeginFrame();
  __imp__sub_82368E00(ctx, base);
}

// [acct2-main] 2026-11-28 cod2_stick_turn_subms: the aim assist's update (input r3, output r4), called once a usercmd
// for each local player by CL_GamepadMove 0x8241B858 (its only caller, right after CL_MouseMove in CL_CreateCmd);
// the input's first float is deltaTime (cls.frametime x 0.001).
REX_EXTERN(__imp__sub_8246BC30);
REX_HOOK_RAW(sub_8246BC30) {
  cod2::frame_rate::stick_time::ScaleInput(base, ctx.r3.u32);
  __imp__sub_8246BC30(ctx, base);
}

#else

// Com_Frame, once a frame on the game's main thread: the frame limit, then
// the frame itself (timed for cod2_debug_frame_time, game/frame_time.h).
REX_EXTERN(__imp__sub_8233CEF8);
REX_HOOK_RAW(sub_8233CEF8) {
  cod2::frame_rate::BeginFrame();
  const int64_t timed = cod2::frame_time::FrameStart();
  __imp__sub_8233CEF8(ctx, base);
  cod2::frame_time::FrameEnd(timed);
}

// [acct2-main] 2026-11-28 cod2_stick_turn_subms: the aim assist's update (input r3, output r4), called once a usercmd
// for each local player by CL_GamepadMove 0x8242C410 (its only caller, right after CL_MouseMove 0x8242B4D0 in
// CL_CreateCmd 0x8242C6B8); the input's first float is deltaTime (cls.frametime x 0.001, stored at 0x8242C678); the
// update turns the view by the stick (pitch +4, yaw +12 copied to the output first) and the aim assist's pulls by it.
REX_EXTERN(__imp__sub_82472108);
REX_HOOK_RAW(sub_82472108) {
  cod2::frame_rate::stick_time::ScaleInput(base, ctx.r3.u32);
  __imp__sub_82472108(ctx, base);
}

#endif  // COD2_MP
