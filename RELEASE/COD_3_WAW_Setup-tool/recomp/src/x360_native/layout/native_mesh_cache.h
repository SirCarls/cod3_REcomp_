// [cod3-noswap-mesh] 2026-12-24 Host-endian, allocation-free MESH v2 cache for hot native paths.
//
// Converts CoD3's immutable MESH header (+8 surface_count, +12 surface_table, +20 lod_count, +24 lod_table,
// +28 stat28, +32..+47 bounding sphere vector in PPC lane order, +44 radius bits, +48 chunk), LOD table, and
// lazily loaded Submit surface table entries (+4 surface guest pointer, surface +72 stat72) ONCE per generation
// (frame/level epoch) instead of byte-swapping them on every draw across 1..4 split-screen views.
//
// Mutable post-load fields are deliberately NOT cached:
//   - mesh +4 (state) and mesh +52 (last drawn frame) stay live in guest memory;
//   - surface +52 (material_ref, written post-load by sub_8214C490 in accessors.tsv) stays live in guest memory.
//
// Zero SDK/SIMD dependency: compiles standalone in host tests and inside CoD3 SP/MP with strict FP flags.
// Uses iw::gm::LdU32 / iw::gm::Host so the Windows / Apple arm64 0xE0000000 (+0x1000) high-view shift applies once.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "../guest_mem.h"

namespace iw::layout::ngl {

struct NativeMeshEntry {
  static constexpr uint32_t kInlineLods = 8u;
  static constexpr uint32_t kInlineSurfaces = 16u;

  static constexpr uint8_t kFlagLodsLoaded = 1u << 0;
  static constexpr uint8_t kFlagLodsComplete = 1u << 1;
  static constexpr uint8_t kFlagSurfacesLoaded = 1u << 2;
  static constexpr uint8_t kFlagSurfacesComplete = 1u << 3;

  uint64_t generation = 0;       // 0 = empty slot
  uint32_t guest = 0;
  uint32_t surface_count = 0;    // mesh + 8
  uint32_t surface_table = 0;    // mesh + 12
  uint32_t lod_count = 0;        // mesh + 20
  uint32_t lod_table = 0;        // mesh + 24
  uint32_t stat28 = 0;           // mesh + 28
  uint32_t chunk = 0;            // mesh + 48
  uint32_t radius_bits = 0;      // mesh + 44 (exact IEEE-754 single bits)
  uint32_t sphere_vec_ppc[4]{};  // LoadV(mesh + 32): 16B aligned down, element 0 in lane 3 (zero shuffle on hit)
  uint32_t lod_mesh[kInlineLods]{};
  uint32_t lod_dist_bits[kInlineLods]{};
  uint32_t surf_guest[kInlineSurfaces]{};
  uint32_t surf_stat72[kInlineSurfaces]{};
  uint8_t flags = 0;
  uint8_t reserved[7]{};

  bool has_complete_lods() const { return (flags & kFlagLodsComplete) != 0u; }
  bool has_complete_surfaces() const { return (flags & kFlagSurfacesComplete) != 0u; }

  // Populates the immutable header + aligned bounding-sphere vector (zero surface dereference: matches AddMesh).
  // Does not touch LODs until a draw actually has lod_count > 0.
  void LoadHeader(const uint8_t* base, uint32_t mesh, uint64_t gen) {
    generation = gen;
    guest = mesh;
    surface_count = iw::gm::LdU32(base, mesh + 8u);
    surface_table = iw::gm::LdU32(base, mesh + 12u);
    lod_count = iw::gm::LdU32(base, mesh + 20u);
    lod_table = iw::gm::LdU32(base, mesh + 24u);
    stat28 = iw::gm::LdU32(base, mesh + 28u);
    chunk = iw::gm::LdU32(base, mesh + 48u);
    radius_bits = iw::gm::LdU32(base, mesh + 44u);

    // Match lvx128(mesh + 32): align down to 16 bytes, store element i into lane (3 - i).
    const uint32_t aligned = (mesh + 32u) & ~0xFu;
    for (uint32_t i = 0; i < 4u; ++i) {
      sphere_vec_ppc[3u - i] = iw::gm::LdU32(base, aligned + i * 4u);
    }

    flags = 0u;
    if (lod_count == 0u) {
      flags |= kFlagLodsLoaded | kFlagLodsComplete;
    }
    if (surface_count == 0u) {
      flags |= kFlagSurfacesLoaded | kFlagSurfacesComplete;
    }
  }

