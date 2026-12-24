// Host C++20 unit tests for recomp/src/x360_native/ (GPU commands + native-endian layout + guest_mem + title_table).
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "../gpu/d3d_gamma.h"
#include "../gpu/d3d_no_hardware.h"
#include "../gpu/d3d_queries.h"
#include "../gpu/d3d_skip_draws.h"
#include "../gpu/xenos_texture.h"
#include "../gpu/xenos_vertex.h"
#include "../guest_mem.h"
#include "../layout/native_grass_cache.h"
#include "../layout/native_mesh_cache.h"
#include "../layout/ngl_mesh.h"
#include "../mem/handle_table64.h"
#include "../mem/native_arena64.h"
#include "../title_table.h"

#define CHECK(cond)                                                                           \
  do {                                                                                        \
    if (!(cond)) {                                                                            \
      std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                    \
      return 1;                                                                               \
    }                                                                                         \
  } while (0)

IW_TITLE_TABLE(test_title, 0x82000000u, 0x82A00000u,
               {"d3d.swap", 0x822F4C28u},
               {"xapi.begin", 0x82100000u},
               {"xapi.end", 0x82120000u});

static int TestGuestMemAndTitleTable() {
  std::vector<uint8_t> mem(0x100000u, 0u);
  iw::gm::StU16(mem.data(), 0x1000u, 0x1234u);
  iw::gm::StU32(mem.data(), 0x1004u, 0xDEADBEEFu);
  iw::gm::StU64(mem.data(), 0x1008u, 0x0102030405060708ULL);
  iw::gm::StF32(mem.data(), 0x1010u, -3.5f);
  iw::gm::StF64(mem.data(), 0x1018u, 12.75);

  CHECK(mem[0x1000u] == 0x12u && mem[0x1001u] == 0x34u);
  CHECK(iw::gm::LdU16(mem.data(), 0x1000u) == 0x1234u);
  CHECK(iw::gm::LdU32(mem.data(), 0x1004u) == 0xDEADBEEFu);
  CHECK(iw::gm::LdU64(mem.data(), 0x1008u) == 0x0102030405060708ULL);
  CHECK(iw::gm::LdF32(mem.data(), 0x1010u) == -3.5f);
  CHECK(iw::gm::LdF64(mem.data(), 0x1018u) == 12.75);

  iw::gm::GuestPtr<uint32_t> ptr(mem.data(), 0x1004u);
  CHECK(ptr.load() == 0xDEADBEEFu);
  CHECK(iw::gm::HostOffset(0x82000000u) == 0u);
  CHECK(iw::gm::HostOffset(0xE0000000u) == iw::gm::kHighViewOffset);

  const auto& tbl = iw::x360::Title();
  CHECK(tbl.has("d3d.swap"));
  CHECK(tbl.at("d3d.swap") == 0x822F4C28u);
  CHECK(tbl.at("missing.symbol") == 0u);
  CHECK(tbl.in_range("xapi.begin", "xapi.end", 0x82110000u));
  CHECK(!tbl.in_range("xapi.begin", "xapi.end", 0x82120000u));
  return 0;
}

static int TestD3dNoHardwareAllTitles() {
  const std::array<iw::x360::gpu::D3dRingLayout, 6> layouts = {
      iw::x360::gpu::kRingCod3, iw::x360::gpu::kRingWaw,  iw::x360::gpu::kRingBo1,
      iw::x360::gpu::kRingCod2, iw::x360::gpu::kRingCod4, iw::x360::gpu::kRingCodClassic,
  };

  std::vector<uint8_t> mem(0x100000u, 0u);
  constexpr uint32_t kDev = 0x20000u;
  constexpr uint32_t kWb = 0x30000u;

  for (const auto& lay : layouts) {
    std::fill(mem.begin(), mem.end(), 0u);
    iw::x360::gpu::D3dNoHardware hw(lay);

    // Invalid addresses refused cleanly.
    CHECK(!hw.OnRingInit(nullptr, kDev));
    CHECK(!hw.OnRingInit(mem.data(), 0u));
    CHECK(!hw.Snapshot(mem.data(), 0u).readable);

    // Populate simulated D3D device state in big-endian guest memory.
    iw::gm::StU8(mem.data(), kDev + lay.bypass_byte_offset, 0x41u);
    iw::gm::StU32(mem.data(), kDev + lay.writeback_offset, kWb);
    iw::gm::StU32(mem.data(), kDev + lay.next_fence_offset, 42u);
    iw::gm::StU32(mem.data(), kDev + lay.deferred_submits_offset, 7u);
    iw::gm::StU32(mem.data(), kDev + lay.pix_capture_offset, 0u);
    iw::gm::StU32(mem.data(), kWb, 10u);

    CHECK(hw.OnRingInit(mem.data(), kDev));
    auto snap = hw.Snapshot(mem.data(), kDev);
    CHECK(snap.readable);
    CHECK(snap.bypass_active);
    CHECK(iw::gm::LdU8(mem.data(), kDev + lay.bypass_byte_offset) == static_cast<uint8_t>(0x41u | lay.bypass_mask));
    CHECK(snap.deferred_submits == 0u);
    CHECK(snap.writeback_fence == 10u);
    CHECK(snap.next_fence == 42u);

    // Unload fence advances wb[0] to next_fence and clears new deferred submits.
    iw::gm::StU32(mem.data(), kDev + lay.deferred_submits_offset, 3u);
    CHECK(hw.OnUnloadFence(mem.data(), kDev));
    snap = hw.Snapshot(mem.data(), kDev);
    CHECK(snap.writeback_fence == 42u);
    CHECK(snap.deferred_submits == 0u);

    const auto st = hw.stats();
    CHECK(st.ring_inits == 1u);
    CHECK(st.unload_fences == 1u);
    CHECK(st.deferred_cleared == 2u);
    CHECK(st.pix_detected == 0u);
  }
  return 0;
}

