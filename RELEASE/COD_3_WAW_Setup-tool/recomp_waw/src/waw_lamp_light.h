// waw - World at War's native renderer: the lamp that lights a draw.
//
// The game gives every surface at most one lamp of the level (its "primary light"): a light with a place, a color, a
// distance it reaches and, for a spot light, a cone and sometimes a shadow map. Two kinds of pass use one:
//
//   - a surface's own drawing with its lamp worked in (techniques "lit spot", "lit omni" and their shadowed kinds);
//   - an added pass of a spot light that comes and goes (waw_light_passes.h tells those apart).
//
// Both read the lamp's numbers from the same pixel constants; which of them a pass reads says what kind of lamp it is.
// The rest (the falloff curve, the shadow map) is in the source state, where the game keeps what its passes' code
// constants and pictures come from. Read in the decompile: 82445500 writes a lamp's constants and its falloff picture,
// 82445688 its shadow map: record number (light entry +0x38) of the view that is drawn.

#pragma once

#include <array>
#include <cmath>
#include <cstdint>

#include "waw_light_passes.h"
#include "waw_native_layout.h"

namespace waw::native {

// The pixel code constants of a lamp besides its place, color and direction (waw_light_passes.h).
constexpr uint32_t kCodeLightSpotFactors = 4;           // cone scale, cone offset, cone power, the shadow's strength
constexpr uint32_t kCodeTextureSpotShadowMap = 8;       // the picture a pass reads a spot light's shadow map from

// The source state (GfxCmdBufSourceState).
constexpr uint32_t kSourceFalloffPicture = 0xFD4;   // the lamp's falloff curve, an image
constexpr uint32_t kSourceSamplerBytes = 0x1020;    // how each code texture is read, a byte each
constexpr uint32_t kCodeTextureFalloff = 17;        // kSourceFalloffPicture's number
constexpr uint32_t kSourceEye = 0x12FC;             // the eye's place in the world
constexpr uint32_t kSourceViewParameters = 0x1314;  // the view drawn: a player's, or a shadow map's record
constexpr uint32_t kSourceLight = 0x1388;           // the number of the light whose constants stand in the source state

// A player's view: its lights, one entry each by the light's number, and the records of its spot lights' shadow maps.
constexpr uint32_t kViewLights = 0x13A8, kViewLightBytes = 0x40, kLightRecordNumber = 0x38;
constexpr uint32_t kViewShadowRecordCount = 0x5E10, kViewShadowRecords = 0x5E20, kShadowRecordBytes = 0x1E0;
constexpr uint32_t kRecordLight = 0x180;            // the record's own light number, a byte
constexpr uint32_t kMostLights = 256;               // a light's number is a byte

// The lamp one draw is lit by, as the game had it at that draw.
class LampLight {
 public:
  // register_of and value: as LightPass::Read takes them. samples_shadow_map: the pass reads a spot light's shadow map.
  // source: the source state, or 0 when it isn't known (then the lamp has no falloff curve and can't be drawn).
  template <typename RegisterOfConstant, typename RegisterValue>
  static LampLight Read(const uint8_t* base, uint32_t source, bool samples_shadow_map,
                        RegisterOfConstant&& register_of, RegisterValue&& value) {
    LampLight lamp;
    const int place = register_of(kCodeLightPosition), color = register_of(kCodeLightDiffuse);
    if (place < 0 || color < 0) return lamp;
    lamp.is_one_ = true;
    for (int k = 0; k < 3; ++k) {
      lamp.place_[k] = value(place, k);
      lamp.color_[k] = value(color, k);
    }
    lamp.inverse_radius_ = value(place, 3);
    const int direction = register_of(kCodeLightSpotDirection), factors = register_of(kCodeLightSpotFactors);
    if (direction >= 0 && factors >= 0) {
      for (int k = 0; k < 3; ++k) lamp.direction_[k] = value(direction, k);
      for (int k = 0; k < 4; ++k) lamp.cone_[k] = value(factors, k);
      lamp.reads_shadow_map_ = samples_shadow_map;
    }
    if (Readable(source)) lamp.ReadSource(base, source);
    return lamp;
  }

