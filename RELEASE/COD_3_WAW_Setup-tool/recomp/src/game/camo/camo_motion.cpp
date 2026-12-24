#include "game/camo/camo_motion.h"

#include <cmath>

namespace cod3::camo {

CamoMotion::CamoMotion(const CamoSpeeds& speeds, uint32_t frame_count)
    : pattern_(speeds.pattern),
      glow_first_(speeds.glow_first),
      glow_second_(speeds.glow_second),
      frames_per_second_(speeds.frames_per_second),
      frame_count_(frame_count) {}

void CamoMotion::Advance(double seconds, double speed_scale) {
  if (!(seconds > 0.0) || !std::isfinite(seconds) || !std::isfinite(speed_scale)) return;   // no time passed
  seconds_advanced_ += seconds;
  const double moved_seconds = seconds * speed_scale;
  pattern_.Advance(moved_seconds);
  glow_first_.Advance(moved_seconds);
  glow_second_.Advance(moved_seconds);
  if (frame_count_ > 1) {
    frame_position_ = std::fmod(frame_position_ + frames_per_second_ * moved_seconds, double(frame_count_));
    if (frame_position_ < 0.0) frame_position_ += double(frame_count_);
  }
}

uint32_t CamoMotion::frame() const {
  if (frame_count_ <= 1) return 0;
  const uint32_t frame = uint32_t(frame_position_);
  return frame < frame_count_ ? frame : frame_count_ - 1;
}

}  // namespace cod3::camo
