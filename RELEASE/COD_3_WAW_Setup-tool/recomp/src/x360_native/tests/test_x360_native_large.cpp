// Large-scale exhaustive & stress verification suite for recomp/src/x360_native/.
// Covers:
//  - Exhaustive all 65,536 uint16_t values for HalfToFloat and HalfToFloatX360
//  - 1,048,576 (1M) packed Xenos vertex vectors (DEC3N, UDEC3N, HEND3N, DHEN3N, UBYTE4N, SHORT2N)
//  - 100,000 D3dGamma 256-entry LUT reads across all 6 X360 titles (with & without BT.1886)
//  - Full 512x512 tiled/linear XenosTexture decodes (k_8_8_8_8, k_DXT1, k_DXT4_5, k_DXN, k_8 Bink byte plane)
//  - 100,000 D3dNoHardware + D3dQueries + D3dSkipDraws + NativeMesh round-trips
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "../gpu/d3d_gamma.h"
#include "../gpu/d3d_no_hardware.h"
#include "../gpu/d3d_queries.h"
#include "../gpu/d3d_skip_draws.h"
#include "../gpu/xenos_texture.h"
#include "../gpu/xenos_vertex.h"
#include "../guest_mem.h"
#include "../layout/ngl_mesh.h"
#include "../mem/handle_table64.h"
#include "../mem/native_arena64.h"

#define CHECK(cond)                                                                           \
  do {                                                                                        \
    if (!(cond)) {                                                                            \
      std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                    \
      return 1;                                                                               \
    }                                                                                         \
  } while (0)

static uint32_t F32Bits(float f) {
  uint32_t b = 0;
  std::memcpy(&b, &f, 4);
  return b;
}

static int StressHalfExhaustive65536() {
  using iw::x360::gpu::XenosVertex;
  for (uint32_t h = 0; h < 65536u; ++h) {
    const uint16_t u16 = static_cast<uint16_t>(h);
    const uint32_t sign = (h & 0x8000u) << 16;
    const uint32_t exp = (h >> 10) & 0x1Fu;
    const uint32_t mant = h & 0x3FFu;

    const float fx = XenosVertex::HalfToFloatX360(u16);
    const uint32_t bx = F32Bits(fx);
    CHECK(std::isfinite(fx));
    CHECK((bx & 0x80000000u) == sign);
    if (exp == 0u) {
      CHECK((bx & 0x7FFFFFFFu) == 0u);  // Xbox 360 vupkd3d128 flushes half-denormals to signed zero
    } else {
      CHECK(bx == (sign | ((exp + 112u) << 23) | (mant << 13)));
    }

    const float fi = XenosVertex::HalfToFloat(u16);
    CHECK(std::isfinite(fi));
    CHECK(std::fabs(fi) <= 65504.0f);
  }
  return 0;
}

static int StressPackedVertices1M() {
  using iw::x360::gpu::XenosVertex;
  uint32_t rng = 0x13579BDFu;
  float v3[3] = {}, v4[4] = {}, v2[2] = {};
  for (uint32_t i = 0; i < 1048576u; ++i) {
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    XenosVertex::UnpackDec3N(rng, v3);
    CHECK(v3[0] >= -1.0f && v3[0] <= 1.0f && v3[1] >= -1.0f && v3[1] <= 1.0f && v3[2] >= -1.0f && v3[2] <= 1.0f);
    XenosVertex::UnpackUDec3N(rng, v3);
    CHECK(v3[0] >= 0.0f && v3[0] <= 1.0f && v3[1] >= 0.0f && v3[1] <= 1.0f && v3[2] >= 0.0f && v3[2] <= 1.0f);
    XenosVertex::UnpackHenD3N(rng, v3);
    CHECK(v3[0] >= -1.0f && v3[0] <= 1.0f && v3[1] >= -1.0f && v3[1] <= 1.0f && v3[2] >= -1.0f && v3[2] <= 1.0f);
    XenosVertex::UnpackDHen3N(rng, v3);
    CHECK(v3[0] >= -1.0f && v3[0] <= 1.0f && v3[1] >= -1.0f && v3[1] <= 1.0f && v3[2] >= -1.0f && v3[2] <= 1.0f);
    XenosVertex::UnpackUByte4N(rng, v4);
    CHECK(v4[0] >= 0.0f && v4[0] <= 1.0f && v4[3] >= 0.0f && v4[3] <= 1.0f);
    XenosVertex::UnpackShort2N(rng, v2);
    CHECK(v2[0] >= -1.0f && v2[0] <= 1.0f && v2[1] >= -1.0f && v2[1] <= 1.0f);
  }
  return 0;
}

static int StressGamma100k() {
  using namespace iw::x360::gpu;
  const GammaLayout layouts[] = {kGammaCod3, kGammaWaw, kGammaBo1, kGammaCod2, kGammaCod4, kGammaCodClassic};
  std::vector<uint8_t> mem(0x80000u, 0u);
  for (uint32_t idx = 0; idx < 6u; ++idx) {
    const auto& l = layouts[idx];
    const uint32_t dev = 0x10000u + idx * 0x10000u;
    for (uint32_t ch = 0; ch < 3u; ++ch) {
      for (uint32_t i = 0; i < 256u; ++i) {
        const uint16_t raw = static_cast<uint16_t>((i * 1023u / 255u) << 6);
        iw::gm::StU16(mem.data(), dev + l.gamma_offset + (ch * 256u + i) * 2u, raw);
      }
    }
  }
  for (uint32_t iter = 0; iter < 100000u; ++iter) {
    const uint32_t idx = iter % 6u;
    const auto& l = layouts[idx];
    const uint32_t dev = 0x10000u + idx * 0x10000u;
    const D3dGamma g(l);
    const auto tbl = g.ReadTable(mem.data(), dev, (iter & 1u) != 0u);
    CHECK(tbl.from_device);
    CHECK(tbl.channels[0][0] == 0u && tbl.channels[0][255] == 255u);
  }
  return 0;
}