static int TestD3dGammaAllTitles() {
  const std::array<iw::x360::gpu::GammaLayout, 6> layouts = {
      iw::x360::gpu::kGammaCod3, iw::x360::gpu::kGammaWaw,  iw::x360::gpu::kGammaBo1,
      iw::x360::gpu::kGammaCod2, iw::x360::gpu::kGammaCod4, iw::x360::gpu::kGammaCodClassic,
  };
  CHECK(iw::x360::gpu::kGammaBo1.gamma_offset == 15216u);
  CHECK(iw::x360::gpu::kGammaBo1.gamma_offset != iw::x360::gpu::kGammaWaw.gamma_offset);

  std::vector<uint8_t> mem(0x100000u, 0u);
  constexpr uint32_t kDev = 0x20000u;

  for (const auto& lay : layouts) {
    std::fill(mem.begin(), mem.end(), 0u);
    iw::x360::gpu::D3dGamma gamma(lay);

    // No device -> identity ramp.
    const auto id = gamma.ReadTable(mem.data(), 0u, false);
    CHECK(!id.from_device);
    CHECK(id.identity);
    CHECK(id.channels[0][128] == 128u);
    CHECK(id.packed_rgb[255] == 0x00FFFFFFu);

    // Write inverted red, half green, full blue into the exact title offset.
    if (lay.display_format_offset != 0u) {
      iw::gm::StU32(mem.data(), kDev + lay.display_format_offset, 0x18280001u);
    }
    for (uint32_t i = 0; i < 256; ++i) {
      const uint16_t r16 = static_cast<uint16_t>((1023u - (i * 1023u / 255u)) << 6);
      const uint16_t g16 = static_cast<uint16_t>(((i * 511u / 255u)) << 6);
      const uint16_t b16 = static_cast<uint16_t>(1023u << 6);
      iw::gm::StU16(mem.data(), kDev + lay.gamma_offset + (0u * 256u + i) * 2u, r16);
      iw::gm::StU16(mem.data(), kDev + lay.gamma_offset + (1u * 256u + i) * 2u, g16);
      iw::gm::StU16(mem.data(), kDev + lay.gamma_offset + (2u * 256u + i) * 2u, b16);
    }

    const auto tbl = gamma.ReadTable(mem.data(), kDev, false);
    CHECK(tbl.from_device);
    CHECK(!tbl.identity);
    if (lay.display_format_offset != 0u) CHECK(tbl.display_format == 0x18280001u);
    CHECK(tbl.channels[0][0] == 255u && tbl.channels[0][255] == 0u);
    CHECK(tbl.channels[1][255] == 127u);
    CHECK(tbl.channels[2][0] == 255u);
    CHECK(tbl.packed_rgb[0] == (255u | (0u << 8) | (255u << 16)));

    const auto bt = gamma.ReadTable(mem.data(), kDev, true);
    CHECK(bt.bt1886);
    CHECK(bt.channels[1][255] != tbl.channels[1][255]);
  }
  return 0;
}

