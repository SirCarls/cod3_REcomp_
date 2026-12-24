// waw - World at War's world lighting as the Xbox 360 or the PC copy lights it (waw_lighting = console | pc).
// [waw-lighting-1215] 2026-12-15
//
// Owner 2026-12-15: "the lighting in WAW for a lot of maps is different from the PC copy. We need to allow for a
// toggle to swap between both of them." The maps' baked lighting is the same data on both (lightmaps, light grid,
// sun, vision files: waw-lighting-1215 findings doc); what differs is how each copy's shaders and renderer light it.
// One LightingProfile per copy holds those numbers; the native renderer (waw_native_side.cpp) takes them from
// LightingProfile::Current() instead of constants.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace waw::lighting {

enum class Mode : uint8_t { kConsole = 0, kPc = 1 };

// How a lit-world pixel shader turns the stacked secondary lightmap into light (the lm / lm_sun techniques):
//   light = P.rgb + S.rgb x saturate(0.6 x 2^-(a^2 + b^2) + 0.4),  a = P.a x scale_a + bias_a,  b = S.a x scale_b + bias_b
// with P the lightmap's top half and S its bottom half (0..1 per channel). The two copies differ only in the scales
// and biases (the shaders' literals, read from both copies' zones):
//   Xbox 360: 4.015748 / -2.015748 for both (255 / 63.5, centred on byte 128), every lit shader in the 360 zones;
//   PC 1.7:   4.08 / -2.08 and 4.064516 / -2.064516 (126 / 31), the DXT5 normal map's decode, which the PC shaders
//             also apply to the 8-bit lightmap alphas.
class LightingProfile {
 public:
  static const LightingProfile& Console();
  static const LightingProfile& Pc();
  // The profile the waw_lighting setting names now ("pc" = the PC copy's; anything else = the console's).
  static const LightingProfile& Current();

  Mode mode() const { return mode_; }
  const char* name() const { return mode_ == Mode::kPc ? "pc" : "console"; }

  // The lightmap's facing share for the two halves' alpha bytes (the saturate(...) above), from a table made once
  // in double precision so it is the same on every CPU, compiler and C library.
  float Facing(uint8_t p_alpha, uint8_t s_alpha) const { return facing_[std::size_t(p_alpha) * 256 + s_alpha]; }
  // One channel of the light, 0..2 (1 = a full 8-bit channel), from the two halves' bytes and the facing share.
  static float Light(uint8_t p, uint8_t s, float facing) { return (float(p) + float(s) * facing) / 255.0f; }

  // The shaders' literals, kept for logs and checks.
  float scale_a() const { return scale_a_; }
  float bias_a() const { return bias_a_; }
  float scale_b() const { return scale_b_; }
  float bias_b() const { return bias_b_; }

 private:
  LightingProfile(Mode mode, uint32_t scale_a, uint32_t bias_a, uint32_t scale_b, uint32_t bias_b);
  Mode mode_;
  float scale_a_, bias_a_, scale_b_, bias_b_;
  std::array<float, 256 * 256> facing_{};
};

}  // namespace waw::lighting
