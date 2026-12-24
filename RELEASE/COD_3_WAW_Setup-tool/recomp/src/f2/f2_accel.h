// f2 - mouse acceleration, the sensitivity randomizer and the sensitivity scales, inside the game only. [f2-menus]
//
// Raw Accel's curves (owner 2026-11-11 02:14: "ONLY in-game"), a sensitivity randomizer (03:02) and other games'
// sensitivity numbers (03:09), on the counts a port has already read for its own mouse look: no driver, nothing
// outside the game's process, all off by default. The frame rate has no part in any of it (owner 03:24: "FPS cannot
// affect mouse input."): Apply works on each mouse event with the event's own timing, and the randomizer runs on
// real time in fixed steps. No code of the F2 window is used, so every port builds this file, Call of Duty 3 too.

#pragma once

#include <cmath>
#include <cstdint>

namespace f2::accel {

// Once, by a port that calls Apply: makes DrawRows draw.
void SetSupported(bool supported);
// [f2-menus] 2026-11-11 03:20 (owner 03:09, "different sensitivity equations"): the port's own mouse sensitivity
// setting, the switch that makes it count (may be null), how many degrees it turns a count at 1 (0.022 in these
// games) and its limits. With it CONTROLS shows "Sensitivity as another game counts it" (f2_sens_scale,
// f2_sens_value, f2_sens_dpi), which sets that setting.
void SetGameSensitivity(const char* setting, const char* own_switch, double yaw, double low, double high);
// [f2-function] 2026-12-08 shared-sensscale: the port's own sensitivity row shows the setting times `factor` (1 when
// it shows the setting itself; Finest Hour: 1 / 0.022, its setting being degrees a count), for the note under the scale.
void SetGameSensitivityShown(double factor);
// Only the scale's part of Tick, for a port that shows only the scale rows (DrawSensitivityScaleRows); UI thread.
void TickScales();
// (dx, dy): the counts the mouse moved in `ms` milliseconds (0 or less = not known), before the game's own
// sensitivity. They are changed in place; fractions of a count stay in them for the caller's own carry. Any thread.
void Apply(float* dx, float* dy, double ms);
// [f2-menus] 2026-11-11 The same for counts that are `age_ms` milliseconds old by now: a port that takes its mouse
// events once a frame (Big Red One) gives each event's own age, so the randomizer's multiple is the one of the
// event's moment at any frame rate.
void ApplyAged(float* dx, float* dy, double ms, double age_ms);
// [rexglue-native thread2 mousehz M2] 2026-12-01 (owner: "Just wanna make sure the mouse hz doesn't cause ANY
// problems", "check for up to 16k hz"; helpers/mousehz/MOUSEHZ.md M2). Apply's `ms` is the time since the event before,
// as the port's UI thread saw it: events handled in a burst looked instant, and its "usual spacing" learned only from
// gaps of 0.1 ms or more, which a 16 kHz mouse (0.0625 ms) never gives. So the curve depended on the polling rate and
// on how the event loop batched. A port that has the events' own time measures the speed with SpeedMeter instead and
// hands it to ApplyMeasured.
//
// The time is the device's wherever SDL 3.5.0 carries it into the event's timestamp (the port maps it onto one clock;
// CoD3: mouse_time::EventClock in game/mouse_look.h): Wayland's relative-pointer microseconds, Linux evdev's kernel
// time (SDL's own evdev backend), X11's XI2 raw event time (whole milliseconds). Windows raw input has no time per
// report; there SDL itself spreads each read's reports evenly over the time since the read before
// (SDL_windowsevents.c:832-846), which is the fallback for a backend without device time.
//
// Events whose times are within kGroupNs of the first of them are one group (a burst handed over with one time: X11's
// millisecond, a read of reports SDL could not spread, a system that stamps when it reads): how they are spaced inside
// it is unknown. The speed of an event is read over at least 1 ms, two ways, and the higher is taken:
//   - "so far": the counts since the newest group at least 1 ms before this event, over the time since that group;
//   - "last group": the same for the newest complete group, while it ended within 1 ms of this event (only where events
//     come in groups: this one or the one before has more than one event).
// At a steady speed v (counts a ms):
//   - one event a group (any rate with exact times, every rate up to 1000 Hz): both read v (over 1 to 1 + 1/rate ms);
//   - groups of n events (bursts, X11 above 1000 Hz): a group still filling reads j/n of it "so far"; the last group,
//     complete, reads v and stands for it. Used only while it is the one just before, so slowing down is followed
//     within about 1 ms, and a speed-up is seen at once ("so far" reads it).
// Whole counts (real sensors) are read to within 1 count over the window (5% at 20 counts a ms). The first events
// after a stop of 100 ms or more read slow (their time counts as 100 ms), as Raw Accel's first report does. Limit:
// a burst after the system held the mouse's reports back with no time of their own (no device time, longer than
// SDL's spreading covers) reads at its average speed over the hold, as nothing can tell when inside it they happened.
// Plain values, no settings, no allocation: a test builds it alone. Not thread-safe (the caller's lock).
struct SpeedSample {
  double x = 0.0, y = 0.0;  // the counts the speed is read from
  double ms = 100.0;        // the time they took
  double PerMs() const { return std::sqrt(x * x + y * y) / ms; }
};
class SpeedMeter {
 public:
  static constexpr int64_t kWindowNs = 1'000'000;
  static constexpr int64_t kGroupNs = 31'250;          // half a 16 kHz report: closer is one burst
  static constexpr int64_t kMinSpanNs = 62'500;        // Raw Accel's shortest time (a 16 kHz report)
  static constexpr int64_t kMaxSpanNs = 100'000'000;   // and its longest
  // One event's counts at `device_ns` (any one clock, nanoseconds); the speed to read the curve at for it.
  SpeedSample Add(double dx, double dy, int64_t device_ns) {
    if (count_ && device_ns < open_.last_ns) device_ns = open_.last_ns;  // never backwards (two sources' clocks)
    if (!count_ || device_ns - open_.first_ns > kGroupNs) {
      if (count_) Push(open_);
      open_.first_ns = device_ns;
      open_.events = 0;
    }
    ++open_.events;
    sum_x_ += dx;
    sum_y_ += dy;
    open_.last_ns = device_ns;
    open_.sum_x = sum_x_;
    open_.sum_y = sum_y_;
    if (!count_) {  // nothing before: as after a long stop
      Push(Group{device_ns - kMaxSpanNs, device_ns - kMaxSpanNs, 0.0, 0.0, 1});
    }
    const SpeedSample so_far = Over(open_);
    if (size_ > 0) {
      const Group& last = At(0);
      // Only where events come in groups (this one or the one before): with a time for every event, "so far" is
      // already exact, and taking the higher of two readings would only lean the whole-count noise upward.
      if ((open_.events > 1 || last.events > 1) && device_ns - last.last_ns <= kWindowNs && size_ > 1) {
        const SpeedSample before = Over(last, 1);
        if (before.PerMs() > so_far.PerMs()) return before;
      }
    }
    return so_far;
  }
  void Reset() { *this = SpeedMeter(); }