static int TestNativeMeshRoundTrip() {
  std::vector<uint8_t> mem(0x40000u, 0u);
  constexpr uint32_t kMesh = 0x10000u;
  constexpr uint32_t kSurfTable = 0x11000u;
  constexpr uint32_t kSurf0 = 0x12000u;
  constexpr uint32_t kLodTable = 0x13000u;
  constexpr uint32_t kLod1Mesh = 0x14000u;
  constexpr uint32_t kSNaNBits = 0x7F801234u;

  iw::gm::StU32(mem.data(), kMesh + 0, 0x11223344u);
  iw::gm::StU32(mem.data(), kMesh + 8, 1u);
  iw::gm::StU32(mem.data(), kMesh + 12, kSurfTable);
  iw::gm::StU32(mem.data(), kMesh + 20, 2u);
  iw::gm::StU32(mem.data(), kMesh + 24, kLodTable);
  iw::gm::StU32(mem.data(), kMesh + 28, 7u);
  iw::gm::StF32(mem.data(), kMesh + 32, 1.25f);
  iw::gm::StF32(mem.data(), kMesh + 36, -2.5f);
  iw::gm::StU32(mem.data(), kMesh + 40, kSNaNBits);  // verify sNaN bits survive Load -> Encode untouched
  iw::gm::StF32(mem.data(), kMesh + 44, 16.0f);
  iw::gm::StU32(mem.data(), kMesh + 48, 0x55667788u);

  iw::gm::StU32(mem.data(), kSurfTable + 0, 0xAABBCCDDu);
  iw::gm::StU32(mem.data(), kSurfTable + 4, kSurf0);
  iw::gm::StU32(mem.data(), kSurf0 + 52, 0x00015000u);
  iw::gm::StU32(mem.data(), kSurf0 + 72, 99u);
  iw::gm::StU32(mem.data(), kSurf0 + 64, 0x01u);
  iw::gm::StU32(mem.data(), kSurf0 + 80, 0x02u);
  iw::gm::StU32(mem.data(), kSurf0 + 96, 0x03u);
  iw::gm::StU32(mem.data(), kSurf0 + 104, 0x04u);

  iw::gm::StU32(mem.data(), kLodTable + 0, 0u);  // 0 means the base mesh itself
  iw::gm::StF32(mem.data(), kLodTable + 4, 10.0f);
  iw::gm::StU32(mem.data(), kLodTable + 8, kLod1Mesh);
  iw::gm::StF32(mem.data(), kLodTable + 12, 50.0f);

  iw::layout::GuestView view(mem.data(), 0u, static_cast<uint32_t>(mem.size()));
  iw::layout::ngl::MeshConverter conv;
  auto asset = conv.Convert(view, kMesh);
  CHECK(asset != nullptr);

  const auto* m = static_cast<const iw::layout::ngl::NativeMesh*>(asset.get());
  CHECK(m->word0 == 0x11223344u);
  CHECK(m->SurfaceCount() == 1u);
  CHECK(m->LodCount() == 2u);
  CHECK(m->lod_table == kLodTable);
  CHECK(m->sphere(0) == 1.25f && m->sphere(1) == -2.5f && m->sphere_bits[2] == kSNaNBits && m->sphere(3) == 16.0f);
  CHECK(m->surfaces[0].material_ref == 0x00015000u);
  CHECK(m->surfaces[0].stat72 == 99u);
  CHECK(m->lods[0].mesh == 0u && m->lods[0].distance() == 10.0f);
  CHECK(m->lods[1].mesh == kLod1Mesh && m->lods[1].distance() == 50.0f);

  // Zero-swap LOD selection checks (matches Xbox 360 sub_8214C708, incl. forced-1 == count quirk).
  CHECK(m->PickLodByDistance(5.0) == kMesh);
  CHECK(m->PickLodByDistance(20.0) == kMesh);  // lod 0 has mesh == 0 -> base mesh
  CHECK(m->PickLodByDistance(60.0) == kLod1Mesh);
  CHECK(m->PickLodByDistance(std::nan("")) == kMesh);
  bool oob = false;
  CHECK(m->PickLodByIndex(0u, &oob) == kMesh && !oob);
  CHECK(m->PickLodByIndex(1u, &oob) == kMesh && !oob);
  CHECK(m->PickLodByIndex(2u, &oob) == kLod1Mesh && !oob);
  CHECK(m->PickLodByIndex(3u, &oob) == kMesh && oob);  // forced - 1 == count quirk flagged
  CHECK(m->PickLodByIndex(4u, &oob) == kLod1Mesh && !oob);

  iw::layout::GuestImage img(0u, static_cast<uint32_t>(mem.size()));
  conv.Encode(*asset, img);
  CHECK(!img.overflow());
  CHECK(img.covered() > 0u);
  CHECK(img.FirstDifference(mem.data()) == 0u);

  // Zero-swap cache checks: hit, PPC vector lane order (aligned & misaligned), lazy LODs/surfaces, gen bump, overflow.
  iw::layout::ngl::NativeMeshCache cache;
  auto* e1 = cache.LookupOrLoad(mem.data(), kMesh, 1u);
  CHECK(e1 != nullptr && cache.stats().misses == 1u && cache.stats().hits == 0u);
  CHECK(e1->surface_count == 1u && e1->surface_table == kSurfTable);
  CHECK(e1->lod_count == 2u && e1->lod_table == kLodTable && e1->stat28 == 7u && e1->chunk == 0x55667788u);
  CHECK(e1->sphere_vec_ppc[3] == iw::gm::LdU32(mem.data(), kMesh + 32u));
  CHECK(e1->sphere_vec_ppc[2] == iw::gm::LdU32(mem.data(), kMesh + 36u));
  CHECK(e1->sphere_vec_ppc[1] == kSNaNBits);
  CHECK(e1->sphere_vec_ppc[0] == iw::gm::LdU32(mem.data(), kMesh + 44u));
  CHECK(e1->EnsureLods(mem.data()) && e1->lod_mesh[1] == kLod1Mesh);
  CHECK(e1->EnsureSurfaces(mem.data()) && e1->surf_guest[0] == kSurf0 && e1->surf_stat72[0] == 99u);

  // Cache hit even if guest bytes change within the same generation; generation bump reloads cleanly.
  iw::gm::StU32(mem.data(), kMesh + 28, 123u);
  auto* e2 = cache.LookupOrLoad(mem.data(), kMesh, 1u);
  CHECK(e2 == e1 && e2->stat28 == 7u && cache.stats().hits == 1u);
  auto* e3 = cache.LookupOrLoad(mem.data(), kMesh, 2u);
  CHECK(e3 != nullptr && e3->stat28 == 123u && cache.stats().misses == 2u);

  // Misaligned mesh address (+4): sphere_vec_ppc still aligns down to 16 bytes like lvx128.
  constexpr uint32_t kMis = 0x15004u;
  iw::gm::StU32(mem.data(), 0x15020u, 0x01020304u);
  iw::gm::StU32(mem.data(), 0x15024u, 0x05060708u);
  iw::gm::StU32(mem.data(), 0x15028u, 0x090A0B0Cu);
  iw::gm::StU32(mem.data(), 0x1502Cu, 0x0D0E0F10u);
  iw::gm::StU32(mem.data(), kMis + 8u, 0u);
  iw::gm::StU32(mem.data(), kMis + 20u, iw::layout::ngl::NativeMeshEntry::kInlineLods + 1u);
  iw::gm::StU32(mem.data(), kMis + 24u, kLodTable);
  auto* em = cache.LookupOrLoad(mem.data(), kMis, 2u);
  CHECK(em != nullptr);
  CHECK(em->sphere_vec_ppc[3] == 0x01020304u && em->sphere_vec_ppc[0] == 0x0D0E0F10u);
  CHECK(!em->EnsureLods(mem.data()));  // > kInlineLods falls back cleanly without allocating
  CHECK(em->has_complete_surfaces());    // surface_count == 0 completes immediately without touching surface_table
  return 0;
}

