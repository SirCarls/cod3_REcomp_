// cod3 - raw mouse aim with World at War style sensitivity.
//
// The console game only knows analog sticks, and the SDK's keyboard/mouse
// driver turns the mouse into a right-stick deflection, which the game then
// runs through its own turn-rate and acceleration curves. That never feels
// like a PC shooter. Instead we take the raw relative mouse motion (SDL
// relative mode: raw input on Windows, XInput2 raw events on X11, pointer
// lock on Wayland) and add it straight to the client view angles, using the
// same maths as World at War / Quake III:
//     yaw   -= dx * sensitivity * m_yaw
//     pitch += dy * sensitivity * m_pitch
// with sensitivity scaled by (current FOV / base FOV) while zoomed, like
// WaW's zoom sensitivity.

#pragma once

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>

#include "inputkit/mouse.h"  // [input-port] the motion queue (cod3_mouse_resample), shared by every game

namespace cod3 {

class MouseLook {
 public:
  static MouseLook& Get();

  // [rexglue-native thread2 mousehitch] 2026-12-07 (HITCH.md section 7, owner rule 16): the game thread is alive
  // outside usercmd building: called at the top of each game frame (Com_Frame) and by each loading screen update.
  // Two of these with no usercmd between them, and the usual 1.5 s, mean gameplay was left; none for kHangNs means
  // a hang (the mouse is let go as before). A stall shorter than kHangNs keeps the mouse and all its motion.
  void NoteGameThreadBeat() {
    beats_since_cmd_.fetch_add(1, std::memory_order_relaxed);
    last_beat_ns_.store(Clock::now().time_since_epoch().count(), std::memory_order_relaxed);
  }

  // UI thread: raw relative motion in device counts.
  void AddDelta(float dx, float dy);
  // [rexglue-native thread2 mousehz M2] 2026-12-01 The same with the event's own SDL timestamp
  // (rex::ui::MouseEvent::timestamp_ns(), SDK patch 03xx; or SDL_Event::common.timestamp from an SDL event filter;
  // 0 = not known: AddDelta). Acceleration and the randomizer then time the motion by the device, not by when this
  // thread got to it (mouse_time::EventClock below). Any thread (an SDL event filter runs on SDL's input thread).
  void AddDeltaAt(float dx, float dy, uint64_t sdl_timestamp_ns);
  // UI thread: drop motion not yet applied (when the mouse is taken or let go).
  void ClearPending();
  // UI thread: whether the window should currently hold the mouse.
  bool WantsCapture() const;
  // True if raw mouse aim is enabled in the settings.
  static bool Enabled();

  // Up/down for the mouse, as the player sees it: the game's own Invert aim
  // (Options > Controls, the profile) flips the stick and the mouse, and
  // cod3_invert_mouse flips the mouse on top of it. F2 and the console show
  // and set this result, so a box that reads "inverted" is inverted.
  static bool MouseInverted();
  static void SetMouseInverted(bool inverted);

  // Guest thread, from the CL_AdjustAngles hook.
  void ApplyToGuest(uint8_t* base);
  // [rexglue-native thread2 turretaim] 2026-12-07 cod3_server_cmd_split (game/server_step.cpp): the time (steady clock,
  // ns) the next ApplyToGuest takes the motion up to, for a usercmd built between two of a frame's updates (0: now),
  // and when the last one took it. Guest thread.
  static void SetTakeTime(int64_t ns);
  int64_t LastTakeNs() const { return last_guest_tick_ns_.load(std::memory_order_relaxed); }
  // Guest thread, from the CG_GetViewFov hook.
  void SetViewFov(float fov, float base_fov);

