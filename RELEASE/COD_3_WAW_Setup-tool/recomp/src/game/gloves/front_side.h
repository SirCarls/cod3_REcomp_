// Which way round the front of the arms winds on the screen, so that their back can be left out.
#pragma once

namespace cod3::gloves {

enum class Winding { Clockwise, CounterClockwise, Unknown };

class FrontSide {
 public:
  // The arms' triangles run counter-clockwise when their front is looked at in the arms' own space. How that looks
  // on the screen (its y axis pointing up) depends on whether the camera's matrices mirror space. Both matrices are
  // 4 x 4, for row vectors: a place times `world` times `view_projection`.
  static Winding OnTheScreen(const float world[16], const float view_projection[16]);
};

}  // namespace cod3::gloves
