// x360_native/gpu/xenos_texture.h - Shared Xbox 360 Xenos texture fetch-constant decoder.
//
// Pure, ReXGlue-independent OOP decoder for Xbox 360 tiled/linear surfaces, endian-swapped
// blocks, packed mip tiles, BC1-BC5/DXN/DXT3A/DXT5A/packed/8-bit formats, and Bink byte planes.
// Matches the verified Xenos formulas used in CoD2, CoD3, CoD4, and WaW native renderers.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace iw::x360::gpu {

// Safe, bounded view over Xbox 360 physical GPU memory (512 MiB by default).
struct PhysicalSpan {
  static constexpr size_t kDefaultPhysicalBytes = 0x20000000u;

  const uint8_t* base = nullptr;
  size_t size = kDefaultPhysicalBytes;

  size_t Room(size_t physical) const {
    return (base != nullptr && physical < size) ? (size - physical) : 0u;
  }

  const uint8_t* At(size_t physical) const {
    return (base != nullptr && physical < size) ? (base + physical) : nullptr;
  }

  uint32_t ReadBeU32(uint32_t physical) const {
    if (Room(physical) < 4u) return 0u;
    uint32_t v = 0;
    std::memcpy(&v, base + physical, 4u);
    return __builtin_bswap32(v);
  }

  float ReadBeF32(uint32_t physical) const {
    const uint32_t bits = ReadBeU32(physical);
    float f = 0.0f;
    std::memcpy(&f, &bits, 4u);
    return f;
  }

  uint16_t ReadBeU16(uint32_t physical) const {
    const uint32_t word = ReadBeU32(physical & ~3u);
    return static_cast<uint16_t>((word >> ((physical & 2u) ? 0u : 16u)) & 0xFFFFu);
  }
};

struct TextureFetchInfo {
  bool valid = false;
  bool tiled = false;
  bool packed_mips = false;
  uint32_t format = 0;
  uint32_t endian = 0;
  uint32_t physical_address = 0;
  uint32_t mip_address = 0;
  uint32_t width = 0;
  uint32_t height = 0;
  uint32_t pitch_texels = 0;
  uint32_t swizzle = 0;
  uint32_t max_mip_level = 0;
};

class XenosTexture {
 public:
  static constexpr size_t kMaxTextureBytes = 32u << 20;

  // Parses the 6-dword Xenos texture fetch constant.
  static TextureFetchInfo ParseFetch(const std::array<uint32_t, 6>& fetch);

  // Xenos 2D macro/micro tiling address helpers (in blocks).
  static int32_t TiledRow(int32_t y, int32_t pitch_blocks, uint32_t log2_block_bytes);
  static int32_t TiledOffset(int32_t x, int32_t y, uint32_t log2_block_bytes, int32_t row);

  // Xenos 3D volume tiling (32 x 32 x 4 texels): byte offset from the texture's start.
  static int32_t TiledOffset3D(int32_t x, int32_t y, int32_t z, uint32_t pitch, uint32_t height,
                               uint32_t log2_block_bytes);

  // Applies the Xenos fetch-constant endian swap (0=none, 1=8in16, 2=8in32, 3=16in32).
  static void SwapBlock(uint8_t* block, uint32_t bytes, uint32_t endian);

  // Decodes the top mip level (level 0) to tightly-packed BGRA8 rows.
  static bool DecodeTopLevel(const PhysicalSpan& phys, const std::array<uint32_t, 6>& fetch,
                             std::vector<uint8_t>& bgra, uint32_t& width, uint32_t& height,
                             std::string& why);

  // Decodes mip levels 1..max_mip_level for power-of-two tiled 2D textures to BGRA8 rows.
  static void DecodeMipLevels(const PhysicalSpan& phys, const std::array<uint32_t, 6>& fetch,
                              std::vector<std::vector<uint8_t>>& levels);

  // The bytes from one face of a cube texture to the next: the six faces follow one another in memory, each rounded up
  // to 4 KB. 0 when the format isn't one the decoder reads.
  static uint32_t CubeFaceBytes(const std::array<uint32_t, 6>& fetch);

  // Fast path for single-channel k_8 byte planes (e.g., Bink Y/Cb/Cr/A planes), 8 bytes at a time.
  static bool ReadBytePlane(const PhysicalSpan& phys, const std::array<uint32_t, 6>& fetch,
                            std::vector<uint8_t>& bytes, uint32_t& width, uint32_t& height,
                            uint32_t& stride);
};

}  // namespace iw::x360::gpu
