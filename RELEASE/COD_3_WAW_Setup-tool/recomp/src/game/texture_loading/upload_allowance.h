// How many bytes of textures may be handed to the renderer in one frame. Handing one over copies its bytes on the
// drawing thread, so too much at once shows as a hitch.
//
// The allowance grows with time, not with frames, so textures arrive at the same pace at 5 frames a second as at 500.
// A texture larger than what has built up still goes, and is paid off over the following frames.
#pragma once

#include <algorithm>
#include <cstdint>

namespace texture_loading {

// Says how many bytes of textures may go to the graphics card now.
class UploadAllowance {
 public:
  // most_bytes_a_frame: what the renderer takes in one frame without waiting for the graphics card, less what the
  // caller hands over by itself. A texture larger than that goes alone in its frame.
  UploadAllowance(double bytes_per_second, uint64_t most_bytes_a_frame)
      : bytes_per_second_(bytes_per_second), most_a_frame_(static_cast<double>(most_bytes_a_frame)) {}

  // unlimited: a loading screen is up, so there is no picture to hold up.
  void BeginFrame(double seconds_since_last_frame, bool unlimited) {
    // (written so that a time that is not a number counts as no time)
    const double seconds = seconds_since_last_frame > 0.0 ? seconds_since_last_frame : 0.0;
    balance_ = std::min(balance_ + seconds * bytes_per_second_, most_a_frame_);
    if (unlimited) balance_ = most_a_frame_;
    unlimited_ = unlimited;
    handed_this_frame_ = 0.0;
  }

  bool Allows(uint64_t bytes) const {
    if (unlimited_) return true;
    return balance_ > 0.0 &&
           (handed_this_frame_ == 0.0 || handed_this_frame_ + static_cast<double>(bytes) <= most_a_frame_);
  }

  void Spend(uint64_t bytes) {
    handed_this_frame_ += static_cast<double>(bytes);
    if (!unlimited_) balance_ -= static_cast<double>(bytes);
  }

 private:
  const double bytes_per_second_, most_a_frame_;
  double balance_ = 0.0;  // below 0: a large texture is still being paid off
  double handed_this_frame_ = 0.0;
  bool unlimited_ = false;
};

}  // namespace texture_loading
