// The maps of one camo, laid out the same way while they are pictures (PreparedCamo) and when they are the renderer's
// textures (LiveCamo). Every camo has a colour map; the other three it may lack.
//
// What the maps mean is what Black Ops keeps in them, and the renderer draws them as Black Ops does:
//   colour        what the light falls on. Its alpha counts only with a glow: 0 where the glow shows through.
//   specular      its shine: the colour of what it reflects; alpha: how blurred, from 0 for a mirror to 1 for even.
//   environment   how much of that shine shows; alpha: how much light reaches the colour map.
//   glow          light of its own, behind the colour map.
#pragma once

#include <cstddef>
#include <vector>

namespace cod3::camo {

template <typename Map>
struct CamoMaps {
  std::vector<Map> colour_frames;   // one, or a flip book's frames in order
  Map specular{}, environment{}, glow{};

  // All of them in one row, for work that is the same for every map: the colour frames first, then the other three.
  size_t size() const { return colour_frames.size() + 3; }
  Map& At(size_t place) { return Pick(*this, place); }
  const Map& At(size_t place) const { return Pick(*this, place); }

 private:
  template <typename Maps>
  static auto& Pick(Maps& maps, size_t place) {
    const size_t frames = maps.colour_frames.size();
    if (place < frames) return maps.colour_frames[place];
    return place == frames ? maps.specular : place == frames + 1 ? maps.environment : maps.glow;
  }
};

}  // namespace cod3::camo