static int TestXenosTexture() {
  using iw::x360::gpu::PhysicalSpan;
  using iw::x360::gpu::XenosTexture;

  std::vector<uint8_t> phys_mem(0x40000u, 0u);
  PhysicalSpan phys{phys_mem.data(), phys_mem.size()};

  // 1) Linear k_8_8_8_8 (format=6), 4x4, pitch=32, endian=2 (32-bit byte swap), identity swizzle (0,1,2,3 -> 0x688).
  const uint32_t base_linear = 0x1000u;
  // Store RGBA=(0x11, 0x22, 0x33, 0x44) at (0,0) in big-endian (so endian=2 swaps to 0x11,0x22,0x33,0x44).
  phys_mem[base_linear + 0] = 0x44u;
  phys_mem[base_linear + 1] = 0x33u;
  phys_mem[base_linear + 2] = 0x22u;
  phys_mem[base_linear + 3] = 0x11u;
  const uint32_t swizzle_xyzw = (0u) | (1u << 3) | (2u << 6) | (3u << 9);
  std::array<uint32_t, 6> fetch_linear = {
      2u | (1u << 22),                  // type=2, pitch=32, linear
      base_linear | (2u << 6) | 6u,     // physical, endian=2, format=k_8_8_8_8
      3u | (3u << 13),                  // 4x4
      swizzle_xyzw << 1,                // swizzle
      0u,                               // max_mip_level=0
      0u,                               // not packed
  };
  std::vector<uint8_t> bgra;
  uint32_t w = 0, h = 0;
  std::string why;
  CHECK(XenosTexture::DecodeTopLevel(phys, fetch_linear, bgra, w, h, why));
  CHECK(w == 4u && h == 4u && bgra.size() == 4u * 4u * 4u);
  // DecodeSurface writes BGRA: out[0]=c[2], out[1]=c[1], out[2]=c[0], out[3]=c[3]
  CHECK(bgra[0] == 0x33u && bgra[1] == 0x22u && bgra[2] == 0x11u && bgra[3] == 0x44u);

  // 2) Tiled k_DXT1 (format=18), 4x4, endian=1 (16-bit swap).
  const uint32_t base_dxt1 = 0x4000u;
  const int32_t row0 = XenosTexture::TiledRow(0, 32, 3u);
  const uint32_t off0 = static_cast<uint32_t>(XenosTexture::TiledOffset(0, 0, 3u, row0));
  // Pure red c0=0xF800, pure green c1=0x07E0, indices=0 (all texels c0=red).
  // Little-endian DXT1 bytes: 00 F8 E0 07 00 00 00 00; with endian=1 (swap 16-bit pairs): F8 00 07 E0 00 00 00 00.
  const uint8_t dxt1_be16[8] = {0xF8u, 0x00u, 0x07u, 0xE0u, 0x00u, 0x00u, 0x00u, 0x00u};
  std::memcpy(&phys_mem[base_dxt1 + off0], dxt1_be16, 8u);
  std::array<uint32_t, 6> fetch_dxt1 = {
      (1u << 31) | (1u << 22) | 2u,     // tiled, pitch=32, type=2
      base_dxt1 | (1u << 6) | 18u,      // physical, endian=1, format=k_DXT1
      3u | (3u << 13),                  // 4x4
      swizzle_xyzw << 1,
      0u,
      0u,
  };
  CHECK(XenosTexture::DecodeTopLevel(phys, fetch_dxt1, bgra, w, h, why));
  CHECK(w == 4u && h == 4u);
  for (size_t i = 0; i < 16u; ++i) {
    CHECK(bgra[i * 4 + 0] == 0u && bgra[i * 4 + 1] == 0u && bgra[i * 4 + 2] == 255u && bgra[i * 4 + 3] == 255u);
  }

  // 3) ReadBytePlane fast path (tiled k_8, 32x32, endian=0).
  const uint32_t base_plane = 0x10000u;
  for (uint32_t y = 0; y < 32u; ++y) {
    const int32_t row = XenosTexture::TiledRow(static_cast<int32_t>(y), 32, 0u);
    for (uint32_t x = 0; x < 32u; ++x) {
      const uint32_t off = static_cast<uint32_t>(XenosTexture::TiledOffset(static_cast<int32_t>(x), static_cast<int32_t>(y), 0u, row));
      phys_mem[base_plane + off] = static_cast<uint8_t>((y * 32u + x) & 0xFFu);
    }
  }
  std::array<uint32_t, 6> fetch_plane = {
      (1u << 31) | (1u << 22) | 2u,
      base_plane | 2u,                  // format=k_8, endian=0
      31u | (31u << 13),                // 32x32
      swizzle_xyzw << 1,
      0u,
      0u,
  };
  std::vector<uint8_t> plane;
  uint32_t stride = 0;
  CHECK(XenosTexture::ReadBytePlane(phys, fetch_plane, plane, w, h, stride));
  CHECK(w == 32u && h == 32u && stride == 32u && plane.size() == 1024u);
  for (uint32_t y = 0; y < 32u; ++y) {
    for (uint32_t x = 0; x < 32u; ++x) {
      CHECK(plane[y * stride + x] == static_cast<uint8_t>((y * 32u + x) & 0xFFu));
    }
  }

  // 4) A lamp's falloff curve (World at War's falloff_linear): 16 x 1 texels of one byte with packed mips, so its row
  //    is the tile's 17th, 2048 bytes in: past the 1024 bytes that 32 x 32 texels have, inside the 4096 they take.
  const uint32_t base_curve = 0x12000u;
  const uint8_t curve[16] = {255, 255, 244, 223, 202, 181, 159, 138, 117, 96, 74, 53, 32, 11, 0, 0};
  std::memcpy(&phys_mem[base_curve + 0x800u], curve, 8u);
  std::memcpy(&phys_mem[base_curve + 0x840u], curve + 8, 8u);
  std::array<uint32_t, 6> fetch_curve = {
      (1u << 31) | (1u << 22) | 2u,
      base_curve | 2u,                  // format=k_8, endian=0
      15u,                              // 16x1
      0xA00u << 1,                      // red in all three colors, alpha 1
      4u << 6,                          // 5 levels
      1u << 11,                         // packed mips
  };
  CHECK(XenosTexture::DecodeTopLevel(phys, fetch_curve, bgra, w, h, why));
  CHECK(w == 16u && h == 1u && bgra.size() == 64u);
  for (uint32_t x = 0; x < 16u; ++x) {
    CHECK(bgra[x * 4u] == curve[x] && bgra[x * 4u + 2u] == curve[x] && bgra[x * 4u + 3u] == 255u);
  }

  // 5) Cube faces (Call of Duty 2 and 4's skies): each face 4 KB apart at least. 64 x 64 DXT1 is 32 x 32 blocks of 8
  //    bytes; 32 x 32 texels of one byte are 1024 bytes, rounded up; an unknown format has no size.
  const std::array<uint32_t, 6> fetch_cube = {(1u << 31) | (2u << 22) | 2u, 18u, 63u | (63u << 13), 0u, 0u, 3u << 9};
  CHECK(XenosTexture::CubeFaceBytes(fetch_cube) == 8192u);
  const std::array<uint32_t, 6> fetch_small = {(1u << 22) | 2u, 2u, 31u | (31u << 13), 0u, 0u, 3u << 9};
  CHECK(XenosTexture::CubeFaceBytes(fetch_small) == 4096u);
  const std::array<uint32_t, 6> fetch_unknown = {2u, 63u, 63u | (63u << 13), 0u, 0u, 3u << 9};
  CHECK(XenosTexture::CubeFaceBytes(fetch_unknown) == 0u);
  return 0;
}

