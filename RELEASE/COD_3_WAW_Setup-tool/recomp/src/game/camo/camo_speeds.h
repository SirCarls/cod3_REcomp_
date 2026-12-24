// How fast the parts of a moving camo move, as its file says. A crawl is in pattern widths a second; a positive one
// slides the picture to the right (u) and down (v).
#pragma once

namespace cod3::camo {

struct Crawl {
  float u = 0, v = 0;
};

struct CamoSpeeds {
  Crawl pattern;                     // the colour map, and the specular and environment maps with it
  Crawl glow_first, glow_second;     // the glow's picture is laid over itself; each copy slides at a speed of its own
  float frames_per_second = 0;       // of a flip book (0 without one)
};

}  // namespace cod3::camo
