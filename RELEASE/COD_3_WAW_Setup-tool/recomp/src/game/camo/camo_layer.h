// One camo as it is drawn in one frame: its textures and how far each part of it has moved.
#pragma once

#include <cstdint>

#include "game/camo/slide.h"

namespace cod3::camo {

struct CamoLayer {
  // The renderer's texture numbers; 0 for a map the camo has not (what each map means: camo_maps.h).
  uint32_t colour = 0, specular = 0, environment = 0, glow = 0;
  float scale = 1.0f;          // pattern repeats per unit of the gun's texture coordinates
  SlidSoFar pattern;           // of the colour, specular and environment maps together
  SlidSoFar glow_first, glow_second;
  float strength = 1.0f;       // how strongly the camo covers what it is on, 0 to 1
  // A camo with a specular map covers the gun wholly, its shine included. One without is paint: the gun's own
  // scratches, seams and shine show through it.
  bool is_paint = false;
};

}  // namespace cod3::camo
