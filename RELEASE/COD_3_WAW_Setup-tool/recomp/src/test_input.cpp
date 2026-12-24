// cod3 - scripted controller input (see test_input.h).

#include "test_input.h"


#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <sstream>

#include <rex/logging.h>
#include <rex/ui/virtual_key.h>

namespace cod3 {
using rex::X_RESULT;
using rex::X_STATUS;

using namespace rex::input;
using rex::ui::VirtualKey;

namespace {

constexpr DeviceId kScriptDevice = static_cast<DeviceId>(0x54455354);  // 'TEST'

struct ButtonName {
  const char* name;
  uint16_t mask;
  VirtualKey key;
};
constexpr ButtonName kButtons[] = {
    {"A", X_INPUT_GAMEPAD_A, VirtualKey::kXInputPadA},
    {"B", X_INPUT_GAMEPAD_B, VirtualKey::kXInputPadB},
    {"X", X_INPUT_GAMEPAD_X, VirtualKey::kXInputPadX},
    {"Y", X_INPUT_GAMEPAD_Y, VirtualKey::kXInputPadY},
    {"START", X_INPUT_GAMEPAD_START, VirtualKey::kXInputPadStart},
    {"BACK", X_INPUT_GAMEPAD_BACK, VirtualKey::kXInputPadBack},
    {"LB", X_INPUT_GAMEPAD_LEFT_SHOULDER, VirtualKey::kXInputPadLShoulder},
    {"RB", X_INPUT_GAMEPAD_RIGHT_SHOULDER, VirtualKey::kXInputPadRShoulder},
    {"UP", X_INPUT_GAMEPAD_DPAD_UP, VirtualKey::kXInputPadDpadUp},
    {"DOWN", X_INPUT_GAMEPAD_DPAD_DOWN, VirtualKey::kXInputPadDpadDown},
    {"LEFT", X_INPUT_GAMEPAD_DPAD_LEFT, VirtualKey::kXInputPadDpadLeft},
    {"RIGHT", X_INPUT_GAMEPAD_DPAD_RIGHT, VirtualKey::kXInputPadDpadRight},
    {"LS", X_INPUT_GAMEPAD_LEFT_THUMB, VirtualKey::kXInputPadLThumbPress},
    {"RS", X_INPUT_GAMEPAD_RIGHT_THUMB, VirtualKey::kXInputPadRThumbPress},
};

std::vector<std::string> Split(const std::string& s, char sep) {
  std::vector<std::string> out;
  std::string cur;
  std::istringstream in(s);
  while (std::getline(in, cur, sep))
    if (!cur.empty()) out.push_back(cur);
  return out;
}

}  // namespace

ScriptedInputDriver::ScriptedInputDriver(const std::string& script)
    : InputDriver(nullptr, 0), start_(std::chrono::steady_clock::now()) {
  // Bounded: a script is a test's input, not a game file; times must be
  // real numbers (NaN or infinity would never match a frame).
  constexpr size_t kMaxEvents = 4096;
  for (const auto& entry : Split(script, ';')) {
    if (events_.size() >= kMaxEvents) {
      REXLOG_WARN("cod3: scripted test input cut at {} events", kMaxEvents);
      break;
    }
    // [claude-9b] "pads=N": N scripted pads, each a controller of its own.
    if (entry.rfind("pads=", 0) == 0) {
      pads_ = std::clamp(std::atoi(entry.c_str() + 5), 1, kMaxPads);
      continue;
    }
    // [mp-menus] "pad=playstation": the kind of controller it says it is.
    if (entry.rfind("pad=", 0) == 0) {
      const std::string kind = entry.substr(4);
      family_ = kind == "playstation" ? ControllerFamily::kPlayStation
                : kind == "nintendo"  ? ControllerFamily::kNintendo
                : kind == "xbox"      ? ControllerFamily::kXbox
                                      : ControllerFamily::kUnknown;
      continue;
    }
    // [acct2-bro] 2026-11-29 "kbm=p2": that pad stands for the keyboard and mouse (test_input.h).
    if (entry.size() == 6 && entry.rfind("kbm=p", 0) == 0 && entry[5] >= '1' && entry[5] <= '0' + kMaxPads) {
      kbm_pad_ = entry[5] - '1';
      continue;
    }
    // [acct2-bro] 2026-11-29 "gone=p2@30-45": that pad unplugged from 30 s to 45 s.
    if (entry.size() > 8 && entry.rfind("gone=p", 0) == 0 && entry[6] >= '1' && entry[6] <= '0' + kMaxPads &&
        entry[7] == '@') {
      const int which = entry[6] - '1';
      const auto dash = entry.find('-', 8);
      const double from = std::atof(entry.c_str() + 8);
      const double to = dash == std::string::npos ? 1e9 : std::atof(entry.c_str() + dash + 1);
      if (std::isfinite(from) && std::isfinite(to) && from >= 0.0 && to > from) {
        gone_from_[which] = from;
        gone_to_[which] = to;
      }
      continue;
    }
    auto parts = Split(entry, ':');
    // [claude-9b] "p2:...": the pad it is for.
    int pad = 0;
    if (parts.size() >= 3 && parts[0].size() == 2 && parts[0][0] == 'p' && parts[0][1] >= '1' &&
        parts[0][1] <= '0' + kMaxPads) {
      pad = parts[0][1] - '1';
      parts.erase(parts.begin());
    }
    if (parts.size() < 2) continue;
    Event ev;
    ev.pad = pad;
    ev.start = std::atof(parts[0].c_str());
    ev.end = ev.start + (parts.size() > 2 ? std::atof(parts[2].c_str()) : 0.15);
    if (!std::isfinite(ev.start) || !std::isfinite(ev.end) || ev.start < 0.0) continue;
    ParseWhat(parts[1], ev);
    events_.push_back(ev);
  }
  // [rexglue-native thread2] 2026-12-01 autojoin-fe: in time order, so owed taps (Update) are shown in the order they
  // were meant (a script may list pad 2's entries after pad 1's later ones).
  std::stable_sort(events_.begin(), events_.end(), [](const Event& a, const Event& b) { return a.start < b.start; });
  REXLOG_INFO("cod3: scripted test input with {} events for {} pad(s)", events_.size(), pads_);
  if (kbm_pad_ >= pads_) kbm_pad_ = -1;  // [acct2-bro] 2026-11-29
  if (kbm_pad_ >= 0) REXLOG_INFO("cod3: scripted pad {} stands for the keyboard and mouse", kbm_pad_ + 1);
  for (int k = 0; k < pads_; ++k)
    if (gone_to_[k] > gone_from_[k])
      REXLOG_INFO("cod3: scripted pad {} unplugged from {:.1f} s to {:.1f} s", k + 1, gone_from_[k], gone_to_[k]);
  live_.store(this);  // [rexglue-native thread2] 2026-12-01 autojoin-fe: PressNow's driver
}

// [rexglue-native thread2] 2026-12-01 autojoin-fe: the parse the constructor did inline, shared with PressNow.
bool ScriptedInputDriver::ParseWhat(const std::string& text, Event& ev) {
  bool any = false;
  for (const auto& what : Split(text, '+')) {
    if (what == "LT") {
      ev.lt = 255;
      any = true;
      continue;
    }
    if (what == "RT") {
      ev.rt = 255;
      any = true;
      continue;
    }
    if (auto eq = what.find('='); eq != std::string::npos) {
      static const char* kAxes[] = {"LX", "LY", "RX", "RY"};
      for (int i = 0; i < 4; ++i)
        if (what.compare(0, eq, kAxes[i]) == 0) {
          double v = std::clamp(std::atof(what.c_str() + eq + 1), -1.0, 1.0);
          if (!std::isfinite(v)) v = 0.0;
          ev.has_axis[i] = true;
          ev.axis[i] = static_cast<int16_t>(std::lround(v * 32767.0));
          any = true;
        }
      continue;
    }
    for (const auto& b : kButtons)
      if (what == b.name) {
        ev.buttons |= b.mask;
        any = true;
      }
  }
  return any;
}

std::atomic<ScriptedInputDriver*> ScriptedInputDriver::live_{nullptr};

ScriptedInputDriver::~ScriptedInputDriver() {
  ScriptedInputDriver* self = this;
  live_.compare_exchange_strong(self, nullptr);
}

// [rexglue-native thread2] 2026-12-01 autojoin-fe: a press now, as an entry starting at this moment (test_input.h).
bool ScriptedInputDriver::PressNow(int pad, const std::string& what, double hold_s) {
  ScriptedInputDriver* driver = live_.load();
  if (!driver || pad < 0 || pad >= driver->pads_ || !std::isfinite(hold_s) || hold_s <= 0.0) return false;
  Event ev;
  ev.pad = pad;
  if (!ParseWhat(what, ev)) return false;
  std::lock_guard lock(driver->mutex_);
  if (driver->events_.size() >= 65536) return false;  // bounded, as the script is
  ev.start = std::chrono::duration<double>(std::chrono::steady_clock::now() - driver->start_).count();
  ev.end = ev.start + hold_s;
  driver->events_.push_back(ev);
  REXLOG_INFO("cod3: test input: pad {} pressed \"{}\" for {:.2f} s at t={:.1f}s (a test harness step)", pad + 1, what,
              hold_s, ev.start);
  return true;
}

int ScriptedInputDriver::LivePads() {
  ScriptedInputDriver* driver = live_.load();
  return driver ? driver->pads_ : 0;
}

double ScriptedInputDriver::ScriptSeconds() {
  ScriptedInputDriver* driver = live_.load();
  return driver ? std::chrono::duration<double>(std::chrono::steady_clock::now() - driver->start_).count() : -1.0;
}

// [claude-9b] Pad k's device id: kScriptDevice + k.
int ScriptedInputDriver::PadOf(DeviceId id) const {
  const uint64_t k = static_cast<uint64_t>(id) - static_cast<uint64_t>(kScriptDevice);
  return k < static_cast<uint64_t>(pads_) && !Gone(static_cast<int>(k)) ? static_cast<int>(k) : -1;
}

// [acct2-bro] 2026-11-29 "gone=pN@A-B" (test_input.h).
bool ScriptedInputDriver::Gone(int pad) const {
  if (pad < 0 || pad >= kMaxPads || !(gone_to_[pad] > gone_from_[pad])) return false;
  const double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - start_).count();
  return t >= gone_from_[pad] && t < gone_to_[pad];
}