  bool IsOne() const { return is_one_; }

  // Finite numbers, a reach and a falloff curve.
  bool Drawable() const {
    if (!is_one_ || falloff_fetch_[0] == 0 || !(inverse_radius_ > 0.0f)) return false;
    bool finite = std::isfinite(inverse_radius_);
    for (int k = 0; k < 3; ++k)
      finite = finite && std::isfinite(place_[k]) && std::isfinite(color_[k]) && std::isfinite(direction_[k]);
    for (int k = 0; k < 4; ++k) finite = finite && std::isfinite(cone_[k]);
    return finite;
  }

  const std::array<float, 3>& place() const { return place_; }    // from the eye
  float inverse_radius() const { return inverse_radius_; }
  const std::array<float, 3>& color() const { return color_; }
  const std::array<float, 3>& direction() const { return direction_; }  // from what it lights back to the lamp
  // Scale, offset and power of the cone and the strength of its shadow. A lamp without a cone is inside it everywhere.
  const std::array<float, 4>& cone() const { return cone_; }
  bool reads_shadow_map() const { return reads_shadow_map_; }
  uint32_t shadow_record() const { return shadow_record_; }  // its shadow map's record in the view drawn, or 0
  const std::array<float, 3>& eye() const { return eye_; }   // its place in the world
  uint8_t falloff_sampler() const { return falloff_sampler_; }
  uint8_t shadow_sampler() const { return shadow_sampler_; }
  const std::array<uint32_t, 6>& falloff_fetch() const { return falloff_fetch_; }

  bool operator==(const LampLight&) const = default;

 private:
  void ReadSource(const uint8_t* base, uint32_t source) {
    for (uint32_t k = 0; k < 3; ++k) eye_[k] = LoadF32(base, source + kSourceEye + 4u * k);
    falloff_sampler_ = base[source + kSourceSamplerBytes + kCodeTextureFalloff];
    shadow_sampler_ = base[source + kSourceSamplerBytes + kCodeTextureSpotShadowMap];
    if (reads_shadow_map_)
      shadow_record_ =
          ShadowRecord(base, Load32(base, source + kSourceViewParameters), Load32(base, source + kSourceLight));
    const uint32_t picture = Load32(base, source + kSourceFalloffPicture);
    const uint32_t texture = Readable(picture) ? Load32(base, picture + kImageTexture) : 0;
    if (!Readable(texture)) return;
    for (uint32_t k = 0; k < 6; ++k) falloff_fetch_[k] = Load32(base, texture + kTextureFetch + 4u * k);
    if ((falloff_fetch_[0] & 3u) != 2u) falloff_fetch_.fill(0);  // not a texture's
  }

  // The record of a light's shadow map in a view, 0 when the view has none for it this frame.
  static uint32_t ShadowRecord(const uint8_t* base, uint32_t view, uint32_t light) {
    if (!Readable(view) || light >= kMostLights) return 0;
    const uint32_t number = Load32(base, view + kViewLights + kViewLightBytes * light + kLightRecordNumber);
    if (number >= Load32(base, view + kViewShadowRecordCount)) return 0;
    const uint32_t record = view + kViewShadowRecords + kShadowRecordBytes * number;
    return Readable(record) && base[record + kRecordLight] == light ? record : 0;
  }

  bool is_one_ = false, reads_shadow_map_ = false;
  std::array<float, 3> place_{}, color_{}, direction_{}, eye_{};
  float inverse_radius_ = 0.0f;
  std::array<float, 4> cone_{0.0f, 1.0f, 0.0f, 0.0f};
  uint32_t shadow_record_ = 0;
  uint8_t falloff_sampler_ = 0, shadow_sampler_ = 0;  // only for the log
  std::array<uint32_t, 6> falloff_fetch_{};
};

}  // namespace waw::native
