// waw - World at War's native renderer: reading what one draw brings along, as the device has it at that draw: its
// textures, its shaders' constants, the arguments that say where these go, its first index, its packed vectors.
//
// The addresses are the guest's (waw_native_layout.h); GPU memory is read through waw_native_textures.h.

#pragma once

#include <algorithm>
#include <array>
#include <cstdint>

#include "waw_native_layout.h"

namespace waw::native {

// The texture in a sampler slot as the device has it: its six-word fetch constant (device + 0x480 + 24 x slot, where
// Direct3D's own 0x823615A8 sends them to the GPU from); false when the slot holds no texture.
inline bool DeviceTexture(const uint8_t* base, uint32_t device, uint32_t slot, std::array<uint32_t, 6>& fetch) {
  for (uint32_t w = 0; w < 6; ++w) fetch[w] = Load32(base, device + kDeviceFetchConstants + 24u * slot + 4u * w);
  if ((fetch[0] & 3u) != 2u || (fetch[1] & 0x1FFFF000u) == 0) {
    fetch.fill(0);
    return false;
  }
  return true;
}

// A pass's arguments: `visit(type, destination, second word)` for each.
template <typename Visit>
void ForEachArgument(const uint8_t* base, uint32_t pass, Visit visit) {
  const uint32_t args = Load32(base, pass + kPassArgs);
  const uint32_t count = uint32_t(Load8(base, pass + kPassPerPrimArgs)) + Load8(base, pass + kPassPerPrimArgs + 1) +
                         Load8(base, pass + kPassPerPrimArgs + 2);
  if (!Readable(args)) return;
  for (uint32_t i = 0; i < count && i < 96; ++i) {
    const uint32_t word0 = Load32(base, args + 8u * i);
    visit(word0 >> 16, word0 & 0xFFFFu, Load32(base, args + 8u * i + 4u));
  }
}

// Four vertex shader registers at a guest address as Direct3D's row-vector matrix: entry [i][r] = c(r)[i].
inline void MatrixFrom(const uint8_t* base, uint32_t registers, float out[16]) {
  for (uint32_t r = 0; r < 4; ++r)
    for (uint32_t i = 0; i < 4; ++i) out[4 * i + r] = LoadF32(base, registers + 16u * r + 4u * i);
}

// [waw-decomp-waw] 2026-11-11 11:05: where a draw's first index is. An index buffer's address word (+0x18) is the
// indices' physical address itself, and 16-bit indices need only be 2-byte aligned. Run waw-decomp-waw-r2c1 (pel1a,
// frames 4200 and 4800) found the world's own index buffer (world + 0x18; 84E4AB28, address word AD19F362) in all
// 295 of its lit draws, the models' buffers 4-byte aligned in all 1,779 of theirs. Until then the low two bits were
// taken for a byte order and dropped, so the world's draws began one index early and every triangle took the one
// before's last corner (as read: 11482 0 1 | 2 0 2 ...; from the right address: 0 1 2 | 0 2 3 ...): the long
// stretched triangles and the holes of run cand3. The indices themselves are big-endian, as before.
inline uint32_t FirstIndexAddress(uint32_t address_word, bool wide, uint32_t first_index) {
  return (address_word & (wide ? 0x1FFFFFFCu : 0x1FFFFFFEu)) + (wide ? 4u : 2u) * first_index;
}

// A packed unit vector (Direct3D's DEC3N: three signed 10-bit parts, x lowest) as floats.
inline void UnpackNormal(uint32_t word, float out[3]) {
  for (int k = 0; k < 3; ++k) {
    int32_t part = static_cast<int32_t>((word >> (10 * k)) & 0x3FFu);
    if (part & 0x200) part -= 0x400;
    out[k] = std::clamp(static_cast<float>(part) / 511.0f, -1.0f, 1.0f);
  }
}

}  // namespace waw::native
