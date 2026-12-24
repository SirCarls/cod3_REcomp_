// [cod3-noswap-grass] 2026-12-24 Host-endian, allocation-free grass block/patch cache for CoD3's per-view cull.
//
// Converts CoD3's immutable level grass block info (block_index +0, patch_count +4, z0 +8, z1 +12) and its
// patch array (12 bytes each: int32 index, float z0, float z1) into host byte order ONCE per level epoch
// instead of byte-swapping up to ~400 words per crossing block on every view across 1..4 split-screen players.
//
// Mutable/live fields stay in guest memory on every cull:
//   - block + 8 / block + 12 (active flags) are checked live every block;
//   - block + 0 (info ptr) and block + 4 (patches ptr) are checked live and included in the cache key;
//   - manager settings, camera, frustum, slot table, heap, and block list stay live.
//
// Exactness: z0_bits / z1_bits keep raw IEEE-754 single bits so signalling NaNs, -0, and denormals never alter.
// Zero SDK/SIMD dependency: compiles standalone in host tests and inside CoD3 SP/MP with strict FP flags.
// Uses iw::gm::LdU32 so the Windows / Apple arm64 0xE0000000 (+0x1000) high-view offset applies once.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "../guest_mem.h"

namespace iw::layout::ngl {

struct NativeGrassPatch {
  int32_t index = 0;     // patch + 0
  uint32_t z0_bits = 0;  // patch + 4 (exact single bits)
  uint32_t z1_bits = 0;  // patch + 8 (exact single bits)
};

struct NativeGrassBlockEntry {
  static constexpr int32_t kMaxInlinePatches = 100;  // matches grass_native.cpp 4 * kQuarterSlots
  static constexpr uint8_t kFlagPatchesComplete = 1u << 0;

  uint64_t generation = 0;  // 0 = empty slot
  uint32_t block = 0;
  uint32_t info = 0;
  uint32_t patches_ptr = 0;
  int32_t block_index = 0;  // info + 0
  int32_t patch_count = 0;  // info + 4
  uint32_t z0_bits = 0;     // info + 8 (exact single bits)
  uint32_t z1_bits = 0;     // info + 12 (exact single bits)
  uint8_t flags = 0;
  uint8_t reserved[3]{};
  std::array<NativeGrassPatch, kMaxInlinePatches> patches{};
  uint8_t pad[40]{};

  bool has_complete_patches() const { return (flags & kFlagPatchesComplete) != 0u; }

  void Load(const uint8_t* base, uint32_t block_addr, uint32_t info_addr, uint32_t patches_addr, uint64_t gen) {
    generation = gen;
    block = block_addr;
    info = info_addr;
    patches_ptr = patches_addr;
    block_index = static_cast<int32_t>(iw::gm::LdU32(base, info_addr + 0u));
    patch_count = static_cast<int32_t>(iw::gm::LdU32(base, info_addr + 4u));
    z0_bits = iw::gm::LdU32(base, info_addr + 8u);
    z1_bits = iw::gm::LdU32(base, info_addr + 12u);
    flags = 0u;
    if (patch_count <= 0) {
      flags |= kFlagPatchesComplete;
      return;
    }
    if (patch_count > kMaxInlinePatches || patches_addr == 0u) return;
    for (int32_t i = 0; i < patch_count; ++i) {
      const uint32_t at = patches_addr + static_cast<uint32_t>(i) * 12u;
      patches[static_cast<size_t>(i)] = NativeGrassPatch{
          static_cast<int32_t>(iw::gm::LdU32(base, at + 0u)),
          iw::gm::LdU32(base, at + 4u),
          iw::gm::LdU32(base, at + 8u),
      };
    }
    flags |= kFlagPatchesComplete;
  }
};

static_assert(sizeof(NativeGrassBlockEntry) == 1280u, "NativeGrassBlockEntry stays compact at 20 64-byte cache lines");

// Direct-mapped, generation-stamped, zero-allocation cache (one thread-local instance per calling thread).
// 512 slots * 1,280 B = 640 KiB, fitting inside a single 2 MiB PS4 Phat Jaguar L2 cluster alongside NativeMeshCache.
class NativeGrassCache {
 public:
  static constexpr size_t kSlots = 512u;
  static_assert((kSlots & (kSlots - 1u)) == 0u, "kSlots must be a power of two");

  struct Stats {
    uint64_t hits = 0;
    uint64_t misses = 0;
    uint64_t swaps_avoided = 0;
  };

  NativeGrassBlockEntry* LookupOrLoad(const uint8_t* base, uint32_t block_addr, uint32_t info_addr,
                                      uint32_t patches_addr, uint64_t generation) {
    if (block_addr == 0u || info_addr == 0u || generation == 0u) return nullptr;
    NativeGrassBlockEntry& slot = slots_[SlotIndex(block_addr)];
    if (slot.generation == generation && slot.block == block_addr && slot.info == info_addr &&
        slot.patches_ptr == patches_addr) {
      ++stats_.hits;
      return &slot;
    }
    ++stats_.misses;
    slot.Load(base, block_addr, info_addr, patches_addr, generation);
    return &slot;
  }

  void NoteSwapsAvoided(uint64_t count) { stats_.swaps_avoided += count; }
  void Clear() {
    for (NativeGrassBlockEntry& slot : slots_) slot.generation = 0;
  }
  const Stats& stats() const { return stats_; }

 private:
  static constexpr size_t SlotIndex(uint32_t block_addr) {
    return static_cast<size_t>((block_addr * 0x9E3779B1u) >> 23) & (kSlots - 1u);
  }

  std::array<NativeGrassBlockEntry, kSlots> slots_{};
  Stats stats_{};
};

}  // namespace iw::layout::ngl
