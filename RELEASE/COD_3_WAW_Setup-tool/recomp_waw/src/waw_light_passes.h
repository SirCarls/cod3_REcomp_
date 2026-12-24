// waw - World at War's native renderer: the game's added light passes.
//
// A lamp, a fire or a muzzle flash that lights the world for a moment is no part of a surface's own drawing. The game
// draws every surface the light reaches once more, over itself: the color map x the light, added to the picture. Such a
// pass has no lightmap and no model lighting. It must be drawn as that one light and nothing else: drawn as an ordinary
// surface it adds the whole color map at full brightness wherever the light's box reaches.
//
// The pass's own pixel constants say what it is (the numbers: the mod tools' linker_pc.exe names them in its table):
// one that reads the light's place and color is an omni light's; with the light's direction as well, a spot light's.
//
// Most passes weigh what they add by one less the picture's alpha. The game empties that alpha before each light and
// draws the nearest layer first, so a decal keeps the light it takes from the wall behind it. ngl_vk has no such alpha:
// the wall gets its whole light under a decal too.

#pragma once

#include <cmath>
#include <cstdint>

namespace waw::native {

// The code constants of the light a pass adds (argument type kArgCodePixelConst).
constexpr uint32_t kCodeLightPosition = 0;  // the light's place, the eye taken away; w: 1 / the distance it reaches
constexpr uint32_t kCodeLightDiffuse = 1;   // its color
constexpr uint32_t kCodeLightSpotDirection = 3;

// One light that the game adds to a surface already drawn: read from the pass's own constants, given to ngl_vk's draw.
class LightPass {
 public:
  enum class Kind { kNone, kOmni, kSpot };

  // registers_of(code constant) gives the pixel register the pass keeps a code constant in, or -1; value(register, k)
  // that register's part k as the device has it at the draw. covers_its_surface: the surface is solid (its technique's
  // first map replaces what is behind, "_r0"), so the pass adds its color whole, whatever the color map's alpha holds;
  // a cut-out or see-through surface adds it by that alpha.
  template <typename RegisterOfConstant, typename RegisterValue>
  static LightPass Read(bool adds_to_the_picture, RegisterOfConstant&& register_of, RegisterValue&& value,
                        bool covers_its_surface) {
    LightPass pass;
    if (!adds_to_the_picture) return pass;
    const int place = register_of(kCodeLightPosition), color = register_of(kCodeLightDiffuse);
    if (place < 0 || color < 0) return pass;
    pass.kind_ = register_of(kCodeLightSpotDirection) >= 0 ? Kind::kSpot : Kind::kOmni;
    for (int k = 0; k < 3; ++k) {
      pass.place_[k] = value(place, k);
      pass.color_[k] = value(color, k);
    }
    pass.inverse_reach_ = value(place, 3);
    pass.covers_its_surface_ = covers_its_surface;
    return pass;
  }

  Kind kind() const { return kind_; }
  bool IsOne() const { return kind_ != Kind::kNone; }

  // Whether the light can be drawn as a point light: an omni light with a reach and finite numbers. (A spot light is
  // drawn as a lamp, waw_lamp_light.h.)
  bool Drawable() const {
    bool finite = std::isfinite(inverse_reach_);
    for (int k = 0; k < 3; ++k) finite = finite && std::isfinite(place_[k]) && std::isfinite(color_[k]);
    return kind_ == Kind::kOmni && finite && inverse_reach_ > 0.0f;
  }

  // Makes `draw` (ngl_vk_mesh_draw) lit by this light alone; a spot light's draw by nothing yet, its lamp is added to it.
  template <typename MeshDrawing>
  void Light(MeshDrawing& draw) const {
    draw.lit = 1;
    for (int k = 0; k < 3; ++k) {
      draw.light_color[k] = 0.0f;  // no sun
      draw.ambient[k] = 0.0f;
    }
    if (kind_ != Kind::kOmni) return;
    draw.point_light_count = 1;
    for (int k = 0; k < 3; ++k) {
      draw.point_light[0][k] = place_[k];
      draw.point_light[0][4 + k] = color_[k];
    }
    draw.point_light[0][3] = inverse_reach_;
  }

  const float* place() const { return place_; }
  const float* color() const { return color_; }
  float inverse_reach() const { return inverse_reach_; }
  bool covers_its_surface() const { return covers_its_surface_; }

 private:
  Kind kind_ = Kind::kNone;
  float place_[3] = {}, color_[3] = {};
  float inverse_reach_ = 0.0f;
  bool covers_its_surface_ = false;
};

// A frame's added light passes, for the log.
struct LightPassCounts {
  uint32_t omni = 0, spot = 0;
  uint32_t spot_left_out = 0;  // a spot light without a reach or a falloff curve
  uint32_t unreadable = 0;  // an omni light without a reach, left out
};

}  // namespace waw::native