X_STATUS ScriptedInputDriver::Setup() {
  return X_STATUS_SUCCESS;
}

X_RESULT ScriptedInputDriver::SetDeviceVibration(DeviceId, X_INPUT_VIBRATION*) {
  return X_ERROR_SUCCESS;
}

void ScriptedInputDriver::EnumerateDevices(std::vector<DeviceInfo>& out) {
  // [claude-9b] One pad: the synthetic pad on player 1, as before. More: each a connected controller,
  // which the SDK gives to players 1 to N in the order they are listed.
  for (int k = 0; k < pads_; ++k) {
    if (Gone(k)) continue;  // [acct2-bro] 2026-11-29 unplugged now
    DeviceInfo info;
    info.id = static_cast<DeviceId>(static_cast<uint64_t>(kScriptDevice) + k);
    info.name = pads_ == 1 ? "cod3 test script" : "cod3 test script pad " + std::to_string(k + 1);
    info.synthetic = pads_ == 1;
    info.family = family_;  // [mp-menus]
    if (k == kbm_pad_) {  // [acct2-bro] 2026-11-29 the keyboard and mouse's stand-in
      info.name = "cod3 test script keyboard and mouse (pad " + std::to_string(k + 1) + ")";
      info.synthetic = true;
      info.family = ControllerFamily::kKeyboardMouse;
    }
    out.push_back(info);
  }
}

