// waw - debug: how fast the water's ripples really move, written to the log every few seconds.
// [clock-effects-audit] 2026-12-22
#pragma once

#include <cstdint>

namespace waw::water {

class SpeedLog {
 public:
  static SpeedLog& Shared();

  // After a water call: the picture's milliseconds, the water's count of ripple steps, and how it stands round the
  // viewer.
  void SawPicture(int32_t picture_ms, uint32_t steps, float height, float reach);

 private:
  void StartOver(uint32_t steps);

  static constexpr uint32_t kReportEveryMs = 5000;
  bool started_ = false;
  uint32_t pictures_ = 0;
  uint32_t milliseconds_ = 0;   // the time of those pictures
  uint32_t longest_ms_ = 0;
  uint32_t first_steps_ = 0;
};

}  // namespace waw::water
