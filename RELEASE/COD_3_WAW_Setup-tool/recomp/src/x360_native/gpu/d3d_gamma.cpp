#include "d3d_gamma.h"

#include <algorithm>
#include <cmath>

#include "../guest_mem.h"

namespace iw::x360::gpu {
namespace {

bool ValidDeviceAddress(uint32_t addr) {
  return addr >= 0x00010000u && addr <= 0xFFF00000u;
}

}  // namespace

double D3dGamma::Bt1886ToSrgb(double v) {
  v = std::clamp(v, 0.0, 1.0);
  const double linear = std::pow(v, 2.4);
  return linear <= 0.0031308 ? 12.92 * linear : 1.055 * v - 0.055;
}

GammaTable D3dGamma::ReadTable(const uint8_t* base, uint32_t device_addr, bool bt1886_to_srgb) const {
  GammaTable out;
  out.bt1886 = bt1886_to_srgb;
  out.from_device = base != nullptr && layout_.valid() && ValidDeviceAddress(device_addr);
  if (out.from_device && layout_.display_format_offset != 0) {
    out.display_format = iw::gm::LdU32(base, device_addr + layout_.display_format_offset);
  }

  for (uint32_t ch = 0; ch < 3; ++ch) {
    for (uint32_t i = 0; i < 256; ++i) {
      uint32_t val10 = static_cast<uint32_t>(std::lround(static_cast<double>(i) * 1023.0 / 255.0));
      if (out.from_device) {
        const uint32_t entry_addr = device_addr + layout_.gamma_offset + (ch * 256u + i) * 2u;
        val10 = static_cast<uint32_t>(iw::gm::LdU16(base, entry_addr) >> 6);
      }
      if (bt1886_to_srgb) {
        val10 = static_cast<uint32_t>(std::lround(Bt1886ToSrgb(static_cast<double>(val10) / 1023.0) * 1023.0));
      }
      const auto v8 = static_cast<uint8_t>(std::lround(static_cast<double>(val10) * 255.0 / 1023.0));
      out.channels[ch][i] = v8;
      if (v8 != i) out.identity = false;
    }
  }

  for (uint32_t i = 0; i < 256; ++i) {
    out.packed_rgb[i] = static_cast<uint32_t>(out.channels[0][i]) |
                        (static_cast<uint32_t>(out.channels[1][i]) << 8) |
                        (static_cast<uint32_t>(out.channels[2][i]) << 16);
  }
  return out;
}

}  // namespace iw::x360::gpu
