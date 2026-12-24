// A clock for what a player reads as real time (a match clock, a countdown) in a game whose own time can run slower or
// faster than real time (slow motion). It takes the game's own time and adds how far real time is ahead of it.
//
// It has no timer of its own: both times come from the game's one clock (timing/game_clock.h), so it stops where the
// game stops, and at normal speed it is the game's time, to the millisecond.
#pragma once

#include <algorithm>
#include <cstdint>

#include "timing/game_clock.h"

namespace timing {

// A clock at real speed for the player to read (a match clock, a countdown), whatever the game's own time does.
class RealPaceClock {
 public:
  // Starts a frame. `world_ms` is the time that the game's steps have reached; it moves on during the frame. Returns
  // how much further ahead real time will be when the frame is done. While `running` is false real time doesn't gain.
  int BeginFrame(const FrameTime& frame, int32_t world_ms, bool running) {
    const int64_t ahead_ms = frame.play_ms - frame.game_ms;
    const int gained_ms = running && begun_ ? int(ahead_ms - last_ahead_ms_) : 0;
    begun_ = true;
    last_ahead_ms_ = ahead_ms;
    world_begin_ms_ = world_ms;
    step_ms_ = frame.step_ms;
    lead_begin_ms_ = lead_ms_;
    lead_ms_ += gained_ms;
    return gained_ms;
  }

  // What the clock shows when the game's steps have reached `world_ms`. A long frame runs many steps, and the lead
  // grows with them, not all at once before the first.
  int32_t At(int32_t world_ms) const {
    const double done = step_ms_ > 0 ? std::clamp(double(world_ms - world_begin_ms_) / step_ms_, 0.0, 1.0) : 0.0;
    return world_ms + int32_t(lead_begin_ms_ + int64_t(double(lead_ms_ - lead_begin_ms_) * done));
  }

  // The game's own time for a moment on this clock, as it will be when the frame is done.
  int32_t ToWorld(int32_t shown_ms) const { return shown_ms - int32_t(lead_ms_); }

 private:
  bool begun_ = false;
  int64_t last_ahead_ms_ = 0;
  int64_t lead_begin_ms_ = 0;  // how far real time was ahead when the frame began
  int64_t lead_ms_ = 0;        // and when it is done
  int32_t world_begin_ms_ = 0;
  int step_ms_ = 0;
};

}  // namespace timing
