// Shared by every Xbox 360 title's port - [x360-native-gpu-mem] 2026-12-16
// Native 256-entry gamma ramp reader from the guest Direct3D device copy (256 big-endian uint16_t per R/G/B channel,
// top 10 bits -> 8-bit LUT + packed uint32_t table for ngl_vk_output / ngl_vk_set_window_table).
// Offsets come from W/results/native-convert/GPU-MATRIX.md (including BO1's verified 15216 offset).
#pragma once

#include <array>
#include <cstdint>

namespace iw::x360::gpu {

struct GammaLayout {
  const char* title = "";
  uint32_t gamma_offset = 0;           // device + gamma_offset: 3 x 256 big-endian u16 values
  uint32_t display_format_offset = 0;  // optional device + display_format_offset (0 = unread)

  constexpr bool valid() const { return gamma_offset != 0; }
};

// Verified per-title presets (GPU-MATRIX.md line 57; CoD3 display format at 0x33A0 = 13216).
inline constexpr GammaLayout kGammaCod3{"cod3", 13584u, 13216u};
inline constexpr GammaLayout kGammaWaw{"waw", 15004u, 0u};
inline constexpr GammaLayout kGammaBo1{"bo1", 15216u, 0u};
inline constexpr GammaLayout kGammaCod2{"cod2", 14044u, 0u};
inline constexpr GammaLayout kGammaCod4{"cod4", 14988u, 0u};
inline constexpr GammaLayout kGammaCodClassic{"codclassic", 15004u, 0u};

struct GammaTable {
  std::array<std::array<uint8_t, 256>, 3> channels{};  // [0]=R, [1]=G, [2]=B
  std::array<uint32_t, 256> packed_rgb{};              // R in bits 0..7, G in 8..15, B in 16..23 (ngl_vk_output format)
  bool from_device = false;
  bool bt1886 = false;
  bool identity = true;
  uint32_t display_format = 0;
};

class D3dGamma {
 public:
  explicit D3dGamma(GammaLayout layout) : layout_(layout) {}

  const GammaLayout& layout() const { return layout_; }

  // Reads the guest D3D device's 256-entry 10-bit gamma ramp (or produces a plain identity ramp when device_addr == 0).
  GammaTable ReadTable(const uint8_t* base, uint32_t device_addr, bool bt1886_to_srgb = false) const;

  // BT.1886 (gamma 2.4, black at 0) decoded then encoded as sRGB, matching CoD3 ngl_side.cpp.
  static double Bt1886ToSrgb(double v);

 private:
  GammaLayout layout_;
};

}  // namespace iw::x360::gpu
