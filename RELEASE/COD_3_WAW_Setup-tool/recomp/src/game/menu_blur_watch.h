// cod3 - a check for the blur behind an open menu (menu_blur.h): counts the frames that lost it.
//
// A view that turns sharp between two blurred frames, for no more than three frames, flashed: nobody closes and opens a
// menu that fast. With cod3_debug_post_effects on, each flash is logged with its frame and player, and every 10 seconds a
// line gives the totals, so a test run shows in numbers whether menus flicker. The native renderer tells it each frame's
// blurs; its drawing thread only.
#pragma once

#include <array>
#include <chrono>
#include <cstdint>

#include <rex/cvar.h>
#include <rex/logging.h>

REXCVAR_DECLARE(bool, cod3_debug_post_effects);

namespace cod3 {

// Counts the frames in which an open menu lost the blur behind it, for each player.
class MenuBlurWatch {
 public:
  static constexpr int kPlayers = 4;
  using Players = std::array<bool, kPlayers>;

  // The players whose view this frame blurs. A second call for the same frame (a saved picture) changes nothing.
  void Frame(uint64_t frame, const Players& blurred) {
    if (!REXCVAR_GET(cod3_debug_post_effects) || frame == frame_) return;
    if (frame != frame_ + 1) sharp_.fill(kLongestFlash + 1);  // not the next frame: nothing is known about the ones between
    for (int player = 0; player < kPlayers; ++player) {
      if (!blurred[player]) {
        ++sharp_[player];
        continue;
      }
      if (sharp_[player] > 0 && sharp_[player] <= kLongestFlash) Flash(player, frame - sharp_[player], sharp_[player]);
      sharp_[player] = 0;
      ++blurred_frames_[player];
    }
    frame_ = frame;
    Report();
  }

 private:
  static constexpr uint64_t kLongestFlash = 3;
  static constexpr int kFlashesLogged = 200;

  void Flash(int player, uint64_t frame, uint64_t length) {
    if (++flashes_[player], ++flashes_in_all_ > kFlashesLogged) return;
    REXLOG_INFO("cod3: menu blur watch: FLASH, frame {} player {}: sharp for {} frame(s)", frame, player + 1, length);
  }

  void Report() {
    const auto now = std::chrono::steady_clock::now();
    if (now < next_report_) return;
    next_report_ = now + std::chrono::seconds(10);
    REXLOG_INFO("cod3: menu blur watch: blurred frames by player {} {} {} {}, flashes {} {} {} {}", blurred_frames_[0],
                blurred_frames_[1], blurred_frames_[2], blurred_frames_[3], flashes_[0], flashes_[1], flashes_[2], flashes_[3]);
  }

  uint64_t frame_ = 0;
  std::array<uint64_t, kPlayers> sharp_{kLongestFlash + 1, kLongestFlash + 1, kLongestFlash + 1, kLongestFlash + 1};
  std::array<uint64_t, kPlayers> blurred_frames_{}, flashes_{};
  int flashes_in_all_ = 0;
  std::chrono::steady_clock::time_point next_report_{};
};

}  // namespace cod3
