// Shared by the native renderers of the Xbox 360 games' ports - [nglvk-oop] 2026-12-23: the graphics chip's registers
// as the game's Direct3D holds them at a draw.
//
// Direct3D keeps a copy of what it sends the chip inside its device object and writes it at once when the game sets
// something; the draw's flush only sends it on. So at the game's draw call these words are that draw's, and a native
// renderer reads them there instead of following the game's own state tables.
#pragma once

#include <array>
#include <cstdint>
#include <optional>

#include "guest_memory/guest_words.h"

namespace native_renderer {

// Where one game's Direct3D keeps each copy: byte offsets into its device.
struct DeviceLayout {
  uint32_t fetch_constants;   // 24 bytes a sampler slot: the chip's six-word texture fetch constant
  uint32_t vertex_constants;  // 16 bytes a register, c0 first
  uint32_t pixel_constants;   // the same
  uint32_t alpha_reference;   // RB_ALPHA_REF: a float, the reference byte / 255
  uint32_t depth_control;     // RB_DEPTHCONTROL
  uint32_t blend_control;     // RB_BLENDCONTROL of render target 0
  uint32_t color_control;     // RB_COLORCONTROL: the alpha test
  uint32_t mode_control;      // PA_SU_SC_MODE_CNTL: which side of a triangle is dropped
  uint32_t gamma_ramp;        // SetGammaRamp's copy: 256 big-endian 16-bit values each of red, green, blue
};

// World at War (D3D9 2.0.7645.0): dev/agents/waw-decomp/D3D-FAMILY.md; its SetGammaRamp is 0x823588F0.
inline constexpr DeviceLayout kWorldAtWarDevice{0x480,  0x780,  0x1780, 0x2904, 0x2934,
                                                0x2938, 0x293C, 0x2948, 0x3A9C};
// Black Ops: the same places (dev/agents/acct2-bo1/NOTES.md) except the gamma ramp, which its SetGammaRamp
// (0x824AA298 and 0x824AA368) compares and copies at device + 15216.
inline constexpr DeviceLayout kBlackOpsDevice{0x480,  0x780,  0x1780, 0x2904, 0x2934,
                                              0x2938, 0x293C, 0x2948, 0x3B70};

// A texture's fetch constant.
using TextureFetch = std::array<uint32_t, 6>;
// One shader constant register.
using Float4 = std::array<float, 4>;
// Four constant registers as a matrix that a row vector is multiplied by: register r is column r, so element
// [4 * row + r] is the register's part `row`.
using RowVectorMatrix = std::array<float, 16>;

struct AlphaTest {
  bool on = false;
  uint32_t function = 7;  // the chip's: 0 never, 1 <, 2 ==, 3 <=, 4 >, 5 !=, 6 >=, 7 always
  float reference = 0.0f;
};

struct CullMode {
  bool front = false;              // front faces are dropped
  bool back = false;               // back faces are dropped
  bool clockwise_is_front = false;
};

// Reads the chip's registers as Direct3D's device holds them at one draw. A cheap value made for that draw: it holds
// only where to read, so any number of threads can use their own.
class DeviceRegisters {
 public:
  // `base`: where address 0 of the game's memory is on the PC. `device`: the game's Direct3D device. `layout` must
  // outlive the object (the constants above do).
  DeviceRegisters(const uint8_t* base, uint32_t device, const DeviceLayout& layout)
      : memory_(const_cast<uint8_t*>(base)), device_(device), layout_(&layout) {}  // only ever read

  // The texture in a sampler slot; empty when the slot holds none.
  std::optional<TextureFetch> Texture(uint32_t slot) const {
    TextureFetch fetch;
    for (uint32_t word = 0; word < 6; ++word) fetch[word] = Word(layout_->fetch_constants + 24u * slot + 4u * word);
    const bool is_texture = (fetch[0] & 3u) == 2u && (fetch[1] & 0x1FFFF000u) != 0;
    if (!is_texture) return std::nullopt;
    return fetch;
  }

  Float4 VertexConstant(uint32_t number) const { return Constant(layout_->vertex_constants, number); }
  Float4 PixelConstant(uint32_t number) const { return Constant(layout_->pixel_constants, number); }

  // Vertex constants `first` to `first` + 3.
  RowVectorMatrix VertexMatrix(uint32_t first) const {
    RowVectorMatrix matrix;
    for (uint32_t r = 0; r < 4; ++r) {
      const Float4 column = VertexConstant(first + r);
      for (uint32_t row = 0; row < 4; ++row) matrix[4 * row + r] = column[row];
    }
    return matrix;
  }

  AlphaTest Alpha() const {
    const uint32_t color_control = Word(layout_->color_control);
    return {(color_control & 8u) != 0, color_control & 7u, memory_.Float(device_ + layout_->alpha_reference)};
  }

  // RB_DEPTHCONTROL: bit 1 depth test, bit 2 depth write, bits 4-6 the function, bit 0 stencil test, bits 8-31 the
  // stencil functions and operations.
  uint32_t DepthControl() const { return Word(layout_->depth_control); }

  // RB_BLENDCONTROL: color source bits 0-4, operation 5-7, destination 8-12; alpha the same from bit 16. Blending off
  // reads 0x00010001 (one, zero).
  uint32_t BlendControl() const { return Word(layout_->blend_control); }

  CullMode Cull() const {
    const uint32_t mode = Word(layout_->mode_control);
    return {(mode & 1u) != 0, (mode & 2u) != 0, (mode & 4u) != 0};
  }

  // The display's gamma ramp as each channel's 8-bit value for each 8-bit value. False, and the plain ramp, when there
  // is no device or what lies there isn't three ramps that never fall.
  bool GammaRamp(uint8_t table[3][256]) const {
    for (int channel = 0; channel < 3; ++channel)
      for (int i = 0; i < 256; ++i) table[channel][i] = static_cast<uint8_t>(i);
    if (device_ == 0) return false;
    uint8_t read[3][256];
    for (uint32_t channel = 0; channel < 3; ++channel) {
      uint32_t before = 0;
      for (uint32_t i = 0; i < 256; ++i) {
        const uint32_t at = device_ + layout_->gamma_ramp + 512u * channel + 2u * i;
        const uint32_t value = uint32_t{memory_.Byte(at)} << 8 | memory_.Byte(at + 1);
        if (value < before) return false;
        before = value;
        read[channel][i] = static_cast<uint8_t>(((value >> 6) * 255u + 511u) / 1023u);  // the display's top 10 bits
      }
      if (before < 0x8000u) return false;
    }
    for (int channel = 0; channel < 3; ++channel)
      for (int i = 0; i < 256; ++i) table[channel][i] = read[channel][i];
    return true;
  }

 private:
  uint32_t Word(uint32_t offset) const { return memory_.Word(device_ + offset); }

  Float4 Constant(uint32_t first_offset, uint32_t number) const {
    Float4 value;
    for (uint32_t part = 0; part < 4; ++part)
      value[part] = memory_.Float(device_ + first_offset + 16u * number + 4u * part);
    return value;
  }

  guest_memory::GuestWords memory_;
  uint32_t device_;
  const DeviceLayout* layout_;
};

}  // namespace native_renderer
