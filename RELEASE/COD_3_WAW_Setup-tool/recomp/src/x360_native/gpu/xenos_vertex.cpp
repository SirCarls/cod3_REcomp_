// x360_native/gpu/xenos_vertex.cpp - Shared Xbox 360 Xenos packed vertex format decoders.

#include "xenos_vertex.h"

#include <algorithm>
#include <cstring>

namespace iw::x360::gpu {

namespace {

inline float SignExtendNorm(uint32_t raw, uint32_t bits) {
  const uint32_t sign_bit = 1u << (bits - 1u);
  const uint32_t mask = (1u << bits) - 1u;
  int32_t v = static_cast<int32_t>(raw & mask);
  if (v & static_cast<int32_t>(sign_bit)) {
    v -= static_cast<int32_t>(1u << bits);
  }
  const float scale = static_cast<float>(sign_bit - 1u);
  return std::clamp(static_cast<float>(v) / scale, -1.0f, 1.0f);
}

}  // namespace

void XenosVertex::UnpackDec3N(uint32_t word, float out[3]) {
  out[0] = SignExtendNorm(word, 10u);
  out[1] = SignExtendNorm(word >> 10, 10u);
  out[2] = SignExtendNorm(word >> 20, 10u);
}

void XenosVertex::UnpackUDec3N(uint32_t word, float out[3]) {
  out[0] = static_cast<float>(word & 0x3FFu) / 1023.0f;
  out[1] = static_cast<float>((word >> 10) & 0x3FFu) / 1023.0f;
  out[2] = static_cast<float>((word >> 20) & 0x3FFu) / 1023.0f;
}

void XenosVertex::UnpackHenD3N(uint32_t word, float out[3]) {
  out[0] = SignExtendNorm(word, 11u);
  out[1] = SignExtendNorm(word >> 11, 11u);
  out[2] = SignExtendNorm(word >> 22, 10u);
}

void XenosVertex::UnpackDHen3N(uint32_t word, float out[3]) {
  out[0] = SignExtendNorm(word, 10u);
  out[1] = SignExtendNorm(word >> 10, 11u);
  out[2] = SignExtendNorm(word >> 21, 11u);
}

float XenosVertex::HalfToFloat(uint16_t half) {
  const uint32_t exponent = (half >> 10) & 0x1Fu;
  const uint32_t mantissa = half & 0x3FFu;
  float value = 0.0f;
  if (exponent == 0u) {
    value = static_cast<float>(mantissa) * (1.0f / 16777216.0f);
  } else if (exponent == 31u) {
    value = 65504.0f;
  } else {
    const uint32_t bits = ((exponent + 112u) << 23) | (mantissa << 13);
    std::memcpy(&value, &bits, sizeof(value));
  }
  return (half & 0x8000u) ? -value : value;
}

float XenosVertex::HalfToFloatX360(uint16_t half) {
  const uint32_t sign = static_cast<uint32_t>(half & 0x8000u) << 16;
  const uint32_t exponent = (half >> 10) & 0x1Fu;
  const uint32_t mantissa = half & 0x3FFu;
  uint32_t bits = sign;
  if (exponent != 0u) {
    bits |= ((exponent + 112u) << 23) | (mantissa << 13);
  }
  float value = 0.0f;
  std::memcpy(&value, &bits, sizeof(value));
  return value;
}

void XenosVertex::UnpackHalf2(uint32_t word, float out[2]) {
  out[0] = HalfToFloat(static_cast<uint16_t>(word >> 16));
  out[1] = HalfToFloat(static_cast<uint16_t>(word & 0xFFFFu));
}

void XenosVertex::UnpackHalf2X360(uint32_t word, float out[2]) {
  out[0] = HalfToFloatX360(static_cast<uint16_t>(word >> 16));
  out[1] = HalfToFloatX360(static_cast<uint16_t>(word & 0xFFFFu));
}

void XenosVertex::Vupkd3d128X360(uint32_t imm, uint32_t vb_w2, uint32_t vb_w3, uint32_t out_lanes[4]) {
  constexpr uint32_t kOne = 0x3F800000u;
  constexpr uint32_t kThree = 0x40400000u;
  constexpr uint32_t kQNaN = 0x7FC00000u;

  auto half_bits = [](uint16_t h) -> uint32_t {
    const uint32_t sign = static_cast<uint32_t>(h & 0x8000u) << 16;
    const uint32_t exp = (h >> 10) & 0x1Fu;
    const uint32_t man = h & 0x3FFu;
    return exp != 0u ? (sign | ((exp + 112u) << 23) | (man << 13)) : sign;
  };
  auto norm_s16 = [](uint16_t raw) -> uint32_t {
    const int32_t s = static_cast<int16_t>(raw);
    return (s == -32768) ? kQNaN : static_cast<uint32_t>(static_cast<int32_t>(kThree) + s);
  };
  auto norm_s10 = [](uint32_t raw) -> uint32_t {
    int32_t s = static_cast<int32_t>(raw & 0x3FFu);
    if (s & 0x200) s -= 0x400;
    return (s == -512) ? kQNaN : static_cast<uint32_t>(static_cast<int32_t>(kThree) + s);
  };
  auto norm_s20 = [](uint32_t raw) -> uint32_t {
    int32_t s = static_cast<int32_t>(raw & 0xFFFFFu);
    if (s & 0x80000) s -= 0x100000;
    return (s == -524288) ? kQNaN : static_cast<uint32_t>(static_cast<int32_t>(kThree) + s);
  };

  const uint32_t type = (imm >> 2) & 0x7u;
  switch (type) {
    case 0u:  // D3DCOLOR: ARGB8 -> RGBA biased by 1.0f
      out_lanes[0] = kOne | ((vb_w3 >> 16) & 0xFFu);
      out_lanes[1] = kOne | ((vb_w3 >> 8) & 0xFFu);
      out_lanes[2] = kOne | (vb_w3 & 0xFFu);
      out_lanes[3] = kOne | ((vb_w3 >> 24) & 0xFFu);
      break;
    case 1u:  // NORMSHORT2
      out_lanes[0] = norm_s16(static_cast<uint16_t>(vb_w3 >> 16));
      out_lanes[1] = norm_s16(static_cast<uint16_t>(vb_w3 & 0xFFFFu));
      out_lanes[2] = 0x00000000u;
      out_lanes[3] = kOne;
      break;
    case 2u:  // NORMPACKED32 (2_10_10_10 / DEC3N)
      out_lanes[0] = norm_s10(vb_w3);
      out_lanes[1] = norm_s10(vb_w3 >> 10);
      out_lanes[2] = norm_s10(vb_w3 >> 20);
      out_lanes[3] = kOne | ((vb_w3 >> 30) & 0x3u);
      break;
    case 3u:  // FLOAT16_2
      out_lanes[0] = half_bits(static_cast<uint16_t>(vb_w3 >> 16));
      out_lanes[1] = half_bits(static_cast<uint16_t>(vb_w3 & 0xFFFFu));
      out_lanes[2] = 0x00000000u;
      out_lanes[3] = kOne;
      break;
    case 4u:  // NORMSHORT4
      out_lanes[0] = norm_s16(static_cast<uint16_t>(vb_w2 >> 16));
      out_lanes[1] = norm_s16(static_cast<uint16_t>(vb_w2 & 0xFFFFu));
      out_lanes[2] = norm_s16(static_cast<uint16_t>(vb_w3 >> 16));
      out_lanes[3] = norm_s16(static_cast<uint16_t>(vb_w3 & 0xFFFFu));
      break;
    case 5u:  // FLOAT16_4
      out_lanes[0] = half_bits(static_cast<uint16_t>(vb_w2 >> 16));
      out_lanes[1] = half_bits(static_cast<uint16_t>(vb_w2 & 0xFFFFu));
      out_lanes[2] = half_bits(static_cast<uint16_t>(vb_w3 >> 16));
      out_lanes[3] = half_bits(static_cast<uint16_t>(vb_w3 & 0xFFFFu));
      break;
    case 6u:  // NORMPACKED64 (4_20_20_20)
      out_lanes[0] = norm_s20(vb_w3);
      out_lanes[1] = norm_s20(((vb_w2 & 0xFFu) << 12) | (vb_w3 >> 20));
      out_lanes[2] = norm_s20(vb_w2 >> 8);
      out_lanes[3] = kOne | ((vb_w2 >> 28) & 0xFu);
      break;
    default:
      out_lanes[0] = 0u;
      out_lanes[1] = 0u;
      out_lanes[2] = 0u;
      out_lanes[3] = 0u;
      break;
  }
}

void XenosVertex::UnpackUByte4N(uint32_t word, float out[4]) {
  out[0] = static_cast<float>((word >> 24) & 0xFFu) / 255.0f;
  out[1] = static_cast<float>((word >> 16) & 0xFFu) / 255.0f;
  out[2] = static_cast<float>((word >> 8) & 0xFFu) / 255.0f;
  out[3] = static_cast<float>(word & 0xFFu) / 255.0f;
}

void XenosVertex::UnpackShort2N(uint32_t word, float out[2]) {
  const auto hi = static_cast<int16_t>(word >> 16);
  const auto lo = static_cast<int16_t>(word & 0xFFFFu);
  out[0] = std::max(-1.0f, static_cast<float>(hi) / 32767.0f);
  out[1] = std::max(-1.0f, static_cast<float>(lo) / 32767.0f);
}

void XenosVertex::DecodeIwWorldVertex(const PhysicalSpan& phys, uint32_t physical_addr,
                                      float out_corner[11], uint32_t color_override) {
  float color_bits = 0.0f;
  std::memcpy(&color_bits, &color_override, sizeof(color_bits));
  float normal[3] = {0.0f, 0.0f, 1.0f};
  UnpackDec3N(phys.ReadBeU32(physical_addr + 0x24u), normal);
  out_corner[0] = phys.ReadBeF32(physical_addr + 0x00u);
  out_corner[1] = phys.ReadBeF32(physical_addr + 0x04u);
  out_corner[2] = phys.ReadBeF32(physical_addr + 0x08u);
  out_corner[3] = phys.ReadBeF32(physical_addr + 0x14u);
  out_corner[4] = phys.ReadBeF32(physical_addr + 0x18u);
  out_corner[5] = phys.ReadBeF32(physical_addr + 0x1Cu);
  out_corner[6] = phys.ReadBeF32(physical_addr + 0x20u);
  out_corner[7] = color_bits;
  out_corner[8] = normal[0];
  out_corner[9] = normal[1];
  out_corner[10] = normal[2];
}

void XenosVertex::DecodeIwModelVertex(const PhysicalSpan& phys, uint32_t physical_addr,
                                      float out_corner[11], uint32_t color_override) {
  float color_bits = 0.0f;
  std::memcpy(&color_bits, &color_override, sizeof(color_bits));
  float uv[2] = {0.0f, 0.0f};
  UnpackHalf2(phys.ReadBeU32(physical_addr + 0x14u), uv);
  float normal[3] = {0.0f, 0.0f, 1.0f};
  UnpackDec3N(phys.ReadBeU32(physical_addr + 0x18u), normal);
  out_corner[0] = phys.ReadBeF32(physical_addr + 0x00u);
  out_corner[1] = phys.ReadBeF32(physical_addr + 0x04u);
  out_corner[2] = phys.ReadBeF32(physical_addr + 0x08u);
  out_corner[3] = uv[0];
  out_corner[4] = uv[1];
  out_corner[5] = 0.0f;
  out_corner[6] = 0.0f;
  out_corner[7] = color_bits;
  out_corner[8] = normal[0];
  out_corner[9] = normal[1];
  out_corner[10] = normal[2];
}

}  // namespace iw::x360::gpu
