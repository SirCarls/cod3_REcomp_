// cod3 - scripted controller input for automated testing.
//
// --cod3_test_input="12:START;16:A;20:DOWN;21:A;30:LY=1:4;35:RT:0.5"
// presses buttons at the given times (seconds after start). Each entry is
//   <time>:<what>[:<hold seconds, default 0.15>]
// where <what> is one or more of A B X Y START BACK LB RB LT RT UP DOWN LEFT
// RIGHT LS RS, or a stick axis LX= LY= RX= RY= in [-1, 1], joined with '+'.
// The device shows up as a synthetic pad on player 1, alongside any real pad
// or the keyboard. Unused (and absent) unless the cvar is set.
// [mp-menus] An entry "pad=playstation" (or xbox, nintendo) says which kind
// of controller the scripted pad is, for the button prompts' per-controller
// style (SDK patch 0067's ControllerFamily); without it the SDK can't name it.
// [claude-9b] 2026-10-27 Split screen in tests (owner 2026-10-27: "your mp tests aren't actually spawning in
// ... also there needs to be splitscreen"): an entry "pads=N" (2 to 4) makes N scripted pads, each a
// connected controller of its own (players 1 to N, in order; a real pad plugged in may take a place first),
// and an entry may start with the pad it is for, "p2:20:A" (no prefix: pad 1). With one pad (the default)
// it stays the synthetic pad on player 1, as before.
// [acct2-bro] 2026-11-29 (owner 02:18, the keyboard and mouse as any player; tests can't press real keys) "kbm=p2":
// scripted pad 2 stands for the keyboard and mouse (a synthetic device of their kind, which the device assignment
// routes as it routes them: binds.h KbmSlots, cod3_kbm_player); with "pads=1", the one pad. "gone=p2@30-45":
// scripted pad 2 is unplugged from 30 s to 45 s after the start (not listed, not connected), then back.
// [rexglue-native thread2] 2026-12-01 autojoin-fe (tests only): (1) PressNow: a test harness that waits for the game's
// own state (game/mp/test_autojoin_mp.cpp: cod3_test_autojoin_frontend, cod3_test_after_spawn) presses a scripted
// pad now, through this same driver, instead of at a time fixed from the start. (2) Taps the game missed in a stall:
// a tap that started and ended between two state reads used to be shown at the next read, but every such tap of the
// stall at once, OR'd into one state: pad 1's A at 23 s and 25 s became one A at 28.0 s (run s1f2m, 2026-12-01). Now
// they are owed and shown one at a time, in order, each for kTapHoldS and then released for one state read, so each
// still makes its own press edge. Taps that ended before the game's first state read are still not replayed.

#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <queue>
#include <string>
#include <vector>

#include <rex/input/input_driver.h>

namespace cod3 {

class ScriptedInputDriver final : public rex::input::InputDriver {
 public:
  explicit ScriptedInputDriver(const std::string& script);
  ~ScriptedInputDriver();

  rex::X_STATUS Setup() override;
  void EnumerateDevices(std::vector<rex::input::DeviceInfo>& out) override;
  rex::X_RESULT GetDeviceState(rex::input::DeviceId id, rex::input::X_INPUT_STATE* out_state) override;
  rex::X_RESULT GetDeviceCapabilities(rex::input::DeviceId id, uint32_t flags,
                                 rex::input::X_INPUT_CAPABILITIES* out_caps) override;
  rex::X_RESULT SetDeviceVibration(rex::input::DeviceId, rex::input::X_INPUT_VIBRATION*) override;
  rex::X_RESULT GetDeviceKeystroke(rex::input::DeviceId id, uint32_t flags,
                              rex::input::X_INPUT_KEYSTROKE* out_keystroke) override;

  size_t event_count() const { return events_.size(); }

