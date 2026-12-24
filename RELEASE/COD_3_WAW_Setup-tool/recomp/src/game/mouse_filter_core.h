// cod3 - the SDL event filter's decisions, alone (SDL and the standard library only), so a test runs them without
// the game (helpers/mousehz/fix/m13/tests/test_mouse_filter.cpp). game/mouse_filter.cpp wires it to MouseLook.
//
// [rexglue-native thread2 mousehz M3] 2026-12-01 (owner: "Just wanna make sure the mouse hz doesn't cause ANY
// problems", "check for up to 16k hz"). After [waw-decomp/bro1]'s filter in bro/src/input/bro_pad.c (tree46,
// proof/mousehz/bro-event-path.diff), which this follows, with two differences that CoD3's SDK needs:
//   1. Every SDL event goes through SDL's queue (at most 65,535 events; a full queue drops the newest event of any
//      kind: a key-up, a click, the window's close). A mouse sends one motion event a report, 16,000 a second at
//      16 kHz, so a UI-thread stall of 4.1 s while aiming filled it. While the game holds the mouse in relative
//      mode, each motion event is handed to the sink (MouseLook, then inputkit's MotionQueue) as it is made, on the
//      thread that makes it (Windows: SDL's raw-input thread; X11/Wayland: the UI thread's pump), and kept out of the
//      queue. At most one event every kSummaryNs goes on, carrying the motion since the one before, for the window's
//      listeners that only watch whether the mouse moves (button_prompts.cpp KeyboardWatch, z 201: "the keyboard
//      and mouse are in use"); MouseLookListener ignores it (Consuming()), since its motion was handed over already.
//   2. BRO also keeps joystick and gamepad axis events out of the queue. CoD3 must not: SDL makes gamepad events from
//      joystick ones in an event watch (SDL_gamepad.c SDL_GamepadEventWatcher), and the SDK's controller driver reads
//      gamepad events in its own watch (sdl_input_driver.cpp:323); a filter that returns false skips every watch
//      (SDL_eventwatch.c:64), so the controllers would stop. Those stay; the SDK already flushes them from the queue
//      every 64 events (sdl_input_driver.cpp:686). Kept out are only the streams nothing in CoD3 or the SDK reads:
//      sensors, pens, touch motion and trackballs.
// Thread-safe: the counters are atomics, the summary sum has its own mutex (SDL calls the filter with its watcher
// lock held, so calls don't overlap anyway), and the sink must be callable from any thread.
#pragma once

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_timer.h>

#include <atomic>
#include <cstdint>
#include <mutex>

namespace cod3::mousefilter {

struct Counters {
  uint64_t motion_seen = 0;    // mouse motion events through the filter
  uint64_t handed_over = 0;    // given to the sink and kept out of the queue
  uint64_t summaries = 0;      // of those, let on (motion since the last one) for the listeners that watch for use
  uint64_t streams_kept_out = 0;  // sensor, pen, touch and trackball events kept out
  uint64_t timed = 0, timed_ns = 0;  // a sample of the sink's cost (every 64th handed-over event)
};

class FilterCore {
 public:
  using Sink = void (*)(float dx, float dy, uint64_t sdl_timestamp_ns);
  static constexpr uint64_t kSummaryNs = 4'000'000;  // at most 250 motion events a second reach the queue

  explicit FilterCore(Sink sink) : sink_(sink) {}

  // Whether to filter at all (cod3_mouse_event_filter), and whether the game holds the mouse in relative mode now.
  void SetEnabled(bool on) { enabled_.store(on, std::memory_order_relaxed); }
  void SetCapturing(bool relative_capture) {
    capturing_.store(relative_capture, std::memory_order_relaxed);
    std::lock_guard lock(summary_mutex_);
    sum_dx_ = sum_dy_ = 0.0f;
    last_summary_ns_ = 0;
  }
  bool Consuming() const {
    return enabled_.load(std::memory_order_relaxed) && capturing_.load(std::memory_order_relaxed);
  }

  // SDL's filter: false keeps the event out of the queue (and from the watches).
  bool Filter(SDL_Event* e) {
    if (!enabled_.load(std::memory_order_relaxed)) return true;
    switch (e->type) {
      case SDL_EVENT_SENSOR_UPDATE:
      case SDL_EVENT_GAMEPAD_SENSOR_UPDATE:
      case SDL_EVENT_PEN_MOTION:
      case SDL_EVENT_PEN_AXIS:
      case SDL_EVENT_FINGER_MOTION:
      case SDL_EVENT_JOYSTICK_BALL_MOTION:
        streams_kept_out_.fetch_add(1, std::memory_order_relaxed);
        return false;
      case SDL_EVENT_MOUSE_MOTION:
        break;
      default:
        return true;  // keys, buttons, wheel, window, quit, devices, joystick and gamepad events: as before
    }
    motion_seen_.fetch_add(1, std::memory_order_relaxed);
    if (!capturing_.load(std::memory_order_relaxed)) return true;  // the menus' pointer: as before
    if (e->motion.which == SDL_TOUCH_MOUSEID || e->motion.which == SDL_PEN_MOUSEID) return true;
    const float dx = e->motion.xrel, dy = e->motion.yrel;
    const uint64_t n = handed_over_.fetch_add(1, std::memory_order_relaxed);
    if ((n & 63) == 0) {
      const uint64_t t0 = SDL_GetTicksNS();
      sink_(dx, dy, e->common.timestamp);
      timed_ns_.fetch_add(SDL_GetTicksNS() - t0, std::memory_order_relaxed);
      timed_.fetch_add(1, std::memory_order_relaxed);
    } else {
      sink_(dx, dy, e->common.timestamp);
    }
    std::lock_guard lock(summary_mutex_);
    sum_dx_ += dx;
    sum_dy_ += dy;
    const uint64_t at = e->common.timestamp;
    if (last_summary_ns_ != 0 && at >= last_summary_ns_ && at - last_summary_ns_ < kSummaryNs) return false;
    e->motion.xrel = sum_dx_;
    e->motion.yrel = sum_dy_;
    sum_dx_ = sum_dy_ = 0.0f;
    last_summary_ns_ = at ? at : 1;
    summaries_.fetch_add(1, std::memory_order_relaxed);
    return true;
  }

  Counters Read() const {
    Counters c;
    c.motion_seen = motion_seen_.load(std::memory_order_relaxed);
    c.handed_over = handed_over_.load(std::memory_order_relaxed);
    c.summaries = summaries_.load(std::memory_order_relaxed);
    c.streams_kept_out = streams_kept_out_.load(std::memory_order_relaxed);
    c.timed = timed_.load(std::memory_order_relaxed);
    c.timed_ns = timed_ns_.load(std::memory_order_relaxed);
    return c;
  }

 private:
  Sink sink_;
  std::atomic<bool> enabled_{true}, capturing_{false};
  std::atomic<uint64_t> motion_seen_{0}, handed_over_{0}, summaries_{0}, streams_kept_out_{0}, timed_{0},
      timed_ns_{0};
  std::mutex summary_mutex_;
  float sum_dx_ = 0.0f, sum_dy_ = 0.0f;  // what the listeners haven't seen yet (a use watch; never the turn)
  uint64_t last_summary_ns_ = 0;
};

}  // namespace cod3::mousefilter