static int TestXenosVertex() {
  using iw::x360::gpu::PhysicalSpan;
  using iw::x360::gpu::XenosVertex;

  // DEC3N: x=+511 (+1.0), y=-511 (-1.0), z=0 (0.0)
  float n[3] = {};
  const uint32_t dec3n = (511u) | ((static_cast<uint32_t>(-511) & 0x3FFu) << 10) | (0u << 20);
  XenosVertex::UnpackDec3N(dec3n, n);
  CHECK(std::fabs(n[0] - 1.0f) < 1e-6f);
  CHECK(std::fabs(n[1] + 1.0f) < 1e-6f);
  CHECK(std::fabs(n[2]) < 1e-6f);

  // DEC3N -512 clamps to -1.0f
  XenosVertex::UnpackDec3N(0x200u, n);
  CHECK(n[0] == -1.0f);

  // HEND3N: x=+1023 (+1.0), y=-1023 (-1.0), z=+511 (+1.0)
  const uint32_t hend3n = (1023u) | ((static_cast<uint32_t>(-1023) & 0x7FFu) << 11) | (511u << 22);
  XenosVertex::UnpackHenD3N(hend3n, n);
  CHECK(std::fabs(n[0] - 1.0f) < 1e-6f);
  CHECK(std::fabs(n[1] + 1.0f) < 1e-6f);
  CHECK(std::fabs(n[2] - 1.0f) < 1e-6f);

  // HalfToFloat: 1.0 (0x3C00), -2.5 (0xC100), subnormal 1*2^-24 (0x0001), +Inf (0x7C00 -> 65504.0f)
  CHECK(XenosVertex::HalfToFloat(0x3C00u) == 1.0f);
  CHECK(XenosVertex::HalfToFloat(0xC100u) == -2.5f);
  CHECK(XenosVertex::HalfToFloat(0x0001u) == (1.0f / 16777216.0f));
  CHECK(XenosVertex::HalfToFloat(0x7C00u) == 65504.0f);
  CHECK(XenosVertex::HalfToFloat(0xFC00u) == -65504.0f);

  // Real Xbox 360 hardware oracle (07-d3d.jsonl vupkd3d128 type 3 & type 5):
  // half-denormals flush to signed zero, exponent 31 decodes as extended finite range (65536..131008).
  auto f32_bits = [](float f) {
    uint32_t b = 0;
    std::memcpy(&b, &f, 4);
    return b;
  };
  CHECK(f32_bits(XenosVertex::HalfToFloatX360(0x03FFu)) == 0x00000000u);
  CHECK(f32_bits(XenosVertex::HalfToFloatX360(0x8001u)) == 0x80000000u);
  CHECK(f32_bits(XenosVertex::HalfToFloatX360(0x7C00u)) == 0x47800000u);  // +65536.0f
  CHECK(f32_bits(XenosVertex::HalfToFloatX360(0xFC00u)) == 0xC7800000u);  // -65536.0f
  CHECK(f32_bits(XenosVertex::HalfToFloatX360(0x7FFFu)) == 0x47FFE000u);  // +131008.0f
  CHECK(f32_bits(XenosVertex::HalfToFloatX360(0xFFFFu)) == 0xC7FFE000u);  // -131008.0f

  // IW model vertex round-trip
  std::vector<uint8_t> vmem(128u, 0u);
  iw::gm::StF32(vmem.data(), 0x00u, 10.0f);
  iw::gm::StF32(vmem.data(), 0x04u, -20.0f);
  iw::gm::StF32(vmem.data(), 0x08u, 30.0f);
  iw::gm::StU32(vmem.data(), 0x14u, (0x3C00u << 16) | 0xC100u);  // u=1.0, v=-2.5
  iw::gm::StU32(vmem.data(), 0x18u, dec3n);
  PhysicalSpan phys{vmem.data(), vmem.size()};
  float corner[11] = {};
  XenosVertex::DecodeIwModelVertex(phys, 0u, corner);
  CHECK(corner[0] == 10.0f && corner[1] == -20.0f && corner[2] == 30.0f);
  CHECK(corner[3] == 1.0f && corner[4] == -2.5f);
  CHECK(std::fabs(corner[8] - 1.0f) < 1e-6f && std::fabs(corner[9] + 1.0f) < 1e-6f);

  // Real Xbox 360 hardware vupkd3d128 (all 7 types, verified against 117.4M Falcon hardware cases):
  uint32_t lanes[4] = {};
  // Type 0: D3DCOLOR (0x0c0d0e0f -> RGBA biased by 1.0f)
  XenosVertex::Vupkd3d128X360(0u, 0u, 0x0C0D0E0Fu, lanes);
  CHECK(lanes[0] == 0x3F80000Du && lanes[1] == 0x3F80000Eu && lanes[2] == 0x3F80000Fu && lanes[3] == 0x3F80000Cu);
  // Type 1: NORMSHORT2 (0x7FFF8000 -> +32767 and -32768->QNaN, 0.0f, 1.0f)
  XenosVertex::Vupkd3d128X360(4u, 0u, 0x7FFF8000u, lanes);
  CHECK(lanes[0] == 0x40407FFFu && lanes[1] == 0x7FC00000u && lanes[2] == 0x00000000u && lanes[3] == 0x3F800000u);
  // Type 2: NORMPACKED32 / DEC3N (0x20080200 -> all 3x -512 -> QNaN, w=0 -> 1.0f)
  XenosVertex::Vupkd3d128X360(8u, 0u, 0x20080200u, lanes);
  CHECK(lanes[0] == 0x7FC00000u && lanes[1] == 0x7FC00000u && lanes[2] == 0x7FC00000u && lanes[3] == 0x3F800000u);
  // Type 4: NORMSHORT4 (w2=0x80000001, w3=0x7FFF8000)
  XenosVertex::Vupkd3d128X360(16u, 0x80000001u, 0x7FFF8000u, lanes);
  CHECK(lanes[0] == 0x7FC00000u && lanes[1] == 0x40400001u && lanes[2] == 0x40407FFFu && lanes[3] == 0x7FC00000u);
  // Type 6: NORMPACKED64 (w2=0x08090A0B, w3=0x0C0D0E0F)
  XenosVertex::Vupkd3d128X360(24u, 0x08090A0Bu, 0x0C0D0E0Fu, lanes);
  CHECK(lanes[0] == 0x403D0E0Fu && lanes[1] == 0x4040B0C0u && lanes[2] == 0x4038090Au && lanes[3] == 0x3F800000u);
  return 0;
}

