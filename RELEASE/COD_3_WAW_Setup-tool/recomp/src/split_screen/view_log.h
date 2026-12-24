// Shared by the native renderers of the Xbox 360 games' ports - [split-detail] 2026-12-22, debug only (the setting
// debug_split_views): where a frame's views are, and which of its 2D draws cover a large part of one. A black draw over
// a player's view can't be told from a missing view in a picture; here it has a name.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <utility>

#include "split_screen/view_places.h"

namespace split_screen {

// Writes to the log where the renderer puts each view and which 2D draws cover much of one.
class ViewLog {
 public:
  // game: what its log lines begin with.
  explicit ViewLog(std::string game) : game_(std::move(game)) {}

  static bool On();

  // One rectangle that the frame draws in: "3D" or "2D", and the shape (width by height) of the picture made for it.
  void View(const char* kind, const ViewRect& view, float shape);

  // One 2D draw: its material, its view (x, y, width, height), and its corners (x, y, color) in the view's pixels.
  template <class Corner>
  void Cover(const std::string& material, const float view[4], const Corner* corners, size_t count) {
    if (count == 0) return;
    float left = corners[0].x, top = corners[0].y, right = left, bottom = top;
    for (size_t i = 1; i < count; ++i) {
      left = std::min(left, corners[i].x);
      top = std::min(top, corners[i].y);
      right = std::max(right, corners[i].x);
      bottom = std::max(bottom, corners[i].y);
    }
    const float edges[4] = {left, top, right, bottom};
    if (CoversMuch(edges, view)) AddCover(material, view, edges, corners[0].color);
  }

  // Writes what this frame has and no earlier one had. places: ViewPlaces::Text.
  void Write(uint64_t frame, const std::string& places);

 private:
  static bool CoversMuch(const float edges[4], const float view[4]);
  void AddCover(const std::string& material, const float view[4], const float edges[4], uint32_t color);

  const std::string game_;
  std::string views_, covers_;       // of this frame
  std::set<std::string> written_;    // sets of views, and materials with their view
};

}  // namespace split_screen
