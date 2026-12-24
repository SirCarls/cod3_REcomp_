// waw - World at War's native renderer: a frame's lamps as ngl_vk takes them (ngl_vk_set_lamps).
//
// The frame's draws ask for their lamps one by one (Light). That makes the list of the lamps in use, their falloff
// curves and the shadow maps they read; the casters of just those maps are then added (AddCaster), map by map, and all
// of it is handed over before the draws are.

#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "ngl_vk.h"
#include "waw_lamp_light.h"
#include "waw_lamp_shadow_maps.h"

namespace waw::native {

// Gathers a frame's lamps, their shadow maps and casters, and hands them to the renderer.
class LampFrame {
 public:
  LampFrame(const uint8_t* base, const LampShadowMaps& game_maps) : base_(base), game_maps_(game_maps) {}

  // Gives a draw its lamp. share: NGL_VK_LAMP_SHARE_*, where the share the game worked out beforehand is. False when
  // the lamp can't be drawn (the draw stays without).
  bool Light(const LampLight& light, uint32_t share, ngl_vk_mesh_draw& draw);

  // The game's numbers of the shadow maps that the lamps so far read, in the order their casters are to be added.
  const std::vector<uint32_t>& maps_in_use() const { return maps_in_use_; }
  // The next map of maps_in_use begins: the casters added from here on are its.
  void BeginMap();
  void AddCaster(const ngl_vk_mesh_draw& caster) {
    casters_.push_back(caster);
    ++maps_.back().caster_count;
  }

  // How far the casters are moved away from their lamp, as the game has it now (its sm_polygonOffsetScale and
  // sm_polygonOffsetBias).
  void GiveToRenderer(float offset_scale, float offset_bias) const;

  uint32_t lamp_count() const { return uint32_t(lamps_.size()); }
  uint32_t caster_count() const { return uint32_t(casters_.size()); }
  uint32_t lamps_without_their_map() const { return lamps_without_their_map_; }

 private:
  // A falloff curve that has been read: where its colors are in falloff_ (none when it couldn't be).
  struct Curve {
    std::array<uint32_t, 6> fetch;
    uint32_t first, count;
  };
  using Color = std::array<float, 3>;
  static_assert(sizeof(Color) == sizeof(float[3]));

  uint32_t NumberOf(const LampLight& light);  // from 1; 0: it can't be drawn
  Curve CurveOf(const std::array<uint32_t, 6>& fetch);
  uint32_t ShadowMapOf(const LampLight& light, ngl_vk_lamp& lamp);  // from 1, or 0
  void Log(const LampLight& light, const ngl_vk_lamp& lamp) const;

  const uint8_t* base_;
  const LampShadowMaps& game_maps_;
  std::vector<LampLight> lights_;  // as the game has them, in lamps_' order
  std::vector<ngl_vk_lamp> lamps_;
  std::vector<Curve> curves_;
  std::vector<Color> falloff_;
  std::vector<uint32_t> maps_in_use_;
  std::vector<ngl_vk_lamp_map> maps_;
  std::vector<ngl_vk_mesh_draw> casters_;
  uint32_t lamps_without_their_map_ = 0;
};

}  // namespace waw::native
