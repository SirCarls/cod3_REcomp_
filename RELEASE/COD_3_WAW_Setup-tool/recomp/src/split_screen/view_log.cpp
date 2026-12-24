// Shared by the native renderers of the Xbox 360 games' ports - [split-detail] 2026-12-22: see view_log.h.

#include "split_screen/view_log.h"

#include <format>

#include <rex/cvar.h>
#include <rex/logging.h>

REXCVAR_DEFINE_BOOL(debug_split_views, false, "Debug",
                    "Debug (split screen): log each new set of views, and each 2D draw that covers much of one");

namespace split_screen {

bool ViewLog::On() { return REXCVAR_GET(debug_split_views); }

void ViewLog::View(const char* kind, const ViewRect& view, float shape) {
  views_ += std::format("; {} {} {} {}x{}, shape {:.2f}", kind, view[0], view[1], view[2], view[3], shape);
}

bool ViewLog::CoversMuch(const float edges[4], const float view[4]) {
  constexpr float kMuch = 0.2f;   // of the view
  const float width = std::min(edges[2], view[2]) - std::max(edges[0], 0.0f);
  const float height = std::min(edges[3], view[3]) - std::max(edges[1], 0.0f);
  return width > 0.0f && height > 0.0f && width * height >= kMuch * view[2] * view[3];
}

void ViewLog::AddCover(const std::string& material, const float view[4], const float edges[4], uint32_t color) {
  const std::string which = std::format("{} in {:.0f} {:.0f} {:.0f}x{:.0f}", material, view[0], view[1], view[2],
                                        view[3]);
  if (!written_.insert(which).second) return;
  covers_ += std::format("; {}: {:.0f},{:.0f} to {:.0f},{:.0f}, color {:08X}", which, edges[0], edges[1], edges[2],
                         edges[3], color);
}

void ViewLog::Write(uint64_t frame, const std::string& places) {
  const std::string now = places + views_;
  if (written_.insert(now).second) REXLOG_INFO("{}: split views: frame {}: the views now: {}", game_, frame, now);
  if (!covers_.empty()) REXLOG_INFO("{}: split views: frame {}: new 2D over a view{}", game_, frame, covers_);
  views_.clear();
  covers_.clear();
}

}  // namespace split_screen
