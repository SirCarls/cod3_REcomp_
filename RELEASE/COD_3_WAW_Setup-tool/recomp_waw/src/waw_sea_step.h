// waw - World at War's native renderer: the game's water step count, read for the log.
//
// The game moves its sea in steps of 18 ms of game time (0x82415E38 adds up each frame's milliseconds and counts one
// step per 18), and only while a view fills the screen. The count shows that the water the renderer is handed moves,
// and at the same pace at every frame rate (about 55 steps a second).

#pragma once

#include <chrono>
#include <cstdint>

#include <rex/logging.h>

#include "waw_native_layout.h"  // Load32

namespace waw::native {

// Reads the game's water step count and logs it every few seconds.
class SeaStepLog {
 public:
  // Reads this frame's count. Every few seconds it logs the count and how far it moved since the last line.
  void Read(const uint8_t* base) {
    count_ = Load32(base, kGameStepCounter);
    const auto now = std::chrono::steady_clock::now();
    if (logged_ && now - logged_at_ < kBetweenLines) return;
    const double seconds = logged_ ? std::chrono::duration<double>(now - logged_at_).count() : 0.0;
    REXLOG_INFO("waw: native side: sea: water step {} ({} steps in {:.2f} s)", count_,
                logged_ ? count_ - logged_count_ : 0u, seconds);
    logged_ = true;
    logged_at_ = now;
    logged_count_ = count_;
  }
  uint32_t count() const { return count_; }

 private:
  static constexpr uint32_t kGameStepCounter = 0x84C500D0u;  // the game's own, DAT_84c500d0
  static constexpr std::chrono::seconds kBetweenLines{5};

  uint32_t count_ = 0, logged_count_ = 0;
  std::chrono::steady_clock::time_point logged_at_{};
  bool logged_ = false;
};

}  // namespace waw::native