 private:
  struct Group {
    int64_t first_ns = 0, last_ns = 0;
    double sum_x = 0.0, sum_y = 0.0;  // the counts of every event up to its end
    int events = 0;
  };
  static constexpr int kRing = 64;  // complete groups kept: over 1 ms even at 32,000 reports a second
  static double SpanMs(int64_t ns) {
    return double(ns < kMinSpanNs ? kMinSpanNs : ns > kMaxSpanNs ? kMaxSpanNs : ns) / 1.0e6;
  }
  void Push(const Group& g) {
    head_ = (head_ + 1) % kRing;
    ring_[head_] = g;
    if (size_ < kRing) ++size_;
    count_ = true;
  }
  const Group& At(int back) const { return ring_[(head_ - back + kRing) % kRing]; }
  // From the newest complete group (at `skip` or older) that ended at least kWindowNs before `end`, to `end`.
  SpeedSample Over(const Group& end, int skip = 0) const {
    int i = skip;
    while (i + 1 < size_ && end.last_ns - At(i).last_ns < kWindowNs) ++i;
    const Group& from = At(i);
    return SpeedSample{end.sum_x - from.sum_x, end.sum_y - from.sum_y, SpanMs(end.last_ns - from.last_ns)};
  }
  Group ring_[kRing];
  int head_ = 0, size_ = 0;
  bool count_ = false;  // anything seen
  Group open_;          // the group still filling
  double sum_x_ = 0.0, sum_y_ = 0.0;
};
// Apply with the speed measured by a SpeedMeter (instead of from `ms` as the UI thread saw it); the counts are changed
// in place as by Apply. `age_ms` as ApplyAged's: how long ago the event happened (the randomizer's moment). Any thread.
void ApplyMeasured(float* dx, float* dy, const SpeedSample& speed, double age_ms);

// The sensitivity multiple at `speed` counts a millisecond with the current settings (the graph, tests).
double Multiplier(double speed);
// [f2-menus] 2026-11-11 03:10 Once a drawn UI frame (Overlay::OnDraw): moves the sensitivity randomizer's multiple
// (f2_sens_random; owner 03:02, as github.com/Whisperrr/SensitivityRandomizer but inside the game only), which Apply
// multiplies the counts by, and draws its readout.
void Tick();

// The settings of this file a player sets (not the debug ones), by name, for a window's "Reset to defaults" button.
// Returns how many; *names points at them.
int Settings(const char* const** names);

// Where the corner line (the randomizer's multiple) may start: under other corner lines drawn this frame (0 = none).
void SetCornerTop(float y);

// The rows, drawn with the caller's own widgets: each widget edits the setting `name` (as the F2 rows do) and
// returns true when the player changed it; `restart` is the caller's "a restart is needed" flag.
struct Widgets {
  void (*section)(const char* title);
  bool (*check)(const char* label, const char* name, bool* restart);
  bool (*choice)(const char* label, const char* name, const char* const* values, const char* const* names, int count,
                 bool* restart);
  bool (*slider_int)(const char* label, const char* name, int min, int max, const char* format, bool* restart);
  bool (*slider_double)(const char* label, const char* name, double min, double max, const char* format,
                        bool* restart);
  void (*help)(const char* text);
};
// Inside an ImGui window. True when a setting changed (the caller marks its window unsaved).
bool DrawRows(const Widgets& w, bool* restart);
// [f2-function] 2026-12-08 shared-sensscale: the "Sensitivity as another game counts it" rows alone, without
// SetSupported (a port whose counts don't go through Apply: no acceleration or randomizer rows that would do nothing).
bool DrawSensitivityScaleRows(const Widgets& w, bool* restart);

}  // namespace f2::accel
