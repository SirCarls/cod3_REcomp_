// cod3 - raw mouse aim (see mouse_look.h).

#include "game/mouse_look.h"
#include "game/qte_actions.h"

#include <algorithm>
#include <atomic>  // [acct2-main] 2026-11-28 cod3_debug_turn_trace
#include <cmath>
#include <cstring>  // [mousehz M2] the video driver's name
#include <mutex>    // [mousehz M2] the acceleration's speed meter
#include <string_view>  // [rexglue-native thread2] 2026-12-07 KeepMouseResampleOn's change callback

#include <SDL3/SDL_timer.h>  // [mousehz M2] SDL_GetTicksNS: the clock of SDL's event timestamps
#include <SDL3/SDL_video.h>  // [mousehz M2] SDL_GetCurrentVideoDriver: X11's timestamps are its server's milliseconds

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>  // [acct2-main] 2026-11-28 cod3_debug_turn_trace
#include <rex/system/kernel_state.h>

#include "game/addresses.h"
#include "game/aim_sensitivity.h"  // [claude-9b] sensitivity per weapon
#include "f2/f2_accel.h"  // [f2-menus] 2026-11-11 mouse acceleration and the sensitivity randomizer, inside the game only
#include "game/guest.h"
#include "game/keybinds/binds.h"  // [acct2-bro] 2026-11-29 KeyboardClient: whose view the mouse turns
#include "game/mouse_test.h"  // [rexglue-native thread2 mousehz] cod3_test_hitch_ms (the hook below)
#include "game/turn_time.h"  // [acct2-main] 2026-11-28 the game's own turn by the frame's real time (the hook below)

REXCVAR_DEFINE_BOOL(cod3_raw_mouse, true, "cod3/Mouse",
                    "Aim with the mouse directly (raw input, World at War style) instead of "
                    "emulating the right stick");
REXCVAR_DEFINE_DOUBLE(cod3_sensitivity, 5.0, "cod3/Mouse",
                      "Mouse sensitivity on the World at War scale (WaW default 5)")
    .range(0.01, 100.0);
REXCVAR_DEFINE_DOUBLE(cod3_m_yaw, 0.022, "cod3/Mouse", "Degrees of yaw per mouse count at sensitivity 1")
    .range(-1.0, 1.0);
REXCVAR_DEFINE_DOUBLE(cod3_m_pitch, 0.022, "cod3/Mouse",
                      "Degrees of pitch per mouse count at sensitivity 1")
    .range(-1.0, 1.0);
REXCVAR_DEFINE_BOOL(cod3_invert_mouse, false, "cod3/Mouse", "Invert vertical mouse look");
REXCVAR_DEFINE_DOUBLE(cod3_zoom_sensitivity, 1.0, "cod3/Mouse",
                      "Extra multiplier while aiming down sights (on top of the FOV ratio)")
    .range(0.05, 4.0);
// [claude-9b] Owner 2026-10-26: "Horizontal and vertical sensitivity sliders should only effect
// controller's sense. Make a new slider for mouse and keyboard that's independent from those two."
// The mouse has cod3_sensitivity (F2 > Controls, Pause > Options > AIM); the game's two rows are
// the controller's. True brings back the earlier behavior (both rows scaled the mouse too).
REXCVAR_DEFINE_BOOL(cod3_mouse_game_sensitivity, false, "cod3/Mouse",
                    "Also scale the mouse by the game's Horizontal / Vertical sensitivity rows "
                    "(the controller's). Off: the mouse uses only its own sensitivity");

