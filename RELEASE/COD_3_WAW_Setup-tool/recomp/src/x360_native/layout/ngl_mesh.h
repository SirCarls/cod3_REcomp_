// [native-layout] 2026-12-15 DRAFT: CoD3 NGL MESH (fourcc 'MESH' v2) in PC layout.
//
// Fields are only those the scan and addmesh_native.cpp's restatement of nglListAddMesh 0x8214CD00 / submit
// 0x8214C2B8 prove are read: the rest of the record stays guest-only until layout_scan's accessors.tsv lists a
// reader. +52 (last drawn frame) is written every frame by the submit, so it is NOT part of the load-once object
// (it stays a guest field until the submit is native). Pointers keep their guest address beside the host pointer:
// guest code still takes guest addresses, and the round trip writes the guest words back for the check.
#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "native_assets.h"

namespace iw::layout::ngl {

inline constexpr uint32_t kMeshFourcc = 0x4853454Du;   // as AssetType_Register gets it
inline constexpr uint32_t kMaxSurfaces = 4096;           // refusal bound, not a game limit

struct NativeSurface {
  uint32_t guest = 0;       // guest address of the surface record
  uint32_t entry_word0 = 0; // mesh surface table entry +0 (meaning not traced yet; copied for the round trip)
  uint32_t material_ref = 0;// surface +52 (guest address; its object's virtual 3 draws the surface)
  uint32_t stat72 = 0;      // surface +72 (summed into the frame statistics by the submit; from addmesh_native.cpp,
                            // not in the 2026-12-15 scan: recheck after the DLL-following rescan)
  // Read-only surface words the 2026-12-15 scan lists (MESH>12>4); meaning not traced yet, copied raw.
  uint32_t w64 = 0, w80 = 0, w96 = 0, w104 = 0;  // +0x40 +0x50 +0x60 (buffer record: its +4 is read bytewise) +0x68
};

class NativeMesh final : public NativeAsset {
 public:
  explicit NativeMesh(uint32_t guest) : NativeAsset(kMeshFourcc, guest) {}
  uint32_t word0 = 0;                       // +0 (read by 3 functions; meaning not traced yet)
  uint32_t ref24 = 0;                       // +24 guest address (read through, stride unknown)
  // +4 is written by 3 functions after load (state, not load-once): it stays a guest field like +52.
  uint32_t surface_table = 0;              // +12 guest address of the (word0, surface) table
  std::vector<NativeSurface> surfaces;      // +8 count
  uint32_t lods = 0;                        // +20 guest address (LOD list, 0 = none)
  uint32_t stat28 = 0;                      // +28
  float sphere[4] = {0, 0, 0, 0};           // +32..+47: centre x, y, z (+44 is the radius, read as a float)
  uint32_t chunk = 0;                       // +48 (set by AssetLoad_MESH from the chunk)
};

class MeshConverter final : public AssetConverter {
 public:
  uint32_t fourcc() const override { return kMeshFourcc; }
  const char* name() const override { return "MESH"; }

  std::unique_ptr<NativeAsset> Convert(GuestView& v, uint32_t g) const override {
    auto m = std::make_unique<NativeMesh>(g);
    uint32_t count = v.U32(g + 8);
    m->word0 = v.U32(g + 0);
    m->ref24 = v.U32(g + 24);
    m->surface_table = v.U32(g + 12);
    m->lods = v.U32(g + 20);
    m->stat28 = v.U32(g + 28);
    for (int i = 0; i < 4; ++i) m->sphere[i] = v.F32(g + 32 + 4 * i);
    m->chunk = v.U32(g + 48);
    if (!v.ok() || count > kMaxSurfaces || (count && !m->surface_table)) return nullptr;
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
    if (!v.ok()) return nullptr;
    return m;
  }

  void Encode(const NativeAsset& a, GuestImage& img) const override {
    const auto& m = static_cast<const NativeMesh&>(a);
    const uint32_t g = m.guest();
    img.U32(g + 8, static_cast<uint32_t>(m.surfaces.size()));
    img.U32(g + 0, m.word0);
    img.U32(g + 24, m.ref24);
    img.U32(g + 12, m.surface_table);
    img.U32(g + 20, m.lods);
    img.U32(g + 28, m.stat28);
    for (int i = 0; i < 4; ++i) img.F32(g + 32 + 4 * i, m.sphere[i]);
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
  }
};

}  // namespace iw::layout::ngl
