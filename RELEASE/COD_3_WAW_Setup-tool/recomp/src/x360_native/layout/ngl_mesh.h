// [native-layout] 2026-12-15 CoD3 NGL MESH (fourcc 'MESH' v2) in PC layout.
// Updated 2026-12-24 [cod3-noswap-mesh]: fixed +0x14 (lod_count) and +0x18 (lod_table) per CoD3's own
// sub_8214C708 / addmesh_native.cpp and Xbox 360 function replay (1,682 cases in
// dev/agents/memory-converters/RESULTS.md); added NativeLod, bit-exact float storage (sNaNs never quiet),
// and zero-swap host-endian LOD selectors.
//
// Fields are only those the scan and addmesh_native.cpp's restatement of nglListAddMesh 0x8214CD00 / submit
// 0x8214C2B8 prove are read: the rest of the record stays guest-only until layout_scan's accessors.tsv lists a
// reader. +4 (state) and +52 (last drawn frame) are written after load, so they are NOT part of the load-once
// object. Surface +52 (material_ref) is written after load by sub_8214C490 in accessors.tsv, so callers that
// need the current material must still read it live from guest memory until sub_8214C490 is native.
#pragma once

#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

#include "native_assets.h"

namespace iw::layout::ngl {

inline constexpr uint32_t kMeshFourcc = 0x4853454Du;   // as AssetType_Register gets it
inline constexpr uint32_t kMaxSurfaces = 4096;           // refusal bound, not a game limit
inline constexpr uint32_t kMaxLods = 64;                 // refusal bound, matches CaptureAddMesh

struct NativeLod {
  uint32_t mesh = 0;           // lod_table[i] + 0: guest mesh address (0 = use base mesh itself)
  uint32_t distance_bits = 0;  // lod_table[i] + 4: exact IEEE-754 single bits (never quieted)

  float distance() const {
    float f = 0.0f;
    std::memcpy(&f, &distance_bits, 4);
    return f;
  }
};

struct NativeSurface {
  uint32_t guest = 0;       // guest address of the surface record
  uint32_t entry_word0 = 0; // mesh surface table entry +0 (meaning not traced yet; copied for the round trip)
  uint32_t material_ref = 0;// surface +52 at load (mutable post-load per sub_8214C490: copy only for round trip)
  uint32_t stat72 = 0;      // surface +72 (summed into the frame statistics by the submit)
  // Read-only surface words the 2026-12-15 scan lists (MESH>12>4); meaning not traced yet, copied raw.
  uint32_t w64 = 0, w80 = 0, w96 = 0, w104 = 0;  // +0x40 +0x50 +0x60 (buffer record: its +4 is read bytewise) +0x68
};

class NativeMesh final : public NativeAsset {
 public:
  explicit NativeMesh(uint32_t guest) : NativeAsset(kMeshFourcc, guest) {}
  uint32_t word0 = 0;                       // +0 (read by 3 functions; meaning not traced yet)
  // +4 is written by 3 functions after load (state, not load-once): it stays a guest field like +52.
  uint32_t surface_table = 0;               // +12 guest address of the (word0, surface) table
  std::vector<NativeSurface> surfaces;      // +8 count
  uint32_t lod_table = 0;                   // +24 guest address of LOD table (8 bytes/entry: mesh, distance)
  std::vector<NativeLod> lods;              // +20 count (0 = none)
  uint32_t stat28 = 0;                      // +28
  uint32_t sphere_bits[4] = {0, 0, 0, 0};   // +32..+47: centre x, y, z, radius (+44), exact IEEE-754 single bits
  uint32_t chunk = 0;                       // +48 (set by AssetLoad_MESH from the chunk)

  float sphere(int i) const {
    float f = 0.0f;
    std::memcpy(&f, &sphere_bits[i], 4);
    return f;
  }

  uint32_t SurfaceCount() const { return static_cast<uint32_t>(surfaces.size()); }
  uint32_t LodCount() const { return static_cast<uint32_t>(lods.size()); }

  // Zero-swap host-endian equivalent of sub_8214C708 distance branch (verified against Xbox 360, 1,682 cases).
  uint32_t PickLodByDistance(double depth) const {
    for (int32_t k = static_cast<int32_t>(lods.size()) - 1; k >= 0; --k) {
      const double d = static_cast<double>(lods[static_cast<size_t>(k)].distance());
      if (!(std::isnan(depth) || std::isnan(d)) && depth > d) {
        const uint32_t pick = lods[static_cast<size_t>(k)].mesh;
        return pick ? pick : guest();
      }
    }
    return guest();
  }