// [claude-9b-think] 2026-10-29 UNTESTED (owner 11:35: "the way you turn with kbm now has some judder"; his settings:
// no frame rate limit, 585 fps in the log, a 240 Hz display, tearing allowed). The window thread hands the mouse's
// motion over in batches, as often as it runs its event loop. Every count was applied at the next usercmd, so above
// that rate some game frames turned by nothing and the next by a whole batch: an uneven turn in every displayed
// frame. With this on, each batch is spread over the time since the batch before (at most 8 ms), and a usercmd takes
// the motion up to "now less one batch interval" (on average, at most 8 ms). Every frame then turns by its own share,
// at any frame rate. The total turn is unchanged (every count is applied); the cost is up to one batch interval of delay.
// [claude-9b] 2026-11-02: on by default (the owner confirmed the smoother turning).
// [rexglue-native thread2] 2026-12-07 always on (owner: the F2 menu "shouldn't even mention" it): no player setting is
// left; false counts only from the command line or the environment (a test's A/B). KeepMouseResampleOn below.
REXCVAR_DEFINE_BOOL(cod3_mouse_resample, true, "cod3/Mouse",
                    "Even mouse turning at high frame rates: the mouse's motion is spread over the time it arrived in, "
                    "so every frame turns by its share (up to a few milliseconds later). Always on; false only from "
                    "the command line or the environment, for a test's A/B (each frame then takes what arrived since "
                    "the last one)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

// [acct2-main] 2026-11-28 test only: the first N calls of CL_AdjustAngles (the turn keys) and CL_MouseMove (the stick,
// game/aim_sensitivity.cpp) that turned the view, one line each (the local player, the frame's msec and real time,
// the scale, the game's own yaw and pitch change and what was applied), to measure how evenly the view turns from
// frame to frame (game/turn_time.h). 0: off.
REXCVAR_DEFINE_INT32(cod3_debug_turn_trace, 0, "cod3/Debug",
                     "Log the first N view turns by the stick and the turn keys (frame time, scale, the change in the "
                     "view angles)")
    .range(0, 1000000)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

// [rexglue-native thread2 mousehz] 2026-12-01 proof switches (test only; helpers/mousehz/MOUSEHZ.md M2, M8, M9): true
// brings back the behavior before each fix, for an A/B in one run. Each is one for the whole screen: only one player
// has the mouse (cod3_kbm_player), and the fixes act on whoever that is (M8's remainder is kept per local player).
REXCVAR_DEFINE_BOOL(cod3_debug_mouse_event_time_old, false, "cod3/Debug",
                    "Test: mouse acceleration and the sensitivity randomizer time each event by when the window "
                    "thread handled it (before 2026-12-01), not by the event's own timestamp")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_debug_mouse_yaw_absolute_old, false, "cod3/Debug",
                    "Test: the mouse's turn is added to the view angles as a plain float sum (before 2026-12-01): "
                    "after many turns small changes are rounded off")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_debug_mouse_unassigned_keep_old, false, "cod3/Debug",
                    "Test: in split screen with no player on the keyboard and mouse, the mouse's motion waits (before "
                    "2026-12-01) and turns the next player to take it all at once")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DECLARE(bool, mnk_mode);

