// One clock for a game: it reads the timer, and everything that needs time asks it.
//
// Nothing here knows a particular game, so other games can use it. A game keeps one GameClock and calls
// BeginFrame once per frame. Game steps, scenes, sound checks, drawn motion and frame pacing then use that frame's
// FrameTime. New code must not read its own timer or round on its own: two clocks that round apart drift apart.
//
// The game's own numbers stay whole milliseconds, as the game expects. The part of a millisecond is kept beside
// them (FrameTime::fraction_ms) for drawing only, and is never lost: the next frames get it.
#pragma once

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <mutex>

namespace timing {

inline constexpr int64_t kNanosecondsPerMs = 1'000'000;

// The only place the timer is read.
inline int64_t SteadyNanoseconds() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

// How much of a frame's real time is the game's.
enum class FrameKind {
  kWhole,         // all of it
  kLoadEnded,     // a load ended in it: the time after the load
  kFirstPicture,  // the frame before it made a level's first picture: an ordinary step
  kFreeze,        // longer than any frame rate: an ordinary step
  kOwn,           // the game stood still, or ran by a rule of its own
};

// One frame's time. Taken once, then copied with the frame to whatever thread works on it.
struct FrameTime {
  uint64_t number = 0;        // counts from 1
  FrameKind kind = FrameKind::kOwn;
  int64_t start_ns = 0;       // the timer when the frame began
  int64_t real_ns = 0;        // since the frame before began
  int step_ms = 0;            // the game time this frame is worth
  int64_t game_ms = 0;        // every frame's step_ms added up
  int64_t play_ms = 0;        // the same without the time scale: what a watch shows that stops when the game stops
  double fraction_ms = 0.0;   // game time due but not in game_ms yet; for drawing only
  double time_scale = 0.0;    // 0 while the game stands still

  // The game's time at a later moment of this frame.
  double GameMsAt(int64_t now_ns) const {
    return double(game_ms) + fraction_ms + double(now_ns - start_ns) / double(kNanosecondsPerMs) * time_scale;
  }
};

// The game's one clock: it reads the timer once a frame and says how much game time the frame is worth.
class GameClock {
 public:
  // A longer frame that nobody announced (a debugger stop, a suspended PC) is not made up. No frame rate worth the
  // name is this slow.
  static constexpr int kLongestFrameMs = 2000;
  static constexpr int kStepAfterLongPauseMs = 100;

  using Timer = int64_t (*)();
  explicit GameClock(Timer timer = SteadyNanoseconds, int64_t start_uptime_ms = 0)
      : timer_(timer), origin_ns_(timer() - start_uptime_ms * kNanosecondsPerMs) {}

  int64_t NowNanoseconds() const { return timer_(); }
  // Whole milliseconds since the clock started. Any thread.
  int64_t Milliseconds() const { return (timer_() - origin_ns_) / kNanosecondsPerMs; }

  // Starts a frame. `clock_ms` is the Milliseconds() reading the game took for it and `real_ms` what that is after the
  // reading of the frame before. 0 < time_scale. The step can be 0 only when `may_be_zero`; otherwise it is at least 1
  // and the next frames give it back, up to 1 ms: a game that never asks for a frame of 0 real ms at normal speed owes
  // nothing (CoD3's Com_Frame waits until its clock has moved at least 1 ms).
  FrameTime BeginFrame(int64_t clock_ms, int real_ms, double time_scale, bool may_be_zero) {
    const int64_t now_ns = timer_();
    std::lock_guard lock(mutex_);
    StartFrame(now_ns, time_scale);
    const Counted counted = Count(clock_ms, real_ms);
    frame_.kind = counted.kind;
    first_picture_ = LoadEnded(clock_ms);
    if (first_picture_) {
      load_end_ms_ = -1;
      owed_ms_ = 0.0;
    }
    if (counted.kind == FrameKind::kFreeze) {
      owed_ms_ = 0.0;
      frame_.step_ms = kStepAfterLongPauseMs;
    } else {
      owed_ms_ += counted.ms * time_scale;
      frame_.step_ms = std::max(int(std::floor(owed_ms_ + kRoundingSlack)), may_be_zero ? 0 : 1);
      owed_ms_ = std::max(owed_ms_ - double(frame_.step_ms), -1.0);
    }
    frame_.game_ms += frame_.step_ms;
    frame_.play_ms += int64_t(std::lround(counted.ms));
    // The reading was a moment ago and rounded down: what the timer shows past it.
    const double since_reading_ms =
        double(now_ns - origin_ns_ - clock_ms * kNanosecondsPerMs) / double(kNanosecondsPerMs);
    frame_.fraction_ms = owed_ms_ + std::clamp(since_reading_ms, 0.0, 2.0) * time_scale;
    return frame_;
  }