void ScriptedInputDriver::Update(int which, bool state_read) {
  double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - start_).count();
  X_INPUT_GAMEPAD pad{};
  uint16_t buttons = 0;
  int16_t axis[4] = {};
  uint8_t lt = 0, rt = 0;
  auto show = [&](const Event& ev) {
    buttons |= ev.buttons;
    lt = std::max(lt, ev.lt);
    rt = std::max(rt, ev.rt);
    for (int i = 0; i < 4; ++i)
      if (ev.has_axis[i]) axis[i] = ev.axis[i];
  };
  for (auto& ev : events_) {
    if (ev.pad != which || t < ev.start) continue;
    const bool held = t < ev.end;
    if (held) {
      if (state_read) ev.seen_held = true;
      show(ev);
      continue;
    }
    // [input-port] A tap that came and went since the last state read (see Event::shown_at): [rexglue-native
    // thread2] 2026-12-01 autojoin-fe: owed now, shown below one at a time (it was shown here at once with every
    // other tap of the same stall, all in one state).
    if (!ev.seen_held && !ev.owed && !ev.delivered && last_read_[which] >= 0.0 && ev.end > last_read_[which])
      ev.owed = true;
  }
  // [rexglue-native thread2] 2026-12-01 autojoin-fe: the owed taps, in time order (events_ is sorted by start; a
  // PressNow entry starts now, so it goes last). The one being shown stays shown to every read within kTapHoldS of
  // the first state read that showed it, as the [input-port] latch did; then one state read shows it released (the
  // gap, so the next one is a new press edge), then the next owed tap.
  int& showing = owed_showing_[which];
  if (showing >= 0) {
    Event& ev = events_[static_cast<size_t>(showing)];
    if (ev.shown_at < 0.0 || t < ev.shown_at + kTapHoldS) {
      show(ev);
      if (state_read && ev.shown_at < 0.0) ev.shown_at = t;
    } else {
      ev.delivered = true;
      ev.owed = false;
      showing = -1;
      owed_gap_[which] = true;
    }
  }
  if (showing < 0) {
    if (owed_gap_[which]) {
      if (state_read) owed_gap_[which] = false;  // this state read shows the owed tap released
    } else {
      for (size_t k = 0; k < events_.size(); ++k) {
        Event& ev = events_[k];
        if (ev.pad != which || !ev.owed || ev.delivered) continue;
        showing = static_cast<int>(k);
        show(ev);
        if (state_read) ev.shown_at = t;
        if (t - ev.end > 0.5)
          REXLOG_INFO("cod3: test input: pad {}: the tap of t={:.1f}s shown late at t={:.1f}s (no state read saw it "
                      "held: a stall)", which + 1, ev.start, t);
        break;
      }
    }
  }
  if (state_read) last_read_[which] = t;  // [input-port] the same clock reading the entries were judged by
  pad.buttons = buttons;
  pad.left_trigger = lt;
  pad.right_trigger = rt;
  pad.thumb_lx = axis[0];
  pad.thumb_ly = axis[1];
  pad.thumb_rx = axis[2];
  pad.thumb_ry = axis[3];

  // Keystroke events for edges, for titles that navigate menus with them.
  uint16_t changed = buttons ^ last_buttons_[which];
  for (const auto& b : kButtons) {
    if (!(changed & b.mask)) continue;
    X_INPUT_KEYSTROKE ks{};
    ks.virtual_key = static_cast<uint16_t>(b.key);
    ks.flags = (buttons & b.mask) ? X_INPUT_KEYSTROKE_KEYDOWN : X_INPUT_KEYSTROKE_KEYUP;
    keys_[which].push(ks);
  }
  if (std::memcmp(&pad, &pad_[which], sizeof(pad)) != 0) {
    ++packet_[which];
    if (buttons != last_buttons_[which])
      REXLOG_INFO("cod3: test input t={:.1f}s pad {} buttons={:04X}", t, which + 1, buttons);
  }
  last_buttons_[which] = buttons;
  pad_[which] = pad;
}

