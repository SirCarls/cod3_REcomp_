// How a moving camo moves: a crawl (the pattern slides over the gun) and, for a flip book, which frame shows.
// Both follow real time, so they look the same at 5 frames a second and at 500: each frame adds the time that
// really passed since the frame before, however long that was.
#pragma once

#include <cstdint>

namespace cod3::camo {

class CamoMotion {
 public:
  CamoMotion() = default;
  // crawl: pattern widths a second along u and v. frame_count: 0 or 1 for a camo that is not a flip book.
  CamoMotion(float crawl_u, float crawl_v, uint32_t frame_count, float frames_per_second);

  // Moves the camo on by `seconds` of real time. `speed_scale` is the player's speed setting (1: as imported,
  // 0: still); it slows or speeds the crawl and the flip book alike.
  void Advance(double seconds, double speed_scale);

  float offset_u() const { return float(offset_u_); }   // the slide so far, in pattern widths, always within -1..1
  float offset_v() const { return float(offset_v_); }
  uint32_t frame() const;                               // the flip-book frame to show now (0 without a flip book)
  bool is_flip_book() const { return frame_count_ > 1; }
  bool is_moving() const { return crawl_u_ != 0 || crawl_v_ != 0 || is_flip_book(); }
  // Real time given to Advance so far, whatever the speed setting was (the debug motion log's clock).
  double seconds_advanced() const { return seconds_advanced_; }

 private:
  double crawl_u_ = 0, crawl_v_ = 0, frames_per_second_ = 0;
  uint32_t frame_count_ = 0;
  double offset_u_ = 0, offset_v_ = 0;   // kept within one pattern width, so the numbers never grow
  double frame_position_ = 0;            // frames shown so far, kept within the flip book's length
  double seconds_advanced_ = 0;
};

}  // namespace cod3::camo