static int TestD3dQueriesAndSkipDraws() {
  using namespace iw::x360::gpu;

  D3dQueries queries(1u);
  queries.OnIssue(0x40010000u, static_cast<uint32_t>(QueryIssueFlags::kBegin));
  queries.OnIssue(0x40010000u, static_cast<uint32_t>(QueryIssueFlags::kEnd));
  auto ans = queries.OnGetData(0x40010000u, true);
  CHECK(ans.ready && ans.samples == 1u);

  queries.SetNativeSamples(0x40010000u, 170400u);
  ans = queries.OnGetData(0x40010000u, false);
  CHECK(ans.ready && ans.samples == 170400u);

  auto unknown_ans = queries.OnGetData(0x40099999u, false);
  CHECK(unknown_ans.ready && unknown_ans.samples == 1u);
  CHECK(queries.stats().begins == 1u && queries.stats().ends == 1u);
  CHECK(queries.stats().answered_known == 2u && queries.stats().answered_default == 1u);

  D3dSkipDraws gate(kDrawsCod3);
  CHECK(!gate.NativePresenting());
  CHECK(!gate.ShouldSkip(D3dDrawKind::kDrawIndexed));
  gate.SetNativePresenting(true);
  CHECK(gate.ShouldSkip(D3dDrawKind::kDrawIndexed));
  CHECK(gate.ShouldSkip(D3dDrawKind::kDrawUp));
  CHECK(gate.ShouldSkip(D3dDrawKind::kDraw));
  CHECK(gate.ShouldSkip(D3dDrawKind::kClear));
  CHECK(gate.ShouldSkip(D3dDrawKind::kResolve));
  CHECK(gate.stats().total() == 5u);
  gate.SetNativePresenting(false);
  CHECK(!gate.ShouldSkip(D3dDrawKind::kResolve));
  return 0;
}

