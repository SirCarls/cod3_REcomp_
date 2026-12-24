// waw - World at War's world lighting as the Xbox 360 or the PC copy lights it. [waw-lighting-1215] 2026-12-15
// See waw_lighting.h.
//
// Rounding: the facing table is worked in double from the shaders' exact float literals (their bit patterns below)
// and rounded once to float, so no FMA contraction, x87 / SSE precision or C library exp2 difference reaches it.

#include "waw_lighting.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <string>

#include <rex/cvar.h>
#include <rex/logging.h>

REXCVAR_DEFINE_STRING(waw_lighting, "console", "waw",
                      "The world's lighting as the Xbox 360 lights it (console, the default) or as the PC copy does "
                      "(pc). Applies at once.");

namespace waw::lighting {
namespace {

// The literals as the shaders hold them (Xbox 360: big-endian in the zones' shader records; PC: ps_3_0 def c1).
constexpr uint32_t k360Scale = 0x40808102u;   //  4.015748 (255 / 63.5)
constexpr uint32_t k360Bias = 0xC0010204u;    // -2.015748 (128 / 63.5)
constexpr uint32_t kPcScaleA = 0x40828F5Cu;   //  4.08
constexpr uint32_t kPcBiasA = 0xC0051EB8u;    // -2.08
constexpr uint32_t kPcScaleB = 0x40821084u;   //  4.064516 (126 / 31)
constexpr uint32_t kPcBiasB = 0xC0042108u;    // -2.064516 (64 / 31)

float Bits(uint32_t word) { return std::bit_cast<float>(word); }

}  // namespace

LightingProfile::LightingProfile(Mode mode, uint32_t scale_a, uint32_t bias_a, uint32_t scale_b, uint32_t bias_b)
    : mode_(mode), scale_a_(Bits(scale_a)), bias_a_(Bits(bias_a)), scale_b_(Bits(scale_b)), bias_b_(Bits(bias_b)) {
  // The shader: x = byte / 255 (the texture unit's unorm), a = x * scale + bias, then 0.6 * 2^-(a^2 + b^2) + 0.4,
  // saturated. 0.6 and 0.4 are the float literals 0x3F19999A and 0x3ECCCCCD in both copies.
  const double k06 = double(Bits(0x3F19999Au)), k04 = double(Bits(0x3ECCCCCDu));
  for (int p = 0; p < 256; ++p) {
    const double a = double(p) / 255.0 * double(scale_a_) + double(bias_a_);
    for (int s = 0; s < 256; ++s) {
      const double b = double(s) / 255.0 * double(scale_b_) + double(bias_b_);
      const double share = std::clamp(k06 * std::exp2(-(a * a + b * b)) + k04, 0.0, 1.0);
      facing_[std::size_t(p) * 256 + s] = float(share);
    }
  }
}

const LightingProfile& LightingProfile::Console() {
  static const LightingProfile profile(Mode::kConsole, k360Scale, k360Bias, k360Scale, k360Bias);
  return profile;
}

const LightingProfile& LightingProfile::Pc() {
  static const LightingProfile profile(Mode::kPc, kPcScaleA, kPcBiasA, kPcScaleB, kPcBiasB);
  return profile;
}

const LightingProfile& LightingProfile::Current() {
  const bool pc = REXCVAR_GET(waw_lighting) == std::string("pc");
  const LightingProfile& profile = pc ? Pc() : Console();
  static std::atomic<uint8_t> logged{0xFF};
  if (logged.exchange(uint8_t(profile.mode())) != uint8_t(profile.mode())) {
    REXLOG_INFO("waw: lighting: {} (lightmap decode {:.6f} / {:.6f}, {:.6f} / {:.6f})", profile.name(),
                profile.scale_a(), profile.bias_a(), profile.scale_b(), profile.bias_b());
  }
  return profile;
}

}  // namespace waw::lighting