namespace cod3 {

namespace {
// "In gameplay" means the guest built a usercmd recently. The window has to
// ride out frame hitches (a new shader compiling when you flick to a new part
// of the level can stall a frame for a few hundred ms): if the mouse were let
// go during a hitch, the motion in that time would be lost and fast flicks
// would come up short whenever the frame rate dips. Menus and loading screens
// stop usercmds for much longer than this.
constexpr int64_t kInGameWindowNs = 1'500'000'000;

// [mousehz M2] The acceleration's state: the events' clock and the speed meter (f2/f2_accel.h), shared by every
// thread that hands motion over (the window's, an SDL event filter's, the stick battle test's), under one lock.
std::mutex g_accel_mutex;
mouse_time::EventClock g_event_clock;
f2::accel::SpeedMeter g_speed_meter;

bool VideoDriverIsX11() {
  static std::atomic<int> x11{-1};  // -1: not asked yet
  int v = x11.load(std::memory_order_relaxed);
  if (v < 0) {
    const char* name = SDL_GetCurrentVideoDriver();
    v = name && std::strcmp(name, "x11") == 0 ? 1 : 0;
    if (name) x11.store(v, std::memory_order_relaxed);
  }
  return v == 1;
}

// [mousehz M8] What float rounding left out of each local player's view angles (mouse_time::AddKeepingRemainder);
// guest thread. ClearPending (the mouse taken or let go) asks for it to be dropped.
struct AngleRemainder {
  double pitch = 0.0, yaw = 0.0;
};
AngleRemainder g_remainder[4];
std::atomic<bool> g_remainder_reset{false};
}

MouseLook& MouseLook::Get() {
  static MouseLook instance;
  return instance;
}

// [rexglue-native thread2] 2026-12-07 cod3_mouse_resample is always on (owner: the F2 menu "shouldn't even mention"
// it). Why this way, not a one-time settings-version fix: that would put one saved "false" back to true once, but the
// setting can be set false again later (the game's Options row, the ~ console, F2's DVARS page, cod3mp taking
// cod3.toml's line).
// So: a "false" from the settings file is put back to true at every start, and a "false" set while the game runs
// (every runtime route ends in SetFlagByName, source kRuntime) is put back at once by a change callback, so the setting
// reads true wherever it is shown. A false from the command line or the environment (REX_COD3_MOUSE_RESAMPLE) stays:
// that is a test's A/B switch (devrun.py --set, helpers/mousehz MOUSEHZ.md), never saved (the SDK keeps those
// values one-off). Nothing is saved here: the settings file's line is overruled at every start, and the next save of
// the settings writes true.
void KeepMouseResampleOn() {
  constexpr const char* kName = "cod3_mouse_resample";
  const auto is_test_switch = [](rex::cvar::Source source) {
    return source == rex::cvar::Source::kCommandLine || source == rex::cvar::Source::kEnvironment;
  };
  if (!REXCVAR_GET(cod3_mouse_resample)) {
    if (is_test_switch(rex::cvar::GetFlagSource(kName))) {
      REXLOG_INFO("cod3: cod3_mouse_resample false from the command line or the environment: the mouse's motion is "
                  "not spread over its time in this run (a test's A/B)");
    } else {
      rex::cvar::SetFlagByName(kName, "true");
      REXLOG_INFO("cod3: cod3_mouse_resample false in the settings file is ignored: even mouse turning is always on");
    }
  }
  static bool callback_registered = false;  // the program calls this once; a second call adds no second callback
  if (callback_registered) return;
  callback_registered = true;
  // Runs with the settings registry's (recursive) lock held, on the thread that changed the setting; setting it again
  // from here calls this callback once more with "true", which does nothing.
  rex::cvar::RegisterChangeCallback(kName, [is_test_switch](std::string_view name, std::string_view value) {
    if (value != "false" || is_test_switch(rex::cvar::GetFlagSource(name))) return;
    rex::cvar::SetFlagByName(name, "true");
    REXLOG_INFO("cod3: cod3_mouse_resample stays true: even mouse turning is always on (a test's A/B: "
                "--cod3_mouse_resample=false on the command line)");
  });
}

bool MouseLook::Enabled() {
  return REXCVAR_GET(cod3_raw_mouse) && REXCVAR_GET(mnk_mode);
}

namespace {
// The profile's Invert aim now (the controls settings are in guest memory
// from the start), else as last seen while aiming.
bool GameInvertsAim(const std::atomic<bool>& last_seen) {
  auto* ks = rex::system::kernel_state();
  if (uint8_t* base = ks && ks->memory() ? ks->memory()->virtual_membase() : nullptr)
    return guest::ReadU8(base, addr::controls::kSettings + addr::controls::kInvertAim) != 0;
  return last_seen.load(std::memory_order_relaxed);
}
}  // namespace

bool MouseLook::MouseInverted() {
  return REXCVAR_GET(cod3_invert_mouse) != GameInvertsAim(Get().game_invert_);
}

void MouseLook::SetMouseInverted(bool inverted) {
  rex::cvar::SetFlagByName("cod3_invert_mouse", inverted != GameInvertsAim(Get().game_invert_) ? "true" : "false");
}

void MouseLook::AddDelta(float dx, float dy) { AddDeltaAt(dx, dy, 0); }

void MouseLook::AddDeltaAt(float dx, float dy, uint64_t sdl_timestamp_ns) {
  qte::AddMouse(dx, dy);  // the cursor of stick battle actions (game/qte_actions.h)
  // [f2-menus] 2026-11-11 (owner 03:05: "This will be needed within cod3 as well. Same goes for raw accel") mouse
  // acceleration and the sensitivity randomizer inside the game (f2_accel, f2_sens_random; both off by default, and
  // then this changes nothing): this event's counts with the time since the event before it, as a driver would see
  // them, so the game's frame rate has no part in it (owner 03:24: "FPS cannot affect mouse input."). Before the
  // game's own sensitivity; the stick battle cursor above keeps the mouse's own counts.
  // [rexglue-native thread2 mousehz M2] 2026-12-01 (helpers/mousehz/MOUSEHZ.md M2): the time was when this thread
  // handled the event, so a burst handled at once looked instant and the curve changed with the polling rate and the
  // event loop's batching. Now the event's own timestamp (mouse_time::EventClock) and the speed of its 1 ms bucket of
  // device time (f2::accel::SpeedMeter): the same curve at 125 Hz to 16 kHz, at any frame rate. The randomizer gets
  // the event's age, so its multiple is the one of the event's moment.
  if (REXCVAR_GET(cod3_debug_mouse_event_time_old)) {  // proof switch: the time as this thread saw it
    thread_local Clock::time_point accel_last{};
    const Clock::time_point accel_now = Clock::now();
    const double ms = accel_last == Clock::time_point{}
                          ? 0.0
                          : std::chrono::duration<double, std::milli>(accel_now - accel_last).count();
    accel_last = accel_now;
    f2::accel::Apply(&dx, &dy, ms);
  } else {
    const uint64_t now = SDL_GetTicksNS();
    const bool x11 = VideoDriverIsX11();
    std::lock_guard lock(g_accel_mutex);
    int64_t at_ns = 0, age_ns = 0;
    g_event_clock.Read(sdl_timestamp_ns, now, x11, &at_ns, &age_ns);
    const f2::accel::SpeedSample speed = g_speed_meter.Add(dx, dy, at_ns);
    f2::accel::ApplyMeasured(&dx, &dy, speed, double(age_ns) / 1.0e6);
  }
  motion_.Add(dx, dy, Clock::now().time_since_epoch().count(), REXCVAR_GET(cod3_mouse_resample));
}

void MouseLook::ClearPending() {
  motion_.Clear();
  g_remainder_reset.store(true, std::memory_order_relaxed);  // [mousehz M8]
}

bool MouseLook::WantsCapture() const {
  if (!Enabled()) return false;
  int64_t now = Clock::now().time_since_epoch().count();
  // A stick battle action keeps the mouse even if the game stopped building
  // usercmds meanwhile (the mouse is its stick, game/qte_actions.h).
  // [mousehitch] 2026-12-07 left gameplay = 1.5 s without a usercmd while the game kept running (2 beats); a stall
  // (no beats) keeps the mouse, up to kHangNs of silence (a hang: let go as before).
  const int64_t last_cmd = last_guest_tick_ns_.load(std::memory_order_relaxed);
  const bool recent = now - last_cmd < kInGameWindowNs;
  const bool game_moved_on = beats_since_cmd_.load(std::memory_order_relaxed) >= kBeatsToLeave;
  const int64_t last_sign = std::max(last_cmd, last_beat_ns_.load(std::memory_order_relaxed));
  const bool hung = now - last_sign >= kHangNs;
  return ((recent || !game_moved_on) && !hung) || qte::MouseOwnsView();
}

void MouseLook::SetViewFov(float fov, float base_fov) {
  zoom_ratio_.store(static_cast<float>(inputkit::mouse::ZoomRatio(fov, base_fov)), std::memory_order_relaxed);
}

// [rexglue-native thread2 turretaim] 2026-12-07 SetTakeTime's time (0: now).
static std::atomic<int64_t> g_take_time_ns{0};
void MouseLook::SetTakeTime(int64_t ns) { g_take_time_ns.store(ns, std::memory_order_relaxed); }

void MouseLook::ApplyToGuest(uint8_t* base) {
  // [rexglue-native thread2 turretaim] cod3_server_cmd_split: a usercmd between two updates takes the motion up to its
  // part of the frame's time; never before the last take (the queue takes forward only)
  const int64_t real_now = Clock::now().time_since_epoch().count();
  const int64_t asked = g_take_time_ns.load(std::memory_order_relaxed);
  const int64_t last = last_guest_tick_ns_.load(std::memory_order_relaxed);
  const int64_t now = asked > 0 ? std::clamp(asked, last, real_now) : real_now;
  const int64_t prev = last_guest_tick_ns_.exchange(now, std::memory_order_relaxed);
  const uint32_t beats = beats_since_cmd_.exchange(0, std::memory_order_relaxed);  // [mousehitch]

  // Keyboard/mouse drives local player 1 only; pads drive the others.
  // [input-port] 2026-11-24 BUG FIX: asked before the motion is taken. In cod3mp's split screen the game builds a
  // usercmd (and calls CL_AdjustAngles) for each local player in turn; before, the calls for players 2-4 took the
  // waiting motion and then dropped it here, so player 1 turned by only a share of the mouse's motion (about a half
  // with two players, a quarter with four), and unevenly.
  const uint32_t local = guest::ReadU32(base, addr::kActiveLocalClient);
  if (g_remainder_reset.exchange(false, std::memory_order_relaxed))
    for (auto& r : g_remainder) r = AngleRemainder{};
  // [acct2-bro] 2026-11-29 the keyboard and mouse's player (binds::KeyboardClient, cod3_kbm_player): player 1 by
  // default as before, the campaign's one player; in split screen whoever plays their controller, else no one.
  const uint32_t kbm_client = binds::KeyboardClient(base);
  // [rexglue-native thread2 mousehz M9] 2026-12-01 (helpers/mousehz/MOUSEHZ.md M9): split screen with nobody on the
  // keyboard and mouse (kbm_client is binds::kNoKeyboardClient). The mouse stays held (usercmds are built), but no
  // player takes its motion, so it waited, and the next player to get the keyboard and mouse turned by all of it at
  // once. It is dropped here at every call (each local player's usercmd, so each frame).
  // THIS IS THE ONLY PLACE MOTION IS DROPPED FOR HAVING NO PLAYER. Every other count reaches the keyboard and mouse
  // player's take below; the only other drops are on purpose and are not about whose motion it is: a capture change
  // (ClearPending), gameplay resuming after more than kInGameWindowNs, the raw mouse off, and a stick battle action
  // holding the view (each below, after the take).
  if (kbm_client >= binds::kNoKeyboardClient && !REXCVAR_GET(cod3_debug_mouse_unassigned_keep_old)) {
    motion_.Clear();
    return;
  }
  if (local != kbm_client) return;

  // [claude-9b-think] cod3_mouse_resample: the motion of the batches up to now less one batch interval, each batch
  // spread evenly over its own time (inputkit::mouse::MotionQueue).
  float dx = 0.0f, dy = 0.0f;
  motion_.Take(now, &dx, &dy);
  // Every count that arrived since the last usercmd is applied, however long
  // that frame took, so the turn doesn't depend on the frame rate. Only
  // motion from before gameplay resumed (menus, loading: no usercmds for
  // longer than the window, and the mouse was released meanwhile) is dropped
  // so it can't snap the view.
  // [mousehitch] left gameplay (as before), or back from a hang past kHangNs (the mouse was let go then, as before)
  if (!Enabled() || (now - prev > kInGameWindowNs && beats >= kBeatsToLeave) || now - prev >= kHangNs) return;
  if (dx == 0.0f && dy == 0.0f) return;
  // A stick battle action (valve, crowbar, rowing) takes the mouse as its
  // stick meanwhile (game/qte_actions.h): the view stays still.
  if (qte::MouseOwnsView()) return;

  inputkit::mouse::Turn turn;
  turn.sensitivity = REXCVAR_GET(cod3_sensitivity);
  turn.m_yaw = REXCVAR_GET(cod3_m_yaw);
  turn.m_pitch = REXCVAR_GET(cod3_m_pitch);
  turn.zoom_ratio = zoom_ratio_.load(std::memory_order_relaxed);
  turn.zoom_sensitivity = REXCVAR_GET(cod3_zoom_sensitivity);
  // [claude-9b] The weapon in hand's percentage, hip blending into aiming (game/aim_sensitivity.h).
  turn.multiplier = aimsens::Multiplier(base, local);

  // The game's own Options > Controls rows: Invert aim flips the mouse too;
  // horizontal / vertical sensitivity are the controller's only, unless
  // cod3_mouse_game_sensitivity asks for them (then 1.0 at the default 25).
  namespace c = addr::controls;
  auto game_scale = [&](uint32_t field) {
    int32_t v = static_cast<int32_t>(guest::ReadU32(base, c::kSettings + field));
    if (v < 0 || v > 1000) return 1.0;  // not set up yet
    return v == 0 ? double(c::kSensZero) : v * double(c::kSensScale);
  };
  const bool rows_too = REXCVAR_GET(cod3_mouse_game_sensitivity);  // [claude-9b] off: controller only
  turn.scale_x = rows_too ? game_scale(c::kHorizontalSens) : 1.0;
  turn.scale_y = rows_too ? game_scale(c::kVerticalSens) : 1.0;
  const bool game_invert = guest::ReadU8(base, c::kSettings + c::kInvertAim) != 0;
  game_invert_.store(game_invert, std::memory_order_relaxed);
  turn.invert = REXCVAR_GET(cod3_invert_mouse) != game_invert;

  float yaw_delta = 0.0f, pitch_delta = 0.0f;
  inputkit::mouse::TurnFromCounts(turn, dx, dy, &yaw_delta, &pitch_delta);
  const uint32_t angles = addr::kClientActive + local * addr::kClientActiveStride + addr::kViewAnglesOffset;
  const float pitch_now = guest::ReadF32(base, angles + 0), yaw_now = guest::ReadF32(base, angles + 4);
  float pitch = pitch_now + pitch_delta;
  float yaw = yaw_now + yaw_delta;
  // [rexglue-native thread2 mousehz M8] 2026-12-01 (helpers/mousehz/MOUSEHZ.md M8): the change, with what float
  // rounding left out of the frames before (mouse_time::AddKeepingRemainder); the game's angle stays unwrapped as the
  // game keeps it. local < 4 here (it is the keyboard and mouse player's, never kNoKeyboardClient).
  AngleRemainder& remainder = g_remainder[local & 3];
  if (!REXCVAR_GET(cod3_debug_mouse_yaw_absolute_old)) {
    pitch = mouse_time::AddKeepingRemainder(pitch_now, pitch_delta, &remainder.pitch);
    yaw = mouse_time::AddKeepingRemainder(yaw_now, yaw_delta, &remainder.yaw);
  }
  if (std::isfinite(yaw) && std::isfinite(pitch)) {
    guest::WriteF32(base, angles + 0, pitch);
    guest::WriteF32(base, angles + 4, yaw);
  } else {
    remainder = AngleRemainder{};
  }
}

}  // namespace cod3