X_RESULT ScriptedInputDriver::GetDeviceState(DeviceId id, X_INPUT_STATE* out_state) {
  const int which = PadOf(id);  // [claude-9b]
  if (which < 0) return X_ERROR_DEVICE_NOT_CONNECTED;
  std::lock_guard lock(mutex_);
  Update(which, true);
  if (out_state) {
    out_state->packet_number = packet_[which];
    out_state->gamepad = pad_[which];
  }
  return X_ERROR_SUCCESS;
}

X_RESULT ScriptedInputDriver::GetDeviceCapabilities(DeviceId id, uint32_t,
                                                     X_INPUT_CAPABILITIES* out_caps) {
  if (PadOf(id) < 0) return X_ERROR_DEVICE_NOT_CONNECTED;  // [claude-9b]
  if (out_caps) {
    std::memset(out_caps, 0, sizeof(*out_caps));
    out_caps->type = 0x01;
    out_caps->sub_type = 0x01;
    out_caps->gamepad.buttons = 0xFFFF;
    out_caps->gamepad.left_trigger = 0xFF;
    out_caps->gamepad.right_trigger = 0xFF;
    out_caps->gamepad.thumb_lx = static_cast<int16_t>(0x7FFF);
    out_caps->gamepad.thumb_ly = static_cast<int16_t>(0x7FFF);
    out_caps->gamepad.thumb_rx = static_cast<int16_t>(0x7FFF);
    out_caps->gamepad.thumb_ry = static_cast<int16_t>(0x7FFF);
  }
  return X_ERROR_SUCCESS;
}

X_RESULT ScriptedInputDriver::GetDeviceKeystroke(DeviceId id, uint32_t,
                                                  X_INPUT_KEYSTROKE* out_keystroke) {
  const int which = PadOf(id);  // [claude-9b]
  if (which < 0) return X_ERROR_DEVICE_NOT_CONNECTED;
  std::lock_guard lock(mutex_);
  Update(which, false);
  if (keys_[which].empty()) return X_ERROR_EMPTY;
  if (out_keystroke) *out_keystroke = keys_[which].front();
  keys_[which].pop();
  return X_ERROR_SUCCESS;
}

}  // namespace cod3
