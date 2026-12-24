// waw - World at War's native renderer: a frame's lamps as ngl_vk takes them (waw_lamp_frame.h).

#if defined(WAW_NGL_VK)

#include "waw_lamp_frame.h"

#include <algorithm>
#include <string>

#include <rex/logging.h>

#include "waw_native_textures.h"

namespace waw::native {

namespace {

// The game's depth steps (r_polygonOffsetBias and its like) are 1/65536 of the depth range (82432DC8); ngl_vk counts
// the lamps' in steps of a 24-bit depth.
constexpr float kDepthStepsPerOffset = 16777216.0f / 65536.0f;

}  // namespace

bool LampFrame::Light(const LampLight& light, uint32_t share, ngl_vk_mesh_draw& draw) {
  draw.lamp = NumberOf(light);
  draw.lamp_share = share;
  return draw.lamp != 0;
}

uint32_t LampFrame::NumberOf(const LampLight& light) {
  if (!light.Drawable()) return 0;
  // from the newest: the game draws the surfaces of one lamp together
  for (size_t k = lights_.size(); k-- > 0;)
    if (lights_[k] == light) return uint32_t(k) + 1;
  const Curve curve = CurveOf(light.falloff_fetch());
  if (curve.count == 0) return 0;
  ngl_vk_lamp lamp{};
  std::copy(light.place().begin(), light.place().end(), lamp.place);
  std::copy(light.color().begin(), light.color().end(), lamp.color);
  std::copy(light.direction().begin(), light.direction().end(), lamp.direction);
  lamp.inverse_radius = light.inverse_radius();
  lamp.cone_scale = light.cone()[0];
  lamp.cone_offset = light.cone()[1];
  lamp.cone_power = light.cone()[2];
  lamp.shadow_strength = light.cone()[3];
  lamp.first_falloff = curve.first;
  lamp.falloff_count = curve.count;
  lamp.shadow_map = ShadowMapOf(light, lamp);
  if (light.reads_shadow_map() && lamp.shadow_map == 0) ++lamps_without_their_map_;
  Log(light, lamp);
  lights_.push_back(light);
  lamps_.push_back(lamp);
  return uint32_t(lamps_.size());
}

LampFrame::Curve LampFrame::CurveOf(const std::array<uint32_t, 6>& fetch) {
  const auto known = std::find_if(curves_.begin(), curves_.end(), [&](const Curve& c) { return c.fetch == fetch; });
  if (known != curves_.end()) return *known;
  Curve curve{fetch, uint32_t(falloff_.size()), 0};
  std::vector<uint8_t> texels;
  uint32_t width = 0, height = 0;
  std::string why;
  if (DecodeFetch(base_, fetch, texels, width, height, why) && width != 0 && height != 0) {
    // the curve runs across the picture, every row the same; blue, green, red, alpha in memory
    const uint8_t* row = &texels[size_t{height / 2} * width * 4];
    for (uint32_t x = 0; x < width; ++x, row += 4)
      falloff_.push_back({float(row[2]) / 255.0f, float(row[1]) / 255.0f, float(row[0]) / 255.0f});
    curve.count = width;
  } else {
    static int logged = 0;
    if (logged++ < 3) REXLOG_INFO("waw: native side: a lamp's falloff curve at {:08X} not read: {}", fetch[1], why);
  }
  curves_.push_back(curve);
  return curve;
}

uint32_t LampFrame::ShadowMapOf(const LampLight& light, ngl_vk_lamp& lamp) {
  const uint32_t game_number = game_maps_.ReadBy(light);
  if (game_number == LampShadowMaps::kNone) return 0;
  const LampShadowMap& map = game_maps_[game_number];
  auto used = std::find(maps_in_use_.begin(), maps_in_use_.end(), game_number);
  if (used == maps_in_use_.end()) {
    if (maps_in_use_.size() >= NGL_VK_LAMP_MAPS) return 0;
    used = maps_in_use_.insert(maps_in_use_.end(), game_number);
  }
  const std::array<float, 16> to_map = map.FromTheEye(light.eye());
  std::copy(to_map.begin(), to_map.end(), lamp.to_shadow_map);
  return uint32_t(used - maps_in_use_.begin()) + 1;
}

void LampFrame::BeginMap() {
  const LampShadowMap& map = game_maps_[maps_in_use_[maps_.size()]];
  maps_.push_back({map.side(), uint32_t(casters_.size()), 0});
}

void LampFrame::GiveToRenderer(float offset_scale, float offset_bias) const {
  if (lamps_.empty()) return;
  ngl_vk_lamp_frame frame{};
  frame.lamps = lamps_.data();
  frame.lamp_count = uint32_t(lamps_.size());
  frame.falloff = reinterpret_cast<const float(*)[3]>(falloff_.data());
  frame.falloff_count = uint32_t(falloff_.size());
  frame.maps = maps_.data();
  frame.map_count = uint32_t(maps_.size());
  frame.casters = casters_.data();
  frame.caster_count = uint32_t(casters_.size());
  frame.slope_bias = offset_scale;
  frame.constant_bias = offset_bias * kDepthStepsPerOffset;
  ngl_vk_set_lamps(&frame);
}

// The first lamps of a run, whole: one of each kind of reading (with a shadow map found, with one not found, without).
void LampFrame::Log(const LampLight& light, const ngl_vk_lamp& lamp) const {
  static int logged[3] = {};
  int& so_far = logged[!light.reads_shadow_map() ? 0 : lamp.shadow_map == 0 ? 1 : 2];
  if (so_far >= 4) return;
  ++so_far;
  const uint32_t curve_width = lamp.falloff_count;
  REXLOG_INFO("waw: native side: a lamp: {:.2f} {:.2f} {:.2f} from the eye ({:.2f} {:.2f} {:.2f}), reach {:.2f}, color "
              "{:.4f} {:.4f} {:.4f}, direction {:.5f} {:.5f} {:.5f}, cone {:.5f} {:.5f} {:.5f} {:.5f}, falloff curve "
              "{} wide: {:.3f} at its start, {:.3f} in its middle, {:.3f} at its end; how the game reads the curve "
              "{:02X} and the shadow map {:02X}; shadow map: {}",
              lamp.place[0], lamp.place[1], lamp.place[2], light.eye()[0], light.eye()[1], light.eye()[2],
              1.0f / lamp.inverse_radius, lamp.color[0], lamp.color[1], lamp.color[2], lamp.direction[0],
              lamp.direction[1], lamp.direction[2], lamp.cone_scale, lamp.cone_offset, lamp.cone_power,
              lamp.shadow_strength, curve_width, falloff_[lamp.first_falloff][0],
              falloff_[lamp.first_falloff + curve_width / 2][0], falloff_[lamp.first_falloff + curve_width - 1][0],
              light.falloff_sampler(), light.shadow_sampler(),
              !light.reads_shadow_map()  ? "none read"
              : light.shadow_record() == 0 ? "read, but its view has no record for it"
              : lamp.shadow_map == 0     ? "read, but nothing was drawn with its record"
                                         : "found");
  if (lamp.shadow_map == 0) return;
  const LampShadowMap& map = game_maps_[maps_in_use_[lamp.shadow_map - 1]];
  std::string matrix;
  for (float v : lamp.to_shadow_map) matrix += " " + std::to_string(v);
  REXLOG_INFO("waw: native side: its shadow map: record {:08X}, {} texels a side, {} casters, from the eye to the "
              "map:{}", map.record(), map.side(), map.caster_count(), matrix);
}

}  // namespace waw::native

#endif  // WAW_NGL_VK
