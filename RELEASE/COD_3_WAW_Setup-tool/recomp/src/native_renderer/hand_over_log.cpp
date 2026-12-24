// Shared by the native renderers of the Xbox 360 games' ports - [nglvk-oop] 2026-12-23: see hand_over_log.h.

#include "native_renderer/hand_over_log.h"

#include <rex/logging.h>

namespace native_renderer {

void HandOverLog::Handed(bool refreshed, const char* how, uint32_t width, uint32_t height) {
  ++handed_;
  const auto now = std::chrono::steady_clock::now();
  if (handed_ == 1 || (!refreshed && handed_ < 5)) {
    REXLOG_INFO("{}: native Vulkan: the native picture {} in the window ({}x{}, {}, through the game's gamma table)",
                game_, refreshed ? "shown" : "not taken by the presenter", width, height, how);
  }
  if (handed_ == 1) last_line_ = now;
  if (handed_ % 600 != 0) return;
  const double seconds = std::chrono::duration<double>(now - last_line_).count();
  const uint64_t dropped = dropped_ - dropped_at_last_line_;
  REXLOG_INFO("{}: native Vulkan: {} pictures handed to the window, {} dropped while the last was painted; the last "
              "600 in {:.1f} s ({:.1f} a second shown, {:.1f} frames a second made)", game_, handed_, dropped_, seconds,
              seconds > 0.0 ? 600.0 / seconds : 0.0, seconds > 0.0 ? double(600 + dropped) / seconds : 0.0);
  last_line_ = now;
  dropped_at_last_line_ = dropped_;
}

}  // namespace native_renderer