  // Zero-swap host-endian equivalent of sub_8214C708 forced-index branch (flags & 0x80).
  // Preserves the console's quirk: forced - 1 == count reads one row past lod_table in guest memory; sets
  // *out_of_bounds = true so the caller can read that guest word directly for exact parity.
  uint32_t PickLodByIndex(uint32_t forced, bool* out_of_bounds = nullptr) const {
    if (out_of_bounds) *out_of_bounds = false;
    if (forced == 0u || lods.empty()) return guest();
    const uint32_t count = static_cast<uint32_t>(lods.size());
    if (forced - 1u == count) {
      if (out_of_bounds) *out_of_bounds = true;
      return guest();
    }
    const uint32_t index = (forced - 1u > count) ? (count - 1u) : (forced - 1u);
    const uint32_t pick = lods[index].mesh;
    return pick ? pick : guest();
  }
};

class MeshConverter final : public AssetConverter {
 public:
  uint32_t fourcc() const override { return kMeshFourcc; }
  const char* name() const override { return "MESH"; }

  std::unique_ptr<NativeAsset> Convert(GuestView& v, uint32_t g) const override {
    auto m = std::make_unique<NativeMesh>(g);
    const uint32_t count = v.U32(g + 8);
    m->word0 = v.U32(g + 0);
    m->surface_table = v.U32(g + 12);
    const uint32_t lod_count = v.U32(g + 20);
    m->lod_table = v.U32(g + 24);
    m->stat28 = v.U32(g + 28);
    for (int i = 0; i < 4; ++i) m->sphere_bits[i] = v.U32(g + 32 + 4 * i);
    m->chunk = v.U32(g + 48);
    if (!v.ok() || count > kMaxSurfaces || (count && !m->surface_table) ||
        lod_count > kMaxLods || (lod_count && !m->lod_table)) {
      return nullptr;
    }
    m->surfaces.resize(count);
    for (uint32_t i = 0; i < count; ++i) {
      NativeSurface& s = m->surfaces[i];
      s.entry_word0 = v.U32(m->surface_table + 8 * i);
      s.guest = v.U32(m->surface_table + 8 * i + 4);
      if (s.guest) {
        s.material_ref = v.U32(s.guest + 52);
        s.stat72 = v.U32(s.guest + 72);
        s.w64 = v.U32(s.guest + 64);
        s.w80 = v.U32(s.guest + 80);
        s.w96 = v.U32(s.guest + 96);
        s.w104 = v.U32(s.guest + 104);
      }
    }
    m->lods.resize(lod_count);
    for (uint32_t i = 0; i < lod_count; ++i) {
      NativeLod& lod = m->lods[i];
      lod.mesh = v.U32(m->lod_table + 8 * i);
      lod.distance_bits = v.U32(m->lod_table + 8 * i + 4);
    }
    if (!v.ok()) return nullptr;
    return m;
  }

  void Encode(const NativeAsset& a, GuestImage& img) const override {
    const auto& m = static_cast<const NativeMesh&>(a);
    const uint32_t g = m.guest();
    img.U32(g + 8, static_cast<uint32_t>(m.surfaces.size()));
    img.U32(g + 0, m.word0);
    img.U32(g + 12, m.surface_table);
    img.U32(g + 20, static_cast<uint32_t>(m.lods.size()));
    img.U32(g + 24, m.lod_table);
    img.U32(g + 28, m.stat28);
    for (int i = 0; i < 4; ++i) img.U32(g + 32 + 4 * i, m.sphere_bits[i]);
    img.U32(g + 48, m.chunk);
    for (size_t i = 0; i < m.surfaces.size(); ++i) {
      const NativeSurface& s = m.surfaces[i];
      img.U32(m.surface_table + 8 * static_cast<uint32_t>(i), s.entry_word0);
      img.U32(m.surface_table + 8 * static_cast<uint32_t>(i) + 4, s.guest);
      if (s.guest) {
        img.U32(s.guest + 52, s.material_ref);
        img.U32(s.guest + 72, s.stat72);
        img.U32(s.guest + 64, s.w64);
        img.U32(s.guest + 80, s.w80);
        img.U32(s.guest + 96, s.w96);
        img.U32(s.guest + 104, s.w104);
      }
    }
    for (size_t i = 0; i < m.lods.size(); ++i) {
      const NativeLod& lod = m.lods[i];
      const uint32_t at = m.lod_table + 8 * static_cast<uint32_t>(i);
      img.U32(at, lod.mesh);
      img.U32(at + 4, lod.distance_bits);
    }
  }
};

}  // namespace iw::layout::ngl
