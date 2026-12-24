// cod3mp - the clock that the match rules and every timer on the screen count by. It keeps real time, slow motion
// included (mode_clock_mp.cpp).
#pragma once

#include <cstdint>

#include "timing/real_pace_clock.h"

namespace cod3 {

class ModeClock {
 public:
  static ModeClock& Get();

  // Once a frame, before the game's steps run.
  void BeginFrame(uint8_t* base, const timing::FrameTime& frame);

  // Now, in the rules' own milliseconds.
  int32_t Now(uint8_t* base) const;
  // The rules hand the screen a moment on their clock; the screen compares it with the game's time.
  int32_t ForScreen(int32_t rules_ms) const { return clock_.ToWorld(rules_ms); }

 private:
  void MoveTimersOnScreen(uint8_t* base, int gained_ms);
  void Log(uint8_t* base);

  timing::RealPaceClock clock_;
  timing::FrameTime frame_;  // the frame in the making
  int64_t logged_play_ms_ = 0;
};

}  // namespace cod3