  // [rexglue-native thread2] 2026-12-01 autojoin-fe (tests only): presses scripted pad `pad` (0: the first) now, for
  // hold_s seconds; `what` as in a script entry ("A", "DOWN", "LY=1+RX=0.35", "LT"). Any thread. False: no scripted
  // driver (cod3_test_input empty), the pad isn't one of its "pads=N", or `what` names nothing.
  static bool PressNow(int pad, const std::string& what, double hold_s);
  // How many scripted pads the live driver has (0: none).
  static int LivePads();
  // [sens-1222] How far the live driver's script is, in seconds: the clock its entries' times are on, for another
  // script that has to keep step with it (cod3_test_keys). Below 0 while there is no driver.
  static double ScriptSeconds();

  static constexpr int kMaxPads = 4;  // [claude-9b]
  // [input-port] How long an ended tap stays shown after the first state read that showed it: longer than the
  // spread of one frame's reads at 20 fps, shorter than any real gap between two taps.
  static constexpr double kTapHoldS = 0.025;

 private:
  struct Event {
    int pad = 0;  // [claude-9b] which scripted pad (0: the first)
    double start = 0, end = 0;
    uint16_t buttons = 0;
    uint8_t lt = 0, rt = 0;
    bool has_axis[4] = {};
    int16_t axis[4] = {};  // LX LY RX RY
    // [input-port] 2026-11-24 Time of the first state read that showed this entry after it ended (below zero:
    // none yet). An entry that starts and ends between two reads (a 20 ms tap at 30 fps) is still shown, as the SDL
    // and XInput drivers do for a real pad (SDK patch 0073's press latch), and to every state read within kTapHoldS
    // of that first one: the game, the port's own pad reads and the SDK may each read the pad in one frame, and the
    // first of them must not use the tap up (rexglue-native i4e: 1 of 7 LT taps seen at 20 fps).
    double shown_at = -1.0;
    bool seen_held = false;  // [input-port] a state read saw it while held: its release needs no latch
    // [rexglue-native thread2] 2026-12-01 autojoin-fe: a tap no read saw while held (a stall): owed, shown later in
    // order (Update); delivered once its turn is over.
    bool owed = false;
    bool delivered = false;
  };
  // [rexglue-native thread2] 2026-12-01 autojoin-fe: one entry's buttons, triggers and axes ("A+LY=1"); false: none.
  static bool ParseWhat(const std::string& what, Event& ev);
  // state_read: the call is a state read (GetDeviceState), which marks the entries it shows; keystroke reads don't,
  // so a tap is never used up before the game's state read sees it.
  void Update(int pad, bool state_read);
  int PadOf(rex::input::DeviceId id) const;  // [claude-9b] -1: not one of ours (or unplugged now: Gone)
  bool Gone(int pad) const;  // [acct2-bro] 2026-11-29 "gone=pN@A-B": unplugged now

  std::vector<Event> events_;
  std::chrono::steady_clock::time_point start_;
  std::mutex mutex_;
  // [claude-9b] one of each per scripted pad
  int pads_ = 1;
  uint32_t packet_[kMaxPads] = {};
  uint16_t last_buttons_[kMaxPads] = {};
  // [input-port] time of the last state read, per pad; below zero until the first one, so entries that ended
  // before the game ever read the pad aren't replayed late.
  double last_read_[kMaxPads] = {-1.0, -1.0, -1.0, -1.0};
  rex::input::X_INPUT_GAMEPAD pad_[kMaxPads] = {};
  std::queue<rex::input::X_INPUT_KEYSTROKE> keys_[kMaxPads];
  rex::input::ControllerFamily family_ = rex::input::ControllerFamily::kUnknown;  // [mp-menus]
  int kbm_pad_ = -1;  // [acct2-bro] 2026-11-29 "kbm=pN": the pad standing for the keyboard and mouse
  double gone_from_[kMaxPads] = {}, gone_to_[kMaxPads] = {};  // [acct2-bro] 2026-11-29 "gone=pN@A-B" (seconds)
  // [rexglue-native thread2] 2026-12-01 autojoin-fe: per pad, the owed tap being shown (index into events_, -1: none)
  // and whether a state read must see it released before the next owed tap.
  int owed_showing_[kMaxPads] = {-1, -1, -1, -1};
  bool owed_gap_[kMaxPads] = {};
  static std::atomic<ScriptedInputDriver*> live_;  // the driver PressNow presses (the last one made)
};

}  // namespace cod3