static int TestNativeMemory64AndHandles() {
  using namespace iw::x360::mem;
  const auto info = QueryPlatformMemoryInfo();
  CHECK(info.is_64bit);
  CHECK(info.page_size >= 4096u);
  CHECK(info.alloc_granularity >= 65536u);

  // Reserve 6 GiB (> 4 GiB 32-bit ceiling!) with leading & trailing guard pages, committing only what is used.
  NativeArena64 arena;
  const uint64_t kSixGiB = 6ull * 1024ull * 1024ull * 1024ull;
  CHECK(arena.Reserve(kSixGiB, true));
  CHECK(arena.IsReserved() && arena.ReservedBytes() == kSixGiB);
  CHECK(arena.Stats().committed_bytes == 0u && arena.Stats().guard_pages);

  void* p1 = arena.Allocate(4096u, 64u);
  void* p2 = arena.Allocate(131072u, 256u);
  CHECK(p1 != nullptr && p2 != nullptr);
  CHECK((reinterpret_cast<uintptr_t>(p1) & 63u) == 0u);
  CHECK((reinterpret_cast<uintptr_t>(p2) & 255u) == 0u);
  std::memset(p1, 0xAB, 4096u);
  std::memset(p2, 0xCD, 131072u);
  CHECK(arena.Stats().committed_bytes >= 131072u + 4096u);
  CHECK(arena.Stats().committed_bytes < 1024u * 1024u);  // only committed what we touched, not 6 GiB!

  // 32-bit guest handle <-> 64-bit native pointer bridge (zero truncation + UAF rejection)
  HandleTable64 table;
  const uint32_t h1 = table.Register(p1, 4096u, 1u, 42u);
  const uint32_t h2 = table.Register(p2, 131072u, 2u, 42u);
  CHECK(HandleTable64::IsNativeHandle(h1) && HandleTable64::IsNativeHandle(h2));
  CHECK(!HandleTable64::IsNativeHandle(0x82000000u));  // guest code range is never a native handle
  CHECK(!HandleTable64::IsNativeHandle(0x40000000u));  // BlockArena range is never a native handle

  NativeBlock64 blk{};
  CHECK(table.Resolve(h1, &blk) && blk.ptr == p1 && blk.size_bytes == 4096u && blk.kind == 1u);
  CHECK(table.Resolve(h2, &blk) && blk.ptr == p2 && blk.size_bytes == 131072u && blk.owner_tag == 42u);

  // Unregister h1 -> stale handle must immediately fail Resolve() even if slot is reused
  CHECK(table.Unregister(h1));
  CHECK(!table.Resolve(h1, &blk));
  const uint32_t h1_reused = table.Register(p1, 4096u, 1u, 99u);
  CHECK(h1_reused != h1);  // generation bumped!
  CHECK(!table.Resolve(h1, &blk));
  CHECK(table.Resolve(h1_reused, &blk) && blk.ptr == p1);

  // Bulk unload by owner tag (e.g., level/zone unload)
  CHECK(table.UnregisterOwner(42u) == 1u);
  CHECK(!table.Resolve(h2, &blk));
  CHECK(table.Resolve(h1_reused, &blk));

  // Decommit physical pages on level unload while keeping the 6 GiB 64-bit reservation
  arena.Reset(true);
  CHECK(arena.Stats().used_bytes == 0u && arena.Stats().committed_bytes == 0u && arena.Stats().decommit_ops == 1u);
  void* p3 = arena.Allocate(8192u, 64u);
  CHECK(p3 == p1);  // re-commits cleanly from the start of the 6 GiB reservation
  arena.Release();
  CHECK(!arena.IsReserved());
  return 0;
}

