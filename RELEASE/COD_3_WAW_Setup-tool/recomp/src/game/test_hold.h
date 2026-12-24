// cod3 - for tests only: holds a thread up on purpose, once every ten seconds, as a busy PC or a slow driver would.
#pragma once

#include <chrono>
#include <cstdint>
#include <thread>

#include <rex/logging.h>

#include "game/game_time.h"

namespace cod3 {

// For tests: holds a thread up for a set time, as a busy PC would.
class TestHold {
 public:
  // The thread to be held calls this again and again. 0 milliseconds: it is never held.
  void Hold(int milliseconds) {
    const int64_t now_ns = GameTime().NowNanoseconds();
    if (last_hold_ns_ == 0) last_hold_ns_ = now_ns;
    if (milliseconds <= 0 || now_ns - last_hold_ns_ < kBetweenHoldsNs) return;
    std::this_thread::sleep_for(std::chrono::milliseconds(milliseconds));
    last_hold_ns_ = GameTime().NowNanoseconds();
    REXLOG_INFO("cod3: test: this thread was held for {} ms", (last_hold_ns_ - now_ns) / timing::kNanosecondsPerMs);
  }

 private:
  static constexpr int64_t kBetweenHoldsNs = 10'000 * timing::kNanosecondsPerMs;
  int64_t last_hold_ns_ = 0;
};

}  // namespace cod3