 private:
  using Clock = std::chrono::steady_clock;
  // [claude-9b-think] 2026-10-29 cod3_mouse_resample: each batch of motion the window thread hands over, spread over
  // the time since the batch before. [input-port] 2026-11-24: the code moved to inputkit::mouse::MotionQueue
  // (inputkit/src/mouse.cpp), unchanged, so every game turns the same way.
  inputkit::mouse::MotionQueue motion_;
  std::atomic<int64_t> last_guest_tick_ns_{0};
  // [mousehitch] beats since the last usercmd and the last beat's time (NoteGameThreadBeat)
  std::atomic<uint32_t> beats_since_cmd_{0};
  std::atomic<int64_t> last_beat_ns_{0};
  static constexpr uint32_t kBeatsToLeave = 2;
  // Coordinator 2026-12-07: a game thread silent this long (no usercmd, no beat) is taken for hung.
  static constexpr int64_t kHangNs = 15'000'000'000;
  std::atomic<float> zoom_ratio_{1.0f};
  std::atomic<bool> game_invert_{false};  // the profile's Invert aim, last seen
};

// [rexglue-native thread2] 2026-12-07 cod3_mouse_resample always on: a saved false is put back to true now, and a
// false set while the game runs at once; only the command line or the environment can turn it off (a test's A/B).
// Called by each program once its settings file and command line are read (Cod3App and Cod3MpApp::OnPreSetup).
void KeepMouseResampleOn();

// [rexglue-native thread2 mousehz M2, M8] 2026-12-01 Plain helpers of mouse_look.cpp, here so a test builds them
// alone (helpers/mousehz/fix/m289/tests).
namespace mouse_time {

// SDL's event timestamps as one clock, SDL's tick clock (SDL_GetTicksNS, nanoseconds since SDL started):
//   - Windows (raw input: each read's reports spread over its time, SDL_windowsevents.c) and Wayland (the
//     compositor's microseconds, Wayland_AdjustEventTimestampBase) stamp on SDL's tick clock already;
//   - X11 relative motion (XInput2 raw events) carries the X server's time in milliseconds, which SDL passes on
//     unchanged as if it were nanoseconds (SDL_x11xinput2.c parse_relative_valuators: SDL_SendMouseMotion(rawev->time,
//     ...)). It is unwrapped (32 bits) and put on SDL's clock by the smallest difference seen between the two (the
//     quickest delivery), which creeps up 100 ppm of the time passed so a drift of either clock is followed. Whole
//     milliseconds: SpeedMeter's rule for whole-millisecond timestamps (f2/f2_accel.h) is for these.
//   - anything else (0, ahead of now, or older than 10 s on SDL's clock and not X11's): the moment it is handled.
// In the first 14 s after SDL starts an X11 timestamp can pass for one of SDL's; no gameplay holds the mouse then.
struct EventClock {
  static constexpr uint64_t kSdlWindowNs = 10'000'000'000ull;
  // `stamp`: the event's timestamp; `now`: SDL_GetTicksNS() as it is handled; `x11`: SDL's video driver is X11.
  // *at_ns: the event's moment on SDL's clock (never after now); *age_ns: now - *at_ns.
  void Read(uint64_t stamp, uint64_t now, bool x11, int64_t* at_ns, int64_t* age_ns) {
    int64_t at = int64_t(now);
    if (stamp != 0 && stamp <= now && now - stamp <= kSdlWindowNs) {
      at = int64_t(stamp);
    } else if (x11 && stamp != 0 && stamp <= 0xFFFFFFFFull) {
      const uint32_t ms = uint32_t(stamp);
      if (x11_any_ && ms < x11_last_ms_ && x11_last_ms_ - ms > 0x80000000u) x11_high_ += 1ull << 32;  // wrapped
      x11_last_ms_ = ms;
      const int64_t x_ns = int64_t((x11_high_ + ms) * 1'000'000ull);
      const int64_t diff = int64_t(now) - x_ns;
      if (!x11_any_) {
        x11_offset_ns_ = diff;
      } else {
        const int64_t passed = int64_t(now) - int64_t(x11_last_now_);
        const int64_t creep = passed > 0 ? passed / 10'000 : 0;  // 100 ppm
        x11_offset_ns_ = diff < x11_offset_ns_ + creep ? diff : x11_offset_ns_ + creep;
      }
      x11_any_ = true;
      x11_last_now_ = now;
      at = x_ns + x11_offset_ns_;
      if (at > int64_t(now)) at = int64_t(now);
    }
    *at_ns = at;
    *age_ns = int64_t(now) - at;
  }

 private:
  bool x11_any_ = false;
  uint32_t x11_last_ms_ = 0;
  uint64_t x11_high_ = 0, x11_last_now_ = 0;
  int64_t x11_offset_ns_ = 0;
};

// [mousehz M8] The view angle plus the mouse's change, keeping what float rounding left out for the next frame.
// The game keeps the yaw as one float it never wraps (CL_FinishMove 0x82509A90 only packs (int)(a * 182.04445 + 0.5)
// & 0xffff into the usercmd, decomp 82500000.c:5881-5883; nothing writes it back wrapped), so after many turns its step
// (ulp) grows: 0.0039 degrees from 32768 degrees (91 turns), 0.0078 from 65536 (182 turns). A frame's change of 0.01 degrees (a high frame rate, a low sensitivity) was
// rounded by up to 40 % each frame, and a change below half a step vanished. Only the change is carried here (`carry`:
// what didn't fit, never more than half a step), never a total of our own; the game's angle and its wrapping are left
// as they are. So the view turns by the sum of the changes, at any frame rate and after any number of turns.
inline float AddKeepingRemainder(float angle, float change, double* carry) {
  const double want = double(angle) + double(change) + *carry;
  const float got = static_cast<float>(want);
  *carry = want - double(got);
  if (!(std::fabs(*carry) < 1.0)) *carry = 0.0;  // not finite, or a jump: start again
  return got;
}

}  // namespace mouse_time

}  // namespace cod3