int TestNativeGrassCache() {
  std::vector<uint8_t> mem(4096u, 0u);
  const uint32_t block = 0x100u;
  const uint32_t info = 0x200u;
  const uint32_t patches = 0x400u;
  iw::gm::StU32(mem.data(), info + 0u, 7u);
  iw::gm::StU32(mem.data(), info + 4u, 3u);
  iw::gm::StU32(mem.data(), info + 8u, 0x7F800042u);   // sNaN preserved bit-for-bit
  iw::gm::StU32(mem.data(), info + 12u, 0x80000000u);  // -0.0f preserved bit-for-bit
  for (uint32_t i = 0; i < 3u; ++i) {
    iw::gm::StU32(mem.data(), patches + i * 12u + 0u, i * 11u);
    iw::gm::StU32(mem.data(), patches + i * 12u + 4u, 0x3F800000u + i);
    iw::gm::StU32(mem.data(), patches + i * 12u + 8u, 0x7F800010u + i);
  }
  iw::layout::ngl::NativeGrassCache cache;
  auto* e1 = cache.LookupOrLoad(mem.data(), block, info, patches, 1u);
  CHECK(e1 != nullptr && e1->has_complete_patches());
  CHECK(cache.stats().misses == 1u && cache.stats().hits == 0u);
  CHECK(e1->block_index == 7 && e1->patch_count == 3);
  CHECK(e1->z0_bits == 0x7F800042u && e1->z1_bits == 0x80000000u);
  CHECK(e1->patches[2].index == 22 && e1->patches[2].z1_bits == 0x7F800012u);

  // Hit on same generation + pointers
  auto* e2 = cache.LookupOrLoad(mem.data(), block, info, patches, 1u);
  CHECK(e2 == e1 && cache.stats().hits == 1u);
  cache.NoteSwapsAvoided(9u);
  CHECK(cache.stats().swaps_avoided == 9u);

  // Pointer change (info or patches) forces reload without bumping generation
  CHECK(cache.LookupOrLoad(mem.data(), block, info, patches + 12u, 1u) != nullptr);
  CHECK(cache.stats().misses == 2u);

  // Generation bump invalidates cleanly
  CHECK(cache.LookupOrLoad(mem.data(), block, info, patches, 2u) != nullptr);
  CHECK(cache.stats().misses == 3u);

  // >100 patches falls back cleanly (has_complete_patches == false)
  iw::gm::StU32(mem.data(), info + 4u, 101u);
  auto* big = cache.LookupOrLoad(mem.data(), block, info, patches, 3u);
  CHECK(big != nullptr && !big->has_complete_patches());

  // 0 patches is complete with zero dereferences
  iw::gm::StU32(mem.data(), info + 4u, 0u);
  auto* empty = cache.LookupOrLoad(mem.data(), block, info, 0u, 4u);
  CHECK(empty != nullptr && empty->has_complete_patches() && empty->patch_count == 0);
  return 0;
}

int main() {
  if (TestGuestMemAndTitleTable() != 0) return 1;
  if (TestD3dNoHardwareAllTitles() != 0) return 1;
  if (TestD3dGammaAllTitles() != 0) return 1;
  if (TestNativeMeshRoundTrip() != 0) return 1;
  if (TestNativeGrassCache() != 0) return 1;
  if (TestXenosTexture() != 0) return 1;
  if (TestXenosVertex() != 0) return 1;
  if (TestD3dQueriesAndSkipDraws() != 0) return 1;
  if (TestNativeMemory64AndHandles() != 0) return 1;
  std::printf("ALL x360_native host unit tests PASSED (6 titles GPU + Xenos tex/vtx + X360 oracle + 6GiB 64-bit mem/handles)\n");
  return 0;
}
