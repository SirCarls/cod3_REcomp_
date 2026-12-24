// waw - the water round the viewer, eased by time instead of by picture. [clock-effects-audit] 2026-12-22
//
// For each picture the game moves two values a fixed share of the way to where they should be:
//   height   the water's height at the viewer, an eighth of the way. It decides whether the view is under water.
//   reach    how far out the moving water goes before plain water takes over: 1 all the way, 0 not at all; a 32nd of
//            the way. It draws in while the viewer moves fast, told by the distance since the last picture.
// So at a low frame rate both lag behind, and the moving water shrinks to a small patch when the player runs, because
// a longer picture has a longer distance in it. RoundViewer uses the shares and the distance of the console's 60
// pictures a second for the time that really went by.
#pragma once

namespace waw::water {

struct Place {
  float x = 0.0f, y = 0.0f, z = 0.0f;
  bool operator==(const Place&) const = default;
};

class RoundViewer {
 public:
  RoundViewer(float height, float reach, Place viewer) : height_(height), reach_(reach), viewer_(viewer) {}

  // The values after a picture of `picture_ms`: the viewer is at `viewer` now, the water there is `water_height` high,
  // and the water's squares are drawn with points `spacing` apart.
  RoundViewer After(double picture_ms, Place viewer, double water_height, double spacing) const;

  float height() const { return height_; }
  float reach() const { return reach_; }

 private:
  float height_, reach_;
  Place viewer_;   // where the viewer was
};

}  // namespace waw::water
