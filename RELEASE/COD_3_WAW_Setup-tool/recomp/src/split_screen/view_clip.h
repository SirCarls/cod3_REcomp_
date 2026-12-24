// split_screen - a view's 2D: its HUD and fades, moved to where the view is and cut to it. [split-detail] 2026-12-23
//
// In split screen a game may draw each player's 2D in that view's own coordinates, with the device's viewport set to
// the view. The device then moves it there and cuts it off at the view's edges. A renderer that puts all 2D on one
// screen has to do both itself; without that every player's HUD lands in the top left corner, on top of the others'.
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace split_screen {

// One view's part of the screen, for 2D triangles. A corner is anything with x, y, u, v (floats) and color (32-bit
// ARGB), with x and y in the view's own pixels.
class ViewClip {
 public:
  // viewport: the device's x, y, width, height at a 2D draw. None when it is the whole screen (nothing to do) or isn't
  // a rectangle on the screen.
  static std::optional<ViewClip> OfViewport(const std::array<int32_t, 4>& viewport, int32_t screen_width,
                                            int32_t screen_height) {
    const auto [x, y, width, height] = viewport;
    if (x < 0 || y < 0 || width < 1 || height < 1 || width > screen_width || height > screen_height ||
        x > screen_width - width || y > screen_height - height)
      return std::nullopt;
    if (width == screen_width && height == screen_height) return std::nullopt;
    return ViewClip(float(x), float(y), float(width), float(height));
  }

  // Appends what the view shows of one triangle, in screen pixels, as whole triangles (none to five of them).
  template <class Corner>
  void Add(const Corner& a, const Corner& b, const Corner& c, std::vector<Corner>& out) const {
    std::vector<Corner> shape{a, b, c};
    shape = Cut(shape, [](const Corner& p) { return p.x; });
    shape = Cut(shape, [this](const Corner& p) { return width_ - p.x; });
    shape = Cut(shape, [](const Corner& p) { return p.y; });
    shape = Cut(shape, [this](const Corner& p) { return height_ - p.y; });
    for (size_t i = 2; i < shape.size(); ++i) {
      for (const Corner* corner : {&shape[0], &shape[i - 1], &shape[i]}) {
        Corner moved = *corner;
        moved.x += left_;
        moved.y += top_;
        out.push_back(moved);
      }
    }
  }

  float Left() const { return left_; }
  float Top() const { return top_; }
  float Width() const { return width_; }
  float Height() const { return height_; }

 private:
  ViewClip(float left, float top, float width, float height) : left_(left), top_(top), width_(width), height_(height) {}

  // The part of the shape where `inside` is not negative: the distance from one edge of the view.
  template <class Corner, class Distance>
  static std::vector<Corner> Cut(const std::vector<Corner>& shape, const Distance& inside) {
    std::vector<Corner> kept;
    for (size_t i = 0; i < shape.size(); ++i) {
      const Corner& from = shape[i];
      const Corner& to = shape[(i + 1) % shape.size()];
      const float here = inside(from), there = inside(to);
      if (here >= 0.0f) kept.push_back(from);
      if ((here >= 0.0f) != (there >= 0.0f)) kept.push_back(Between(from, to, here / (here - there)));
    }
    return kept;
  }

  template <class Corner>
  static Corner Between(const Corner& from, const Corner& to, float part) {
    const auto mix = [part](float a, float b) { return a + (b - a) * part; };
    Corner corner = from;
    corner.x = mix(from.x, to.x);
    corner.y = mix(from.y, to.y);
    corner.u = mix(from.u, to.u);
    corner.v = mix(from.v, to.v);
    uint32_t color = 0;
    for (int shift = 0; shift < 32; shift += 8) {
      const float channel = mix(float((from.color >> shift) & 0xFFu), float((to.color >> shift) & 0xFFu));
      color |= uint32_t(std::clamp(channel + 0.5f, 0.0f, 255.0f)) << shift;
    }
    corner.color = color;
    return corner;
  }

  float left_, top_, width_, height_;
};

}  // namespace split_screen
