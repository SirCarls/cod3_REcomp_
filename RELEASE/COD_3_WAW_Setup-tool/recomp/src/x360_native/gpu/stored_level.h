// x360_native/gpu/stored_level.h - How many bytes one texture level takes in the console's memory.
//
// The console's Direct3D rounds a tiled level up to 4096 bytes, each level by itself (read in World at War's own copy of
// it, 0x8234F9F0 and 0x8234FB10). The tiles of a picture with one or two bytes a texel are spread over all of those
// bytes: 32 x 32 texels of one byte reach past byte 1024. A reader that stops at the unrounded size finds 0 there (a
// lamp's falloff curve of 16 texels came out empty).
#pragma once

#include <cstddef>
#include <cstdint>

namespace iw::x360::gpu {

// The bytes one level of a texture takes in the console's memory.
class StoredLevel {
 public:
  static constexpr size_t kTiledAlignment = 4096u;

  // The level holds pitch_blocks x rows blocks of block_bytes each.
  constexpr StoredLevel(uint32_t pitch_blocks, uint32_t rows, uint32_t block_bytes, bool tiled)
      : block_data_(static_cast<size_t>(pitch_blocks) * rows * block_bytes), tiled_(tiled) {}

  // A tiled level is rounded up to kTiledAlignment; a linear one ends with its last block.
  constexpr size_t Bytes() const {
    return tiled_ ? (block_data_ + kTiledAlignment - 1u) & ~(kTiledAlignment - 1u) : block_data_;
  }

 private:
  size_t block_data_;
  bool tiled_;
};

static_assert(StoredLevel(32, 32, 1, true).Bytes() == 4096u);
static_assert(StoredLevel(32, 32, 4, true).Bytes() == 4096u);
static_assert(StoredLevel(64, 32, 4, true).Bytes() == 8192u);
static_assert(StoredLevel(32, 32, 1, false).Bytes() == 1024u);

}  // namespace iw::x360::gpu
