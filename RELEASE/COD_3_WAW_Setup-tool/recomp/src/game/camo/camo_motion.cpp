#include "game/camo/camo_motion.h"

#include <cmath>

namespace cod3::camo {

CamoMotion::CamoMotion(float crawl_u, float crawl_v, uint32_t frame_count, float frames_per_second)
    : crawl_u_(crawl_u), crawl_v_(crawl_v), frames_per_second_(frames_per_second), frame_count_(frame_count) {}

void CamoMotion::Advance(double seconds, double speed_scale) {
  if (!(seconds > 0.0) || !std::isfinite(seconds) || !std::isfinite(speed_scale)) return;   // no time passed
  seconds_advanced_ += seconds;
  // The pattern repeats every whole width, so only the part within one width is kept.
  offset_u_ = std::fmod(offset_u_ + crawl_u_ * speed_scale * seconds, 1.0);
  offset_v_ = std::fmod(offset_v_ + crawl_v_ * speed_scale * seconds, 1.0);
  if (frame_count_ > 1) {
    frame_position_ = std::fmod(frame_position_ + frames_per_second_ * speed_scale * seconds, double(frame_count_));
    if (frame_position_ < 0.0) frame_position_ += double(frame_count_);
  }
}

uint32_t CamoMotion::frame() const {
  if (frame_count_ <= 1) return 0;
  const uint32_t frame = uint32_t(frame_position_);
  return frame < frame_count_ ? frame : frame_count_ - 1;
}

}  // namespace cod3::camo
