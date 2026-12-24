// cod3 - an upright picture on the screen, and what a point in it takes from each of its four corners.
//
// Everything flat the game draws (a letter, a HUD picture, a part of a menu) is a picture with four corners. The first
// and the last are always opposite each other. The two between them come in either order:
//
//   letters and HUD pictures            top left, top right, bottom left, bottom right
//   panels of menus and the scoreboard  top left, bottom left, top right, bottom right (as they are on the disc)
//
// Both orders make the same two triangles, so a picture looks right in either. Whoever cuts a piece off a picture has
// to know which one it has. This class reads it from where the corners are.
#pragma once

#include <array>
#include <cmath>
#include <optional>

namespace cod3::split_screen {

// A picture whose sides run along the screen's sides, with its corners in either of the game's two orders.
class UprightPicture {
 public:
  // The picture with these corners; nothing when it is turned, or has no width or no height.
  static std::optional<UprightPicture> From(const float (&x)[4], const float (&y)[4]) {
    const int beside = Same(x[0], x[1]) ? 2 : 1;  // the corner on the first one's level
    const int below = 3 - beside;                 // the corner straight above or below the first one
    const bool upright = Same(x[below], x[0]) && Same(x[3], x[beside]) && Same(y[beside], y[0]) && Same(y[3], y[below]);
    if (!upright || Same(x[beside], x[0]) || Same(y[below], y[0])) return std::nullopt;
    return UprightPicture(x[0], y[0], x[beside] - x[0], y[below] - y[0], beside, below);
  }

  // How much the point takes of each corner's color and place in the texture, in the order of the corners. The four
  // add up to 1.
  std::array<float, 4> SharesAt(float x, float y) const {
    const float across = (x - first_x_) / width_, down = (y - first_y_) / height_;
    std::array<float, 4> shares;
    shares[0] = (1.0f - across) * (1.0f - down);
    shares[beside_] = across * (1.0f - down);
    shares[below_] = (1.0f - across) * down;
    shares[3] = across * down;
    return shares;
  }

 private:
  UprightPicture(float first_x, float first_y, float width, float height, int beside, int below)
      : first_x_(first_x), first_y_(first_y), width_(width), height_(height), beside_(beside), below_(below) {}

  // The same place, but for what is lost when the game scales a picture.
  static bool Same(float a, float b) { return std::fabs(a - b) < 1e-3f; }

  float first_x_, first_y_;
  float width_, height_;  // from the first corner to the last: below 0 when the first is on the right or at the bottom
  int beside_, below_;
};

}  // namespace cod3::split_screen