  // Loads LOD entries once on demand when lod_count > 0. Never heap-allocates; > kInlineLods falls back cleanly.
  bool EnsureLods(const uint8_t* base) {
    if ((flags & kFlagLodsLoaded) != 0u) return has_complete_lods();
    flags |= kFlagLodsLoaded;
    if (lod_count == 0u) {
      flags |= kFlagLodsComplete;
      return true;
    }
    if (lod_count > kInlineLods || lod_table == 0u) return false;
    for (uint32_t i = 0; i < lod_count; ++i) {
      const uint32_t at = lod_table + (i << 3);
      lod_mesh[i] = iw::gm::LdU32(base, at);
      lod_dist_bits[i] = iw::gm::LdU32(base, at + 4u);
    }
    flags |= kFlagLodsComplete;
    return true;
  }

  // Loads immutable Submit surface entries (guest pointer + stat72) lazily on first Submit, never during AddMesh.
  // Never caches surface +52 (material_ref), which sub_8214C490 writes post-load.
  bool EnsureSurfaces(const uint8_t* base) {
    if ((flags & kFlagSurfacesLoaded) != 0u) return has_complete_surfaces();
    flags |= kFlagSurfacesLoaded;
    if (surface_count == 0u) {
      flags |= kFlagSurfacesComplete;
      return true;
    }
    if (surface_count > kInlineSurfaces || surface_table == 0u) return false;
    for (uint32_t i = 0; i < surface_count; ++i) {
      const uint32_t surface = iw::gm::LdU32(base, surface_table + (i << 3) + 4u);
      surf_guest[i] = surface;
      surf_stat72[i] = (surface != 0u) ? iw::gm::LdU32(base, surface + 72u) : 0u;
    }
    flags |= kFlagSurfacesComplete;
    return true;
  }
};

static_assert(sizeof(NativeMeshEntry) == 256u, "NativeMeshEntry stays compact at four 64-byte cache lines");

// Direct-mapped, generation-stamped, zero-allocation cache (designed as one thread-local instance per calling thread).
// Bumping `generation` invalidates the whole cache in O(1) with zero memset and zero locks.
class NativeMeshCache {
 public:
  static constexpr size_t kSlots = 1024u;  // power of two (256 KiB per active thread)
  static_assert((kSlots & (kSlots - 1u)) == 0u, "kSlots must be a power of two");

  struct Stats {
    uint64_t hits = 0;
    uint64_t misses = 0;
    uint64_t swaps_avoided = 0;
  };

  NativeMeshEntry* LookupOrLoad(const uint8_t* base, uint32_t mesh, uint64_t generation) {
    if (mesh == 0u || generation == 0u) return nullptr;
    NativeMeshEntry& slot = slots_[SlotIndex(mesh)];
    if (slot.generation == generation && slot.guest == mesh) {
      ++stats_.hits;
      return &slot;
    }
    ++stats_.misses;
    slot.LoadHeader(base, mesh, generation);
    return &slot;
  }

  NativeMeshEntry* Find(uint32_t mesh, uint64_t generation) {
    if (mesh == 0u || generation == 0u) return nullptr;
    NativeMeshEntry& slot = slots_[SlotIndex(mesh)];
    if (slot.generation == generation && slot.guest == mesh) {
      ++stats_.hits;
      return &slot;
    }
    return nullptr;
  }

  void NoteSwapsAvoided(uint64_t count) { stats_.swaps_avoided += count; }
  void Clear() {
    for (NativeMeshEntry& slot : slots_) slot.generation = 0;
  }
  const Stats& stats() const { return stats_; }

 private:
  static constexpr size_t SlotIndex(uint32_t mesh) {
    return static_cast<size_t>((mesh * 0x9E3779B1u) >> 22) & (kSlots - 1u);
  }

  std::array<NativeMeshEntry, kSlots> slots_{};
  Stats stats_{};
};

}  // namespace iw::layout::ngl