namespace cod3 {
namespace {
// [acct2-main] 2026-11-28 (owner 14:26 "you should be able to run any of these at any framerate without problems";
// FRAMERATE-AUDIT-2026-11-28 item 5, C4): the game's own turn this call (the turn keys: cl_yawspeed / cl_pitchspeed x
// the server frame's whole msec x 0.001, added to the angles with no clamp in CL_AdjustAngles) scaled by the frame's
// real time over that msec (game/turn_time.h). Only the change CL_AdjustAngles made is scaled, before the mouse is
// added; each local player of a split screen by the same frame's scale. (The stick turns in CL_MouseMove:
// game/aim_sensitivity.cpp.)
void ScaleGameTurn(uint8_t* base, uint32_t angles, float pitch0, float yaw0, uint32_t local) {
  const TurnTime t = ClientTurnTime();
  const float pitch1 = guest::ReadF32(base, angles + 0), yaw1 = guest::ReadF32(base, angles + 4);
  const float dpitch = pitch1 - pitch0, dyaw = yaw1 - yaw0;
  if (dpitch == 0.0f && dyaw == 0.0f) return;
  float pitch2 = pitch1, yaw2 = yaw1;
  if (t.scale != 1.0 && std::isfinite(dpitch) && std::isfinite(dyaw)) {
    pitch2 = pitch0 + float(double(dpitch) * t.scale);
    yaw2 = yaw0 + float(double(dyaw) * t.scale);
    guest::WriteF32(base, angles + 0, pitch2);
    guest::WriteF32(base, angles + 4, yaw2);
  }
  static std::atomic<int> traced{0};
  const int want = REXCVAR_GET(cod3_debug_turn_trace);
  if (want > 0 && traced.load(std::memory_order_relaxed) < want) {
    traced.fetch_add(1, std::memory_order_relaxed);
    const int64_t us = std::chrono::duration_cast<std::chrono::microseconds>(
                           std::chrono::steady_clock::now().time_since_epoch())
                           .count();
    REXLOG_INFO("cod3: turn trace keys: at {} us local {} msec {} real {:.4f} scale {:.5f} yaw {:.6f} -> {:.6f} "
                "pitch {:.6f} -> {:.6f}",
                us, local, t.msec, t.real_ms, t.scale, dyaw, yaw2 - yaw0, dpitch, pitch2 - pitch0);
  }
}
}  // namespace
}  // namespace cod3

// CL_AdjustAngles: let the game apply stick / key turning, then add the mouse.
REX_EXTERN(__imp__CL_AdjustAngles);
REX_HOOK_RAW(CL_AdjustAngles) {
  cod3::mousetest::GuestTick();  // [rexglue-native thread2 mousehz] a test hitch, only with cod3_test_hitch_ms
  // [acct2-main] 2026-11-28 the view angles before the game's turn (ScaleGameTurn above); the local player as
  // ApplyToGuest reads it (the game builds one usercmd per local player in turn)
  const uint32_t local = cod3::guest::ReadU32(base, cod3::addr::kActiveLocalClient);
  const bool scale_turn = local < 4;
  const uint32_t angles =
      cod3::addr::kClientActive + (scale_turn ? local : 0) * cod3::addr::kClientActiveStride + cod3::addr::kViewAnglesOffset;
  const float pitch0 = cod3::guest::ReadF32(base, angles + 0), yaw0 = cod3::guest::ReadF32(base, angles + 4);
  __imp__CL_AdjustAngles(ctx, base);
  if (scale_turn) cod3::ScaleGameTurn(base, angles, pitch0, yaw0, local);
  cod3::MouseLook::Get().ApplyToGuest(base);
}