  // A frame in which the game stands still, or runs by a rule of its own for `step_ms`. `play_ms` is what it is worth
  // without the time scale.
  FrameTime BeginOwnFrame(int step_ms) { return BeginOwnFrame(step_ms, step_ms); }
  FrameTime BeginOwnFrame(int step_ms, int play_ms) {
    const int64_t now_ns = timer_();
    std::lock_guard lock(mutex_);
    StartFrame(now_ns, 0.0);
    owed_ms_ = 0.0;
    first_picture_ = false;  // made in a frame that was not this clock's to count
    frame_.kind = FrameKind::kOwn;
    frame_.step_ms = step_ms;
    frame_.game_ms += step_ms;
    frame_.play_ms += play_ms;
    frame_.fraction_ms = 0.0;
    return frame_;
  }

  // The game time that has gone by since the frame in the making began: what the next frame would make up if it began
  // now. Any thread.
  double SinceFrameMs() const {
    const int64_t now_ns = timer_();
    std::lock_guard lock(mutex_);
    if (frame_.time_scale == 0.0 || loads_ > 0) return 0.0;
    const int64_t clock_ms = (now_ns - origin_ns_) / kNanosecondsPerMs;
    const Counted counted = Count(clock_ms, double(now_ns - frame_.start_ns) / double(kNanosecondsPerMs));
    if (counted.kind == FrameKind::kFreeze) return counted.ms;
    return (LoadEnded(clock_ms) ? 0.0 : frame_.fraction_ms) + counted.ms * frame_.time_scale;
  }

  // A level load: its time is not the game's, and neither is the making of the level's first picture. A load may lie
  // in another one.
  void BeginLoad() {
    std::lock_guard lock(mutex_);
    ++loads_;
  }
  void EndLoad() {
    const int64_t now_ms = Milliseconds();
    std::lock_guard lock(mutex_);
    loads_ = std::max(loads_ - 1, 0);
    load_end_ms_ = now_ms;
  }

  // The frame being made. Any thread.
  FrameTime Frame() const {
    std::lock_guard lock(mutex_);
    return frame_;
  }

 private:
  static constexpr double kRoundingSlack = 1e-6;  // a float time scale just under its decimal value

  // How much of a frame's real time is the game's, before the time scale.
  struct Counted {
    double ms;
    FrameKind kind;
  };
  Counted Count(int64_t clock_ms, double real_ms) const {
    real_ms = std::max(real_ms, 0.0);
    const bool load_ended = LoadEnded(clock_ms);
    if (load_ended) {  // only the time after the load
      real_ms = std::min(real_ms, double(clock_ms - load_end_ms_));
    } else if (first_picture_ && real_ms > kStepAfterLongPauseMs) {
      // The frame before made the level's first picture. That takes long, and the level has shown and played nothing
      // yet that the time could belong to: it is the end of the load. Making it up would run the level's first second
      // in one go, and every sound that second starts would begin at once, late for its scene.
      return {kStepAfterLongPauseMs, FrameKind::kFirstPicture};
    }
    if (real_ms > kLongestFrameMs) return {kStepAfterLongPauseMs, FrameKind::kFreeze};
    return {real_ms, load_ended ? FrameKind::kLoadEnded : FrameKind::kWhole};
  }
  bool LoadEnded(int64_t clock_ms) const { return load_end_ms_ >= 0 && clock_ms >= load_end_ms_; }

  void StartFrame(int64_t now_ns, double time_scale) {
    frame_.real_ns = frame_.number ? now_ns - frame_.start_ns : 0;
    ++frame_.number;
    frame_.start_ns = now_ns;
    frame_.time_scale = time_scale;
    loads_ = 0;  // no frame begins inside a load; an error may have broken one off
  }

  const Timer timer_;
  const int64_t origin_ns_;
  mutable std::mutex mutex_;
  FrameTime frame_;
  double owed_ms_ = 0.0;      // game time not given to a frame yet; below 0 when given ahead
  int loads_ = 0;             // begun and not ended
  int64_t load_end_ms_ = -1;  // a load ended at this Milliseconds() reading, and no frame has counted it yet
  bool first_picture_ = false;  // the frame in the making is the first one after a load
};

}  // namespace timing
