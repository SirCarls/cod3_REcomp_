// Shared by the native renderers of the Xbox 360 games' ports - [nglvk-oop] 2026-12-23: what reached the window, for
// the log (part of native_window.h).
#pragma once

#include <chrono>
#include <cstdint>
#include <string>

namespace native_renderer {

// Counts the pictures handed to the window and dropped, and every 600 handed ones logs how long those took: the
// pictures a second the window got and the frames a second the game made.
class HandOverLog {
 public:
  explicit HandOverLog(const char* game) : game_(game) {}

  void Dropped() { ++dropped_; }
  // `refreshed`: the presenter took the picture. `how`: the way it went to the window.
  void Handed(bool refreshed, const char* how, uint32_t width, uint32_t height);

 private:
  std::string game_;
  uint64_t handed_ = 0, dropped_ = 0, dropped_at_last_line_ = 0;
  std::chrono::steady_clock::time_point last_line_{};
};

}  // namespace native_renderer
