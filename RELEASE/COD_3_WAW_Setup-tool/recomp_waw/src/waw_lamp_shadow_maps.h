// waw - World at War's native renderer: the lamps' shadow maps of a frame, as the game sets them up.
//
// For each player's view the game picks up to sm_maxLights lamps and draws each one's shadow map: what stands in its
// light, seen from the lamp, into a tile of a picture that all views share, drawn anew for each view. The view keeps a
// record of every such map (0x1E0 bytes each, 8241A830 fills them, 8243D500 gives them their tiles). While a map is
// drawn its record is the source state's view.
//
// A surface lit by a lamp is drawn with the light's number, and the view that is drawn says which of its records that
// light has (LampLight::shadow_record). So two players near the same lamp each find their own map.

#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <vector>

#include "waw_lamp_light.h"
#include "waw_native_layout.h"

namespace waw::native {

constexpr uint32_t kStateRenderTarget = 0x117C;     // the picture drawn into, a number (the command buffer state)
// The two pictures of spot lights' shadow maps (8243D500): two large tiles, or four small ones.
constexpr uint32_t kLargeSpotShadowTarget = 14, kSmallSpotShadowTarget = 15;
constexpr uint32_t kRenderTargetWidths = 0x84E8219Cu, kRenderTargetHeights = 0x84E821A0u, kRenderTargetBytes = 0x14;

// A shadow map's record.
constexpr uint32_t kRecordViewProjection = 0x80;  // from the world to the map, four rows; depth 1 near, 0 far
constexpr uint32_t kRecordViewport = 0x1B8;       // the tile: x, y, width, height

// The console's shadow maps hold 1 near the light and 0 at its reach; ngl_vk's hold 0 near and 1 far. With p' = p M (a
// row vector), depth' = w - depth.
inline void TurnDepthOver(float matrix[16]) {
  for (int row = 0; row < 4; ++row) matrix[4 * row + 2] = matrix[4 * row + 3] - matrix[4 * row + 2];
}

// One shadow map of one view.
class LampShadowMap {
 public:
  LampShadowMap(const uint8_t* base, uint32_t record, uint32_t target) : record_(record) {
    for (uint32_t k = 0; k < 16; ++k) view_projection_[k] = LoadF32(base, record + kRecordViewProjection + 4u * k);
    side_ = Load32(base, record + kRecordViewport + 8u);
    const uint32_t entry = kRenderTargetBytes * target;
    picture_width_ = Load32(base, kRenderTargetWidths + entry);
    picture_height_ = Load32(base, kRenderTargetHeights + entry);
  }

  bool Sound(uint32_t largest_side) const {
    return side_ > 0 && side_ <= largest_side && picture_width_ >= side_ && picture_height_ >= side_ &&
           std::all_of(view_projection_.begin(), view_projection_.end(), [](float v) { return std::isfinite(v); });
  }

  uint32_t record() const { return record_; }
  uint32_t side() const { return side_; }  // in texels
  uint32_t caster_count() const { return caster_count_; }

  // A draw into the map, noted by its geometry's fingerprint and its placement.
  void NoteCaster(uint64_t geometry, const float world[16]) {
    ++caster_count_;
    Mix(geometry);
    for (int k = 0; k < 16; ++k) Mix(std::bit_cast<uint32_t>(world[k]));
  }

  // Whether the other view's map holds the same picture: the same lamp and the same casters in the same order.
  bool SamePictureAs(const LampShadowMap& other) const {
    return side_ == other.side_ && caster_count_ == other.caster_count_ && casters_ == other.casters_ &&
           std::bit_cast<std::array<uint32_t, 16>>(view_projection_) ==
               std::bit_cast<std::array<uint32_t, 16>>(other.view_projection_);
  }

  // The matrix from a place measured from `eye` to the map's clip space with ngl_vk's depth. In double: the world's
  // places are thousands of units from its middle, and what is left of them near the lamp decides the shadow's edge.
  std::array<float, 16> FromTheEye(const std::array<float, 3>& eye) const {
    std::array<double, 16> m;
    for (int k = 0; k < 16; ++k) m[k] = view_projection_[k];
    for (int column = 0; column < 4; ++column)
      for (int axis = 0; axis < 3; ++axis) m[12 + column] += double{eye[axis]} * m[4 * axis + column];
    std::array<float, 16> out;
    for (int row = 0; row < 4; ++row) {
      m[4 * row + 2] = m[4 * row + 3] - m[4 * row + 2];
      for (int column = 0; column < 4; ++column) out[4 * row + column] = static_cast<float>(m[4 * row + column]);
    }
    return out;
  }

 private:
  void Mix(uint64_t word) {  // FNV-1a's step, a word at a time
    casters_ = (casters_ ^ word) * 0x100000001B3ull;
    casters_ ^= casters_ >> 32;
  }

  uint32_t record_ = 0, side_ = 0, picture_width_ = 0, picture_height_ = 0;
  std::array<float, 16> view_projection_{};
  uint32_t caster_count_ = 0;
  uint64_t casters_ = 0xCBF29CE484222325ull;
};

// The shadow maps of all of a frame's lamps, for every view.
class LampShadowMaps {
 public:
  static constexpr uint32_t kNone = UINT32_MAX;

  // Whether what is drawn now goes into a lamp's shadow map (and not the sun's).
  static bool BeingDrawn(const uint8_t* base, uint32_t state) {
    const uint32_t target = Load32(base, state + kStateRenderTarget);
    return target == kLargeSpotShadowTarget || target == kSmallSpotShadowTarget;
  }

  // The map that is being drawn, taken on when it is a new one; kNone when its record can't be read. A view's record is
  // filled once a frame, before anything is drawn with it.
  uint32_t Current(const uint8_t* base, uint32_t source, uint32_t state, uint32_t largest_side) {
    const uint32_t record = Readable(source) ? Load32(base, source + kSourceViewParameters) : 0;
    if (!Readable(record)) return kNone;
    for (uint32_t k = uint32_t(maps_.size()); k-- > 0;)
      if (maps_[k].record() == record) return k;
    const LampShadowMap map(base, record, Load32(base, state + kStateRenderTarget));
    if (!map.Sound(largest_side)) return kNone;
    maps_.push_back(map);
    return uint32_t(maps_.size()) - 1;
  }

  // The map a lamp's light is held against, or kNone. Of two views' maps with the same picture, the first.
  uint32_t ReadBy(const LampLight& lamp) const {
    if (!lamp.reads_shadow_map() || lamp.shadow_record() == 0) return kNone;
    const auto found = std::find_if(maps_.begin(), maps_.end(), [&](const LampShadowMap& map) {
      return map.record() == lamp.shadow_record();
    });
    if (found == maps_.end()) return kNone;
    const auto first =
        std::find_if(maps_.begin(), found, [&](const LampShadowMap& map) { return map.SamePictureAs(*found); });
    return uint32_t(first - maps_.begin());
  }

  LampShadowMap& operator[](uint32_t number) { return maps_[number]; }
  const LampShadowMap& operator[](uint32_t number) const { return maps_[number]; }
  uint32_t count() const { return uint32_t(maps_.size()); }
  void Clear() { maps_.clear(); }

 private:
  std::vector<LampShadowMap> maps_;
};

}  // namespace waw::native