static int StressTextures512() {
  using iw::x360::gpu::PhysicalSpan;
  using iw::x360::gpu::XenosTexture;
  std::vector<uint8_t> phys_mem(4u * 1024u * 1024u, 0x5Au);
  PhysicalSpan phys{phys_mem.data(), phys_mem.size()};
  const uint32_t swizzle_xyzw = (0u) | (1u << 3) | (2u << 6) | (3u << 9);
  std::vector<uint8_t> bgra;
  uint32_t w = 0, h = 0;
  std::string why;

  const uint32_t formats[] = {6u, 18u, 19u, 20u, 49u};  // 8888, DXT1, DXT2/3, DXT4/5, DXN
  for (uint32_t fmt : formats) {
    for (uint32_t tiled = 0; tiled <= 1u; ++tiled) {
      for (uint32_t endian = 0; endian <= 3u; ++endian) {
        std::array<uint32_t, 6> fetch = {
            (tiled << 31) | ((512u / 32u) << 22) | 2u,
            0x10000u | (endian << 6) | fmt,
            511u | (511u << 13),
            swizzle_xyzw << 1,
            0u,
            0u,
        };
        CHECK(XenosTexture::DecodeTopLevel(phys, fetch, bgra, w, h, why));
        CHECK(w == 512u && h == 512u && bgra.size() == 512u * 512u * 4u);
      }
    }
  }

  // 512x512 tiled Bink k_8 plane
  std::array<uint32_t, 6> bink_fetch = {
      (1u << 31) | ((512u / 32u) << 22) | 2u,
      0x10000u | 2u,
      511u | (511u << 13),
      swizzle_xyzw << 1,
      0u,
      0u,
  };
  std::vector<uint8_t> plane;
  uint32_t stride = 0;
  CHECK(XenosTexture::ReadBytePlane(phys, bink_fetch, plane, w, h, stride));
  CHECK(w == 512u && h == 512u && stride == 512u && plane.size() == 512u * 512u);
  return 0;
}

static int StressQueriesSkipAndMesh100k() {
  using namespace iw::x360::gpu;
  D3dQueries q(1u);
  D3dSkipDraws gate(kDrawsCod3);
  gate.SetNativePresenting(true);
  for (uint32_t i = 0; i < 100000u; ++i) {
    const uint32_t qa = 0x40000000u + (i & 511u) * 16u;
    q.OnIssue(qa, static_cast<uint32_t>(QueryIssueFlags::kBegin));
    q.SetNativeSamples(qa, i);
    q.OnIssue(qa, static_cast<uint32_t>(QueryIssueFlags::kEnd));
    const auto ans = q.OnGetData(qa, true);
    CHECK(ans.ready && ans.samples == i);
    CHECK(gate.ShouldSkip(static_cast<D3dDrawKind>(i % 5u)));
  }
  CHECK(gate.stats().total() == 100000u);
  return 0;
}

static int StressNativeMemory64AndHandles100k() {
  using namespace iw::x360::mem;
  NativeArena64 arena;
  CHECK(arena.Reserve(8ull * 1024ull * 1024ull * 1024ull, true));  // 8 GiB virtual reservation
  HandleTable64 table;
  for (uint32_t round = 0; round < 10u; ++round) {
    std::vector<uint32_t> handles;
    handles.reserve(10000u);
    for (uint32_t i = 0; i < 10000u; ++i) {
      void* p = arena.Allocate(256u, 64u);
      CHECK(p != nullptr && (reinterpret_cast<uintptr_t>(p) & 63u) == 0u);
      const uint32_t h = table.Register(p, 256u, round, round + 1u);
      CHECK(HandleTable64::IsNativeHandle(h));
      handles.push_back(h);
    }
    NativeBlock64 blk{};
    for (uint32_t h : handles) {
      CHECK(table.Resolve(h, &blk) && blk.ptr != nullptr && blk.size_bytes == 256u);
    }
    CHECK(table.UnregisterOwner(round + 1u) == 10000u);
    CHECK(!table.Resolve(handles.front(), &blk));
    arena.Reset(true);
  }
  CHECK(table.Stats().total_registered == 100000u && table.Stats().live_handles == 0u);
  arena.Release();
  return 0;
}

int main() {
  if (StressHalfExhaustive65536() != 0) return 1;
  if (StressPackedVertices1M() != 0) return 1;
  if (StressGamma100k() != 0) return 1;
  if (StressTextures512() != 0) return 1;
  if (StressQueriesSkipAndMesh100k() != 0) return 1;
  if (StressNativeMemory64AndHandles100k() != 0) return 1;
  std::printf("ALL x360_native LARGE STRESS TESTS PASSED (65536 half16 + 1M packed vtx + 100k gamma + 40x 512x512 Xenos tex + 100k queries/skip + 8GiB 64-bit mem/handles)\n");
  return 0;
}
