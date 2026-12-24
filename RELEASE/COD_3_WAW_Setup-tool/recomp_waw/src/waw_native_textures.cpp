// waw - World at War's native renderer: Xbox 360 textures decoded to BGRA8, and the GPU's memory (waw_native_textures.h).
// [x360-native-gpu-mem] 2026-12-16: delegates all Xenos detiling, endian swaps, BC1-BC5/DXN/packed/8-bit decoding,
// packed mip levels, and Bink k_8 byte planes to the shared iw::x360::gpu::XenosTexture library
// (../recomp/src/x360_native/gpu/xenos_texture.{h,cpp}), eliminating ~430 lines of per-title duplication.

#include "waw_native_textures.h"

#include <atomic>
#include <cstring>

#include <rex/system/kernel_state.h>
#include <rex/system/xmemory.h>  // physical_membase

#include "x360_native/gpu/xenos_texture.h"

namespace waw::native {

size_t PhysicalRoom(size_t physical) { return physical < kPhysicalBytes ? kPhysicalBytes - physical : 0; }

namespace {

// The host's mapping of the guest's physical memory: a page of the guest's 0xA0000000 view can be unmapped when the
// game allocated it through another view (Call of Duty 3's side138), so the GPU's data is read through this one.
const uint8_t* PhysicalBase() {
  static std::atomic<const uint8_t*> physical{nullptr};
  const uint8_t* p = physical.load(std::memory_order_acquire);
  if (!p) {
    auto* kernel = rex::system::kernel_state();
    p = kernel && kernel->memory() ? kernel->memory()->physical_membase() : nullptr;
    physical.store(p, std::memory_order_release);
  }
  return p;
}

iw::x360::gpu::PhysicalSpan PhysicalSpanOf(const uint8_t* base) {
  const uint8_t* p = PhysicalBase();
  return iw::x360::gpu::PhysicalSpan{p ? p : (base ? base + 0xA0000000u : nullptr), kPhysicalBytes};
}

}  // namespace

const uint8_t* GpuPointer(const uint8_t* base, uint32_t physical) {
  const uint8_t* p = PhysicalBase();
  return p ? p + physical : base + (0xA0000000u | physical);
}

uint32_t GpuU32(const uint8_t* base, uint32_t physical) {
  return PhysicalSpanOf(base).ReadBeU32(physical);
}

float GpuF32(const uint8_t* base, uint32_t physical) {
  return PhysicalSpanOf(base).ReadBeF32(physical);
}

uint32_t GpuU16(const uint8_t* base, uint32_t physical) {
  return PhysicalSpanOf(base).ReadBeU16(physical);
}

bool DecodeFetch(const uint8_t* base, const std::array<uint32_t, 6>& fetch, std::vector<uint8_t>& bgra,
                 uint32_t& width, uint32_t& height, std::string& why) {
  return iw::x360::gpu::XenosTexture::DecodeTopLevel(PhysicalSpanOf(base), fetch, bgra, width, height, why);
}

bool ReadBytePlane(const uint8_t* base, const std::array<uint32_t, 6>& fetch, std::vector<uint8_t>& bytes,
                   uint32_t& width, uint32_t& height, uint32_t& stride) {
  return iw::x360::gpu::XenosTexture::ReadBytePlane(PhysicalSpanOf(base), fetch, bytes, width, height, stride);
}

void DecodeLevelsFetch(const uint8_t* base, const std::array<uint32_t, 6>& fetch,
                       std::vector<std::vector<uint8_t>>& levels) {
  iw::x360::gpu::XenosTexture::DecodeMipLevels(PhysicalSpanOf(base), fetch, levels);
}

}  // namespace waw::native
