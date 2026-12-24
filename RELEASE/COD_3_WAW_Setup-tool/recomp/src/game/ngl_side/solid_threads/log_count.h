// A total kept for one of the log's lines only.
//
// The lines are written while cod3_debug_ngl_side_flicker is on, and the solids are then made on one thread. So a plain
// number will do, and it counts only while they are written: otherwise the threads would share it for nothing.
#pragma once

#include <cstdint>

namespace cod3::ngl_side {

class LogCount {
 public:
  // Told by the drawing thread before it makes a frame's solids.
  static void CountFromNow(bool on) { Counting() = on; }

  LogCount& operator++() { return *this += 1; }
  LogCount& operator+=(uint64_t more) {
    if (Counting()) count_ += more;
    return *this;
  }
  uint64_t Value() const { return count_; }

 private:
  static bool& Counting() {
    static bool counting = false;
    return counting;
  }
  uint64_t count_ = 0;
};

}  // namespace cod3::ngl_side
