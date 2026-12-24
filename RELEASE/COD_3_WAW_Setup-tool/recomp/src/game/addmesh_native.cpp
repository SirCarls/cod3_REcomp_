// cod3 - [native1201] 2026-12-01 PROPOSAL for thread2: nglListAddMesh and the list submit as native code.
//
// F-hotspots item 2 (native1201/F-hotspots/PLAN.md). In the cod3mp 4-player profile nglListAddMesh 0x8214CD00
// [cod3mp 0x82164BA8] and its helpers are ~7.7% of the main thread: the bounds scale 0x8214C808 [0x821646B0]
// 1.4%, the view-sphere test 0x821605F8 [0x82178338] -> 0x820C1A18 [0x820D2080] 2.2%, the submit 0x8214C2B8
// [0x82164160] 1.5%. This file does them natively, operation for operation as the generated code, so every byte
// they write is the translated code's byte (README.md lists the bytes; the host test compares them).
//
// nglListAddMesh(mesh r3, matrix r4, params r5, material r6, callback r7) -> node r3 (0 when not drawn)
//   mesh == 0 or mesh+8 (surfaces) == 0: 0.
//   The scene (*0x8290E9A4) has a pending state flush (scene+1032 != 0): 0x8212D0E8 runs it first (clears the
//     byte, then 0x8212C700; once a frame at most), the game's function, called where the code calls it.
//   flags = params ? params[0] : 0. scale = *0x820014D0 (1.0). flags & 2: 0x8214C808 scales the matrix's three
//     axes by params+16's x, y, z (sign bits cleared), writes the result to the static 0x82912C00 (64 bytes),
//     sets bit 0 of 0x82912C40, scale = the largest of the three; the matrix used is then the static one.
//   centre = matrix x mesh+32 (VMX madd, rows 3, 0, 1, 2); radius = mesh+44 x scale.
//   flags & 0x40, or the sphere inside all 6 planes at scene+656 (0x820C1A18): drawn; else 0.
//   mesh+20 (LODs) != 0: 0x8214C708 picks the LOD (flags & 0x80: params+12's, else by the centre's view depth
//     through scene+368 against each LOD's distance).
//   node = the frame allocator's top (*0x8290E9BC) rounded up to 64; top = node + 160.
//     node+0..63: the matrix (4 x 16 bytes); node+64..127: flags & 1: scene+432 transposed (VMX perms);
//     else matrix x scene+432 (VMX madds), transposed; node+128: the mesh (or LOD); node+140: scale;
//     node+136: params itself when flags & 0x80000000, else a 32-byte copy of params (or of the default
//     0x82912BE0) from the allocator (top rounded up to 16, top += 32); node+132: *material (or the default
//     *0x825B315C); node+144: 0. Then callback(node) when given (the game's function; it links the node).
// submit 0x8214C2B8(r3, node r4): for each of the mesh's surfaces (mesh+12, mesh+8 of them, 8 bytes each, the
//   surface at +4): surface->+52->+4 object's virtual 3 (r3 the object, r4 node, r5 surface, r6 surface+52),
//   then stats: 0x8290F3F8+116 += sum of surface+72, +112 += mesh+28; mesh+52 = the frame (*0x8290F28C), and
//   *(mesh+48)+4 too when mesh+48 is set; r3 is stored at the caller's r1+20 (its parameter area).
//
// Exactness: the VMX parts with the generated code's own operations (VmxFloat, VectorMultiplyAdd, XenonDotProduct,
// rex::ppc::simde_mm_perm_epi8_, unpack, shuffle, andnot/xor/or, cmpgt), the flush-mode switches in the same
// order (ctx.fpscr), loads aligned down to 16 as lvx does, and every guest write at the same point of the
// sequence, so even overlapping inputs give the same bytes. Nothing reads a clock; the result is the same at
// every frame rate.
//
// Check mode (as grass_native.cpp): the first kChecks calls, then one in kSpotEvery (every call with
// cod3_native_addmesh_check_all). AddMesh: the allocator top, the node's 192 bytes, the static matrix and its
// flag are saved; the native version runs without the callback; its bytes are kept aside; the saved bytes are
// put back; the game's code runs with r7 = 0; all of it and r3 are compared; then the callback runs once for
// the node. A difference keeps the game's result and switches native off for the session. Submit: the virtual
// calls run once (the game's code on a checked call); the bookkeeping words are compared with what the native
// sum gives from the same surfaces afterwards.
//
// Both programs: the same instructions in cod3mp (generated code compared, addresses masked; only constants'
// and globals' addresses differ). tools/mp_aliases.py points sub_8214CD00 and sub_8214C2B8 at the cod3mp
// functions (rows in ../campaign_map_rows.tsv).

#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

#if !defined(COD3_ADDMESH_HOST_TEST)
#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/system/kernel_state.h>

#include "game/console_math.h"
#include "game/native_capture.h"  // real-call captures for the off-line replay
#endif
#include <rex/platform.h>
#include <rex/ppc.h>
#include <rex/ppc/func.h>

#include "x360_native/guest_mem.h"
#include "x360_native/layout/native_mesh_cache.h"

#if defined(__clang__)
#pragma clang fp contract(off)
#pragma STDC FP_CONTRACT OFF
#endif

#if !defined(COD3_ADDMESH_HOST_TEST)
REXCVAR_DEFINE_BOOL(cod3_native_addmesh, true, "cod3/Performance",
                    "nglListAddMesh (every drawn mesh: view test, render node) and the list submit run as native "
                    "code with the same arithmetic as the game's (first calls checked against the game's code; "
                    "off: the translated Xbox 360 code)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_native_addmesh_check_all, false, "cod3/Performance",
                    "Testing: every nglListAddMesh runs both ways and every byte it writes is compared")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_native_mesh_layout, true, "cod3/Performance",
                    "Whole-screen: cache immutable CoD3 MESH v2 headers, LOD tables, and Submit surface stats in "
                    "host byte order once per frame generation so AddMesh/Submit skip per-draw endian swaps "
                    "(shared across all 1-4 split-screen views; off: read big-endian guest words each draw)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
#endif

namespace cod3_addmesh {

struct Addresses {
  uint32_t scene, top;              // the render context pointer, the frame allocator's top
  uint32_t default_scale;           // float 1.0
  uint32_t perm;                    // 16-byte constants (perm controls, masks) the node matrix uses: -16, 0, 96,
                                    // 160, 176
  uint32_t scale_consts;            // 0x8214C808's: +0 (sign mask), +32, +128
  uint32_t sphere_consts;           // 0x820C1A18's: -176, 0, +272
  uint32_t scaled, scaled_flag;     // the static scaled matrix (64 bytes) and its flag word
  uint32_t default_params, default_material;
  uint32_t stats, frame;            // submit: counters (+112, +116), the frame number
};
#if defined(COD3_MP)
constexpr Addresses kA{0x82A8C12Cu, 0x82A8C144u, 0x82001570u, 0x8201D910u, 0x8201D8F0u, 0x820640A0u,
                       0x82A8FB10u, 0x82A8FB50u, 0x82A8FAF0u, 0x825C34FCu, 0x82A8C308u, 0x82A8C1A0u};
#else
constexpr Addresses kA{0x8290E9A4u, 0x8290E9BCu, 0x820014D0u, 0x8201C5C0u, 0x8201C5A0u, 0x820654F0u,
                       0x82912C00u, 0x82912C40u, 0x82912BE0u, 0x825B315Cu, 0x8290F3F8u, 0x8290F28Cu};
#endif

constexpr uint32_t kNodeBytes = 160, kParamBytes = 32;
#if defined(COD3_MP)
constexpr uint32_t kFlushFunction = 0x82146150u;  // the scene's pending flush (campaign 0x8212D0E8)
#else
constexpr uint32_t kFlushFunction = 0x8212D0E8u;
#endif

// ---------------------------------------------------------------------------
// Guest memory and the VMX operations, as the generated code does them
// ---------------------------------------------------------------------------

// Delegate host offset + big-endian boundary helpers to shared iw::gm (zero duplicate bswap / 0xE0000000 offset).
inline uint8_t* Host(uint8_t* base, uint32_t a) { return iw::gm::Host(base, a); }
inline uint32_t LdW(uint8_t* base, uint32_t a) { return iw::gm::LdU32(base, a); }
inline void StW(uint8_t* base, uint32_t a, uint32_t v) { iw::gm::StU32(base, a, v); }
// lfs and stfs. The console moves the bits: a signalling NaN stays one, which the PC's conversions would make quiet.
inline double LoadedSingle(uint32_t bits) { return rex::ppc::StoredSingle::Load(bits); }
inline double LdF(uint8_t* base, uint32_t a) { return LoadedSingle(LdW(base, a)); }
inline uint32_t StoredBits(double x) { return rex::ppc::StoredSingle::Store(x); }

using V = simde__m128i;
inline V Mask() { return simde_mm_loadu_si128(reinterpret_cast<const simde__m128i*>(rex::ppc::VectorMaskL)); }
// lvx / lvx128: 16 bytes at the address rounded down, elements in PPC order (element 0 in lane 3).
inline V LoadV(uint8_t* base, uint32_t a) {
  return simde_mm_shuffle_epi8(simde_mm_loadu_si128(reinterpret_cast<const simde__m128i*>(Host(base, a & ~0xFu))),
                               Mask());
}
inline void StoreV(uint8_t* base, uint32_t a, V v) {
  simde_mm_storeu_si128(reinterpret_cast<simde__m128i*>(Host(base, a & ~0xFu)), simde_mm_shuffle_epi8(v, Mask()));
}
inline simde__m128 Fv(V v) { return simde_mm_castsi128_ps(v); }
inline V Iv(simde__m128 v) { return simde_mm_castps_si128(v); }
// The arithmetic: the calls the generated code makes, with the operands in the instructions' order. Each gives the
// console's bits, its NaN included, so nothing here depends on the operand order a compiler picks.
//
// x86-64 only (the targets: Linux and Windows); elsewhere the hooks aren't defined and the functions stay as
// translated (see the end of the file).
#if defined(__x86_64__) || defined(_M_X64)
#define COD3_ADDMESH_NATIVE 1
inline V Mul(V a, V b) { return Iv(rex::ppc::VmxFloat::Multiply(Fv(a), Fv(b))); }  // vmulfp
inline V Sub(V a, V b) { return Iv(rex::ppc::VmxFloat::Subtract(Fv(a), Fv(b))); }  // vsubfp
inline V Dot(V a, V b) {                                                          // vmsum4fp128
  return Iv(rex::ppc::XenonDotProduct::Dot4(Fv(a), Fv(b)));
}
inline V Madd(V a, V b, V c) {  // vmaddfp
  return Iv(cod3::ConsoleVector::MultiplyAdd(Fv(a), Fv(b), Fv(c)));
}
inline V Perm(V a, V b, V c) { return rex::ppc::simde_mm_perm_epi8_(a, b, c); }
#define COD3_SPLAT(v, imm) simde_mm_shuffle_epi32((v), (imm))  // vspltw (0xFF: element 0 ... 0x00: element 3)
// Element k (PPC order) of a vector as the stfs/lfs round trip through the stack reads it.
inline uint32_t Elem(V v, int k) {
  alignas(16) uint32_t t[4];
  simde_mm_store_si128(reinterpret_cast<simde__m128i*>(t), v);
  return t[3 - k];
}

// ---------------------------------------------------------------------------
// The helpers
// ---------------------------------------------------------------------------

// 0x8214C808: the scaled matrix (written to kA.scaled) and *scale_bits (stored single).
void BoundsScale(PPCFPSCRRegister& fp, uint8_t* base, uint32_t matrix, uint32_t params, uint32_t* scale_bits) {
  const V v7 = LoadV(base, kA.scale_consts + 128);
  V v13 = LoadV(base, kA.scale_consts);
  const V v0 = LoadV(base, params + 16);
  v13 = simde_mm_andnot_si128(v13, v0);
  const V v12 = LoadV(base, kA.scale_consts + 32);
  v13 = Perm(v13, v12, v7);
  fp.disableFlushMode();
  double f0 = LoadedSingle(Elem(v13, 1));
  double f13 = LoadedSingle(Elem(v13, 2));
  if (!(!(std::isnan(f0) || std::isnan(f13)) && f0 > f13)) f0 = f13;
  fp.disableFlushMode();
  f13 = LoadedSingle(Elem(v13, 0));
  if (!(std::isnan(f13) || std::isnan(f0)) && f13 > f0) f0 = f13;
  fp.disableFlushMode();
  *scale_bits = StoredBits(f0);
  const uint32_t flag = LdW(base, kA.scaled_flag);
  if ((flag & 1) == 0) StW(base, kA.scaled_flag, flag | 1);
  V s13 = COD3_SPLAT(v0, 0xFF), s12 = COD3_SPLAT(v0, 0xAA), s0 = COD3_SPLAT(v0, 0x55);
  const V v10 = LoadV(base, matrix);
  fp.enableFlushMode();
  s13 = Mul(v10, s13);
  const V v9 = LoadV(base, matrix + 16), v8 = LoadV(base, matrix + 32);
  s12 = Mul(v9, s12);
  s0 = Mul(v8, s0);
  const V v11 = LoadV(base, matrix + 48);
  StoreV(base, kA.scaled + 48, v11);
  StoreV(base, kA.scaled + 0, s13);
  StoreV(base, kA.scaled + 16, s12);
  StoreV(base, kA.scaled + 32, s0);
}

// 0x820C1A18: the sphere (centre, radius) inside all six planes at planes (+0..+80)? 1 or 0.
uint32_t SphereInside(PPCFPSCRRegister& fp, uint8_t* base, V centre, double radius, uint32_t planes) {
  V v12 = centre;
  fp.disableFlushMode();
  const uint32_t r = StoredBits(radius);
  const V v8 = LoadV(base, planes);
  V v0 = LoadV(base, kA.sphere_consts + 272);
  V v13 = LoadV(base, kA.sphere_consts - 176);
  v12 = simde_mm_xor_si128(v12, v0);
  const V v7 = LoadV(base, kA.sphere_consts);
  const V v6 = LoadV(base, planes + 80);
  v13 = Perm(v12, v13, v7);
  V v11 = LoadV(base, planes + 48), v10 = LoadV(base, planes + 32), v9 = LoadV(base, planes + 16);
  fp.enableFlushModeUnconditional();
  v12 = Dot(v13, v11);
  v11 = Dot(v13, v10);
  v10 = Dot(v13, v9);
  v0 = simde_mm_set1_epi32(int(r));
  v9 = Dot(v13, v8);
  V d8 = Dot(v13, v6);
  const V v5 = LoadV(base, planes + 64);
  v13 = Dot(v13, v5);
  v12 = Sub(v0, v12);
  v11 = Sub(v0, v11);
  v10 = Sub(v0, v10);
  v9 = Sub(v0, v9);
  d8 = Sub(v0, d8);
  v0 = Sub(v0, v13);
  v13 = simde_mm_or_si128(v11, v12);
  const V zero = simde_mm_set1_epi32(0);
  v12 = simde_mm_or_si128(v9, v10);
  v13 = simde_mm_or_si128(v12, v13);
  v0 = simde_mm_or_si128(v0, d8);
  v0 = simde_mm_or_si128(v13, v0);
  v0 = simde_mm_cmpgt_epi32(v0, zero);
  // cr6 from the mask (eq: no lane set); the code returns !eq.
  return simde_mm_movemask_ps(simde_mm_castsi128_ps(v0)) != 0 ? 1u : 0u;
}

// 0x8214C708: the LOD to draw (or mesh itself). Uses host-endian cached LOD entries when available.
uint32_t PickLod(PPCFPSCRRegister& fp, uint8_t* base, uint32_t mesh, uint32_t flags, uint32_t params, V centre,
                 iw::layout::ngl::NativeMeshEntry* cached = nullptr, iw::layout::ngl::NativeMeshCache* cache = nullptr,
                 bool is_hit = false) {
  const bool lods_already_loaded =
      (cached != nullptr) && ((cached->flags & iw::layout::ngl::NativeMeshEntry::kFlagLodsLoaded) != 0u);
  const bool have_lods = (cached != nullptr) && cached->EnsureLods(base);
  if (flags & 0x80) {
    const uint32_t forced = LdW(base, params + 12);
    if (forced == 0) return mesh;
    const uint32_t count = cached ? cached->lod_count : LdW(base, mesh + 20);
    const uint32_t lods = cached ? cached->lod_table : LdW(base, mesh + 24);
    if (cached && cache && is_hit) cache->NoteSwapsAvoided(2u);
    if (have_lods && forced - 1u != count) {
      const uint32_t idx = (forced - 1u > count) ? (count - 1u) : (forced - 1u);
      if (cache && lods_already_loaded) cache->NoteSwapsAvoided(1u);
      const uint32_t pick = cached->lod_mesh[idx];
      return pick ? pick : mesh;
    }
    const uint32_t pick = (forced - 1 > count) ? LdW(base, lods + (count << 3) - 8)
                                                : LdW(base, lods + (forced << 3) - 8);
    return pick ? pick : mesh;
  }
  const V v13 = COD3_SPLAT(centre, 0xFF);
  int32_t k = int32_t(cached ? cached->lod_count : LdW(base, mesh + 20)) - 1;
  if (cached && cache && is_hit) cache->NoteSwapsAvoided(1u);
  const V v12 = COD3_SPLAT(centre, 0xAA), v11 = COD3_SPLAT(centre, 0x55);
  const uint32_t view = LdW(base, kA.scene) + 368;
  const V v10 = LoadV(base, view), v9 = LoadV(base, view + 48);
  fp.enableFlushMode();
  V v0 = Madd(v13, v10, v9);  // R P (x3)
  const V v8 = LoadV(base, view + 16), v7 = LoadV(base, view + 32);
  v0 = Madd(v12, v8, v0);
  v0 = Madd(v11, v7, v0);
  if (k < 0) return mesh;
  fp.disableFlushModeUnconditional();
  const double depth = LoadedSingle(Elem(v0, 2));
  if (have_lods) {
    if (cache && is_hit) cache->NoteSwapsAvoided(1u);  // lod_table pointer read avoided
    for (; k >= 0; --k) {
      fp.disableFlushMode();
      const double d = LoadedSingle(cached->lod_dist_bits[k]);
      if (cache && lods_already_loaded) cache->NoteSwapsAvoided(1u);
      if (!(std::isnan(depth) || std::isnan(d)) && depth > d) {
        const uint32_t pick = cached->lod_mesh[k];
        if (cache && lods_already_loaded) cache->NoteSwapsAvoided(1u);
        return pick ? pick : mesh;
      }
    }
    return mesh;
  }
  const uint32_t lods = cached ? cached->lod_table : LdW(base, mesh + 24);
  for (uint32_t at = lods + (uint32_t(k) << 3) + 4;; at -= 8) {
    fp.disableFlushMode();
    const double d = LdF(base, at);
    if (!(std::isnan(depth) || std::isnan(d)) && depth > d) {
      const uint32_t pick = LdW(base, (uint32_t(k) << 3) + lods);
      return pick ? pick : mesh;
    }
    if (--k < 0) return mesh;
  }
}

// ---------------------------------------------------------------------------
// nglListAddMesh
// ---------------------------------------------------------------------------

enum class Result { kNode };

// Runs 0x8214CD00 natively (without the callback); *node = r3. flush(scene): the scene's pending state flush,
// 0x8212D0E8 (the game's function, still translated: its own item), called where the code calls it.
template <typename Flush>
Result AddMesh(PPCFPSCRRegister& fp, uint8_t* base, uint32_t mesh, uint32_t matrix, uint32_t params,
               uint32_t material, uint32_t* node_out, Flush flush,
               iw::layout::ngl::NativeMeshCache* mesh_cache = nullptr, uint64_t cache_gen = 0) {
  *node_out = 0;
  if (mesh == 0) return Result::kNode;
  iw::layout::ngl::NativeMeshEntry* cached = nullptr;
  bool is_hit = false;
  if (mesh_cache != nullptr && cache_gen != 0u) {
    const uint64_t hits_before = mesh_cache->stats().hits;
    cached = mesh_cache->LookupOrLoad(base, mesh, cache_gen);
    is_hit = (mesh_cache->stats().hits != hits_before);
    if (is_hit) {
      mesh_cache->NoteSwapsAvoided(1u);  // surface_count
    }
  }
  const uint32_t surface_count = cached ? cached->surface_count : LdW(base, mesh + 8);
  if (surface_count == 0) return Result::kNode;
  const uint32_t scene = LdW(base, kA.scene);
  if (*Host(base, scene + 1032) != 0) flush(scene);  // (0x8212D0E8 tests the byte itself first)
  const uint32_t flags = params ? LdW(base, params) : 0;
  fp.disableFlushMode();
  double radius = LoadedSingle(cached ? cached->radius_bits : LdW(base, mesh + 44));
  // The shipped code copies the default scale's bits (mov, no lfs/stfs conversion); BoundsScale's is an stfs.
  uint32_t scale_bits = LdW(base, kA.default_scale);
  if (flags & 2) {
    BoundsScale(fp, base, matrix, params, &scale_bits);
    fp.disableFlushMode();
    matrix = kA.scaled;
    radius = rex::ppc::ScalarSingle::Multiply(radius, LoadedSingle(scale_bits));
  }
  // The bounding sphere's centre: mesh+32 through the matrix (zero shuffle on cache hit).
  const V m0 = LoadV(base, matrix);
  V v0;
  if (cached != nullptr) {
    v0 = simde_mm_loadu_si128(reinterpret_cast<const simde__m128i*>(cached->sphere_vec_ppc));
    if (mesh_cache && is_hit) mesh_cache->NoteSwapsAvoided(5u);  // radius + 4-lane vector byte-swap shuffle
  } else {
    v0 = LoadV(base, mesh + 32);
  }
  V v13 = COD3_SPLAT(v0, 0xFF);
  const V m3 = LoadV(base, matrix + 48);
  const V v12 = COD3_SPLAT(v0, 0xAA), v11 = COD3_SPLAT(v0, 0x55);
  fp.enableFlushMode();
  v0 = Madd(v13, m0, m3);  // R P (x3): the row is the destination
  v13 = LoadV(base, matrix + 16);
  v0 = Madd(v12, v13, v0);
  v13 = LoadV(base, matrix + 32);
  const V centre = Madd(v11, v13, v0);
  // 0x821605F8: flags & 0x40 skips the test.
  if (!(flags & 0x40) && SphereInside(fp, base, centre, radius, LdW(base, kA.scene) + 656) == 0) {
    return Result::kNode;
  }
  const uint32_t lod_count = cached ? cached->lod_count : LdW(base, mesh + 20);
  if (cached && mesh_cache && is_hit) mesh_cache->NoteSwapsAvoided(1u);
  if (lod_count != 0) mesh = PickLod(fp, base, mesh, flags, params, centre, cached, mesh_cache, is_hit);

  const uint32_t node = (LdW(base, kA.top) + 63) & ~63u;
  StW(base, kA.top, node + kNodeBytes);
  StW(base, node + 128, mesh);
  StoreV(base, node + 0, LoadV(base, matrix));
  StoreV(base, node + 16, LoadV(base, matrix + 16));
  StoreV(base, node + 32, LoadV(base, matrix + 32));
  StoreV(base, node + 48, LoadV(base, matrix + 48));
  const uint32_t view = LdW(base, kA.scene) + 432;
  if (flags & 1) {  // the view matrix's rotation, transposed
    const V p176 = LoadV(base, kA.perm + 176), p160 = LoadV(base, kA.perm + 160);
    V a = LoadV(base, view), d = LoadV(base, view + 48), b = LoadV(base, view + 16), c = LoadV(base, view + 32);
    const V hi_ba = simde_mm_unpackhi_epi32(b, a), hi_dc = simde_mm_unpackhi_epi32(d, c);
    a = simde_mm_unpacklo_epi32(b, a);
    b = simde_mm_unpacklo_epi32(d, c);
    StoreV(base, node + 64, Perm(hi_ba, hi_dc, p160));
    StoreV(base, node + 80, Perm(hi_ba, hi_dc, p176));
    StoreV(base, node + 96, Perm(a, b, p160));
    StoreV(base, node + 112, Perm(a, b, p176));
  } else {  // the matrix times the view matrix, transposed (register names as in the generated code)
    V r13 = LoadV(base, matrix), r12 = LoadV(base, matrix + 16);
    V r9 = LoadV(base, matrix + 32), r8 = LoadV(base, matrix + 48);
    V r0 = LoadV(base, kA.perm + 96);
    V r10 = LoadV(base, kA.perm);
    V r11 = LoadV(base, kA.perm - 16);
    r13 = Perm(r13, r11, r0);
    r12 = Perm(r12, r11, r0);
    r11 = Perm(r9, r11, r0);
    r0 = Perm(r8, r10, r0);
    V r6 = COD3_SPLAT(r13, 0xFF), r5 = COD3_SPLAT(r13, 0xAA);
    r10 = LoadV(base, view);
    V r4 = COD3_SPLAT(r13, 0x55);
    r13 = COD3_SPLAT(r13, 0x00);
    fp.enableFlushMode();
    r6 = Mul(r6, r10);
    r9 = LoadV(base, view + 16);
    r8 = LoadV(base, view + 32);
    V r3 = COD3_SPLAT(r12, 0xFF), r2 = COD3_SPLAT(r12, 0xAA), r1 = COD3_SPLAT(r12, 0x55);
    V r7 = LoadV(base, view + 48);
    r12 = COD3_SPLAT(r12, 0x00);
    r3 = Mul(r3, r10);
    const V r30 = COD3_SPLAT(r0, 0x00);
    r6 = Madd(r5, r9, r6);  // S P
    r5 = Madd(r2, r9, r3);  // S P
    r3 = COD3_SPLAT(r11, 0xAA);
    r2 = COD3_SPLAT(r0, 0xAA);
    r6 = Madd(r4, r8, r6);  // S P
    r4 = COD3_SPLAT(r0, 0xFF);
    const V r31 = Madd(r1, r8, r5);  // S P
    r5 = COD3_SPLAT(r11, 0x55);
    r1 = COD3_SPLAT(r0, 0x55);
    r13 = Madd(r13, r7, r6);  // S P
    r6 = COD3_SPLAT(r11, 0xFF);
    r11 = COD3_SPLAT(r11, 0x00);
    r6 = Mul(r6, r10);
    r10 = Mul(r4, r10);
    r0 = Madd(r12, r7, r31);  // S P
    r6 = Madd(r3, r9, r6);  // S P
    r10 = Madd(r2, r9, r10);  // R P
    r12 = simde_mm_unpackhi_epi32(r0, r13);
    r0 = simde_mm_unpacklo_epi32(r0, r13);
    r9 = Madd(r5, r8, r6);  // S P
    r10 = Madd(r1, r8, r10);  // R P
    r11 = Madd(r11, r7, r9);  // S P
    r10 = Madd(r30, r7, r10);  // R P
    r7 = LoadV(base, kA.perm + 160);
    r6 = LoadV(base, kA.perm + 176);
    r13 = simde_mm_unpackhi_epi32(r10, r11);
    r11 = simde_mm_unpacklo_epi32(r10, r11);
    r10 = Perm(r12, r13, r7);
    r13 = Perm(r12, r13, r6);
    r12 = Perm(r0, r11, r7);
    r0 = Perm(r0, r11, r6);
    StoreV(base, node + 64, r10);
    StoreV(base, node + 80, r13);
    StoreV(base, node + 96, r12);
    StoreV(base, node + 112, r0);
  }
  fp.disableFlushMode();
  StW(base, node + 140, scale_bits);  // a raw copy of r1+80 in the shipped code
  // Render parameters: params itself, or a 32-byte copy (of params, or of the default) after the node.
  if (params != 0 && (flags & 0x80000000u)) {
    StW(base, node + 136, params);
  } else {
    const uint32_t from = params ? params : kA.default_params;
    const uint32_t copy = (LdW(base, kA.top) + 15) & ~15u;
    StW(base, kA.top, copy + kParamBytes);
    StW(base, node + 136, copy);
    for (uint32_t k = 0; k < 16; k += 4) StW(base, copy + k, LdW(base, from + k));
    StoreV(base, copy + 16, LoadV(base, from + 16));
  }
  StW(base, node + 132, material ? LdW(base, material) : LdW(base, kA.default_material));
  StW(base, node + 144, 0);
  *node_out = node;
  return Result::kNode;
}

// ---------------------------------------------------------------------------
// The submit, 0x8214C2B8 (the virtual calls are the game's functions)
// ---------------------------------------------------------------------------

template <typename CallVirtual>
void Submit(uint8_t* base, uint32_t caller_r1, uint32_t r3, uint32_t node, CallVirtual call,
            iw::layout::ngl::NativeMeshCache* mesh_cache = nullptr, uint64_t cache_gen = 0) {
  StW(base, caller_r1 + 20, r3);
  const uint32_t mesh = LdW(base, node + 128);
  uint32_t sum = LdW(base, kA.stats + 116);
  iw::layout::ngl::NativeMeshEntry* cached = nullptr;
  bool is_hit = false;
  bool surfaces_already_loaded = false;
  bool have_surfaces = false;
  if (mesh_cache != nullptr && cache_gen != 0u) {
    const uint64_t hits_before = mesh_cache->stats().hits;
    cached = mesh_cache->LookupOrLoad(base, mesh, cache_gen);
    is_hit = (mesh_cache->stats().hits != hits_before);
    if (cached != nullptr) {
      surfaces_already_loaded =
          (cached->flags & iw::layout::ngl::NativeMeshEntry::kFlagSurfacesLoaded) != 0u;
      have_surfaces = cached->EnsureSurfaces(base);
    }
  }
  uint32_t left = cached ? cached->surface_count : LdW(base, mesh + 8);
  if (have_surfaces) {
    if (mesh_cache && is_hit) mesh_cache->NoteSwapsAvoided(2u);  // surface_count + surface_table
    for (uint32_t i = 0; i < left; ++i) {
      const uint32_t surface = cached->surf_guest[i];
      if (mesh_cache && surfaces_already_loaded) mesh_cache->NoteSwapsAvoided(1u);
      if (surface != 0) {
        // surface + 52 (material_ref) stays live: sub_8214C490 writes it post-load.
        const uint32_t p = LdW(base, surface + 52);
        const uint32_t object = LdW(base, p + 4);
        call(LdW(base, LdW(base, object) + 12), object, node, surface, p);
        sum += cached->surf_stat72[i];
        if (mesh_cache && surfaces_already_loaded) mesh_cache->NoteSwapsAvoided(1u);
      }
    }
  } else {
    uint32_t surfaces = (cached ? cached->surface_table : LdW(base, mesh + 12)) + 4;
    do {
      const uint32_t surface = LdW(base, surfaces);
      surfaces += 8;
      if (surface != 0) {
        const uint32_t p = LdW(base, surface + 52);
        const uint32_t object = LdW(base, p + 4);
        call(LdW(base, LdW(base, object) + 12), object, node, surface, p);
        sum += LdW(base, surface + 72);
      }
    } while (--left != 0);
  }
  StW(base, kA.stats + 116, sum);
  const uint32_t stat28 = cached ? cached->stat28 : LdW(base, mesh + 28);
  StW(base, kA.stats + 112, stat28 + LdW(base, kA.stats + 112));
  const uint32_t frame = LdW(base, kA.frame);
  const uint32_t linked = cached ? cached->chunk : LdW(base, mesh + 48);
  if (cached && mesh_cache && is_hit) mesh_cache->NoteSwapsAvoided(2u);  // stat28 + chunk
  StW(base, mesh + 52, frame);
  if (linked != 0) StW(base, linked + 4, LdW(base, kA.frame));
}

}  // namespace cod3_addmesh

#if !defined(COD3_ADDMESH_HOST_TEST)

REX_EXTERN(__imp__sub_8214CD00);  // nglListAddMesh (cod3mp: sub_82164BA8)
REX_EXTERN(__imp__sub_8214C2B8);  // the list submit (cod3mp: sub_82164160)

namespace cod3_addmesh {
namespace {

constexpr int kChecks = 64;
constexpr uint64_t kSpotEvery = 2048;

std::atomic<uint64_t> g_calls{0};  // the check's sampling: by call count (no lock on the per-call path)
std::atomic<bool> g_off{false};
std::atomic<uint64_t> g_native{0}, g_culled{0}, g_guest{0}, g_checked{0}, g_passed{0}, g_submits{0};

// [native1201] 2026-12-07 AM-R3: the render job's counter reset, as an epoch the submit check can test.
// The render job 0x82130980 (cod3mp 0x821439B0) runs on a game job worker (render_job_timing.h: nglListSend
// 0x8213DAA0 queues it) while the main thread submits the next frame. In that job, in this order (decomp
// 82130000.c FUN_82130980; cod3mp 82140000.c FUN_821439b0): 0x82130570 (cod3mp 0x821435A0) adds 1 to the frame
// number (kA.frame), then the job sets both submit counters (kA.stats + 112, + 116) to 0, then calls
// 0x82131408 (cod3mp 0x821492C8; its only caller). The hook on that last call stores (resets << 32 | the frame
// number then). Between the frame's +1 and that store the frame number differs from the stored one, so a submit
// check that reads the same epoch and the same frame number before and after the call, equal to the stored
// frame, had no reset anywhere in its window: x86 keeps the worker's stores and the main thread's loads in
// order, and the fences below keep the compiler from moving the plain guest loads across the epoch loads.
// A check that fails that test is not compared (counted in g_skipped, logged with its frame numbers).
std::atomic<uint64_t> g_reset_epoch{0};  // 0: no reset seen yet (nothing compared before the first)
std::atomic<uint64_t> g_cache_epoch{1};  // bumped every render-job reset and level load (O(1) cache invalidation)
std::atomic<uint64_t> g_skipped{0}, g_submit_compared{0};  // submit checks: not compared / compared
std::atomic<uint64_t> g_mesh_cache_hits{0}, g_mesh_cache_misses{0}, g_mesh_swaps_avoided{0};
constexpr uint64_t kSkipLogs = 32;  // the first skipped checks each get a line; Report() gives the total

iw::layout::ngl::NativeMeshCache& ThreadMeshCache() {
  thread_local std::unique_ptr<iw::layout::ngl::NativeMeshCache> cache;
  if (!cache) cache = std::make_unique<iw::layout::ngl::NativeMeshCache>();
  return *cache;
}

void PublishMeshCacheDelta(const iw::layout::ngl::NativeMeshCache::Stats& before,
                           const iw::layout::ngl::NativeMeshCache::Stats& after) {
  if (after.hits != before.hits) g_mesh_cache_hits.fetch_add(after.hits - before.hits, std::memory_order_relaxed);
  if (after.misses != before.misses)
    g_mesh_cache_misses.fetch_add(after.misses - before.misses, std::memory_order_relaxed);
  if (after.swaps_avoided != before.swaps_avoided)
    g_mesh_swaps_avoided.fetch_add(after.swaps_avoided - before.swaps_avoided, std::memory_order_relaxed);
}

bool Checking() {
  const uint64_t n = g_calls.fetch_add(1, std::memory_order_relaxed);
  return n < uint64_t(kChecks) || n % kSpotEvery == 0 || REXCVAR_GET(cod3_native_addmesh_check_all);
}

// The return addresses the code sets before its calls (lr: profile_timers.cpp and lr-keyed hooks read it).
#if defined(COD3_MP)
constexpr uint32_t kLrFlush = 0x82164BE8u, kLrCallback = 0x82164FD0u, kLrVirtual = 0x821641C8u;
#else
constexpr uint32_t kLrFlush = 0x8214CD40u, kLrCallback = 0x8214D128u, kLrVirtual = 0x8214C320u;
#endif
constexpr uint32_t kAddMeshFrame = 208, kSubmitFrame = 144;  // stwu r1,-208 / -144

// A guest call from inside one of these functions, as the code makes it: r1 lowered by the function's frame with
// the back chain (the caller's r1) stored at the new r1, as stwu does, and lr the code's return address.
void CallFromFrame(PPCContext& ctx, uint8_t* base, uint32_t frame, uint32_t lr, uint32_t fn) {
  const uint32_t caller_r1 = ctx.r1.u32;
  ctx.r1.u64 = caller_r1 - frame;
  StW(base, ctx.r1.u32, caller_r1);
  ctx.lr = lr;
  PPCFunc* f = rex::runtime::ResolveIndirectFunction(fn);
  f(ctx, base);
  ctx.r1.u64 = caller_r1;
}

void Report() {
  REXLOG_INFO("cod3: native nglListAddMesh so far: {} nodes, {} not drawn, {} scene flushes (the game's 0x8212D0E8), "
              "{} compared, {}; {} submits native; submit checks: {} compared, {} not compared (a render job's counter "
              "reset in their window), {} resets seen; mesh layout cache ({}): {} hits, {} misses, {} swaps avoided",
              g_native.load(), g_culled.load(), g_guest.load(), g_checked.load(),
              g_off.load() ? "one differed (native off since)" : "all the same", g_submits.load(),
              g_submit_compared.load(), g_skipped.load(), g_reset_epoch.load() >> 32,
              REXCVAR_GET(cod3_native_mesh_layout) ? "on" : "off", g_mesh_cache_hits.load(), g_mesh_cache_misses.load(),
              g_mesh_swaps_avoided.load());
}
void ReportCommand(std::string_view) { Report(); }


// What AddMesh may write, saved for the check: the allocator top, the node and its parameter copy (from the
// top before the call, rounded up to 64), the static scaled matrix and its flag.
struct Saved {
  uint32_t top;  // (not zero-filled: constructed only on a checked call, then filled by Take)
  uint8_t node_bytes[kNodeBytes + kParamBytes + 64];
  uint8_t scaled[68];
  void Take(uint8_t* base, uint32_t node) {
    top = LdW(base, kA.top);
    std::memcpy(node_bytes, Host(base, node), sizeof(node_bytes));
    std::memcpy(scaled, Host(base, kA.scaled), 64);
    std::memcpy(scaled + 64, Host(base, kA.scaled_flag), 4);
  }
  void Put(uint8_t* base, uint32_t node) const {
    StW(base, kA.top, top);
    std::memcpy(Host(base, node), node_bytes, sizeof(node_bytes));
    std::memcpy(Host(base, kA.scaled), scaled, 64);
    std::memcpy(Host(base, kA.scaled_flag), scaled + 64, 4);
  }
  bool Same(const Saved& o) const {
    return top == o.top && std::memcmp(node_bytes, o.node_bytes, sizeof(node_bytes)) == 0 &&
           std::memcmp(scaled, o.scaled, sizeof(scaled)) == 0;
  }
};

// nglListAddMesh's read set for a capture (a call with a pending scene flush is skipped: the flush reads the
// whole scene). The bytes it writes (allocator top, the node region, the static matrix) are saved as they were.
void CaptureAddMesh(PPCContext& ctx, uint8_t* base) {
  namespace nc = cod3::native_capture;
  const uint32_t mesh = ctx.r3.u32, matrix = ctx.r4.u32, params = ctx.r5.u32, material = ctx.r6.u32;
  const uint32_t scene = LdW(base, kA.scene);
  if (mesh == 0 || *Host(base, scene + 1032) != 0) return;
  nc::Record rec(nc::kAddMesh, ctx, base);
  rec.Add(mesh, 48);
  rec.Add(LdW(base, mesh + 24), std::min<uint32_t>(LdW(base, mesh + 20), 64) * 8);
  for (uint32_t k = 0; k < 64; k += 16) rec.AddBlock(matrix + k);
  if (params) {
    rec.Add(params, 16);
    rec.AddBlock(params + 16);
  }
  if (material) rec.Add(material, 4);
  rec.Add(kA.default_params, 16);
  rec.AddBlock(kA.default_params + 16);
  rec.Add(kA.default_material, 4);
  rec.Add(kA.default_scale, 4);
  for (const int32_t k : {-16, 0, 96, 160, 176}) rec.AddBlock(kA.perm + uint32_t(k));
  for (const uint32_t k : {0u, 32u, 128u}) rec.AddBlock(kA.scale_consts + k);
  for (const int32_t k : {-176, 0, 272}) rec.AddBlock(kA.sphere_consts + uint32_t(k));
  rec.Add(kA.scene, 4);
  rec.Add(scene + 368, 128);
  rec.Add(scene + 656, 96);
  rec.Add(scene + 1032, 1);
  rec.Add(kA.top, 4);
  rec.Add((LdW(base, kA.top) + 63) & ~63u, kNodeBytes + kParamBytes + 64);
  rec.Add(kA.scaled, 64);
  rec.Add(kA.scaled_flag, 4);
}

// The self-test (thread2's review, 4(c)): once per session, at level load (cod3_addmesh_self_test, called by
// the level load after WaitForWorker, when nothing else allocates from the frame arena: the test points the
// arena top and the scene pointer at scratch memory for its cases, then puts them back). Until it has run and
// passed, nglListAddMesh stays translated. the native code and the
// translated body run on a fixed battery of inputs full of NaNs (quiet and signalling, both signs, different
// payloads meeting in one operation), infinities, -0, denormals and the smallest normal, with the flush mode on
// and off at entry, in scratch memory of their own. Every byte either writes, r3 and the flush mode left are
// compared. One log line per run; any difference switches the native code off for the session (logged).
// The game's state the test touches (the arena top, the current scene, the static scaled matrix and its flag,
// the FPU's mode) is put back afterwards.
constexpr int kSelfTestCases = 512;
std::atomic<bool> g_self_tested{false}, g_self_passed{false};

uint32_t SelfTestValue(uint64_t& x, int salt) {
  x ^= x << 13;
  x ^= x >> 7;
  x ^= x << 17;
  const uint32_t r = uint32_t(x >> 11), sign = (r & 1) ? 0x80000000u : 0u, payload = 1u + ((r >> 3) & 0x3FFFFEu);
  switch ((r >> 25) % 12) {
    case 0: return sign | 0x7FC00000u | payload;          // quiet NaN
    case 1: return sign | 0x7F800000u | (payload | 1u);   // signalling NaN (bit 22 clear below)
    case 2: return sign | 0x7F800000u;                    // inf
    case 3: return sign;                                  // +-0
    case 4: return sign | (payload & 0x7FFFFFu);          // denormal
    case 5: return sign | 0x00800000u;                    // smallest normal
    case 6: return sign | 0x7FC00000u | uint32_t(salt);   // a NaN that differs only by the case
    default: return std::bit_cast<uint32_t>(float(int32_t(r % 2001) - 1000) / 37.0f);
  }
}

void SelfTestOnce(PPCContext& ctx, uint8_t* base) {
  if (g_self_tested.load()) return;
  auto* mem = rex::system::kernel_state()->memory();
  const uint32_t s = mem ? mem->SystemHeapAlloc(0x10000) : 0;
  if (!s) {
    REXLOG_WARN("cod3: native nglListAddMesh self-test: no scratch memory; native off");
    g_off.store(true);
    return;
  }
  // The game's state it touches, saved.
  const uint32_t saved_top = LdW(base, kA.top), saved_scene = LdW(base, kA.scene);
  uint8_t saved_scaled[68];
  std::memcpy(saved_scaled, Host(base, kA.scaled), 64);
  std::memcpy(saved_scaled + 64, Host(base, kA.scaled_flag), 4);
  const uint32_t saved_csr = ctx.fpscr.getcsr(), saved_cached = ctx.fpscr.csr;
  const uint32_t scene = s, mesh = s + 0x1000, lods = s + 0x1100, params = s + 0x1300, material = s + 0x1400;
  const uint32_t arena = s + 0x2000, image = 0x3000;
  static const uint32_t kFlags[] = {0, 1, 2, 3, 0x40, 0x41, 0x42, 0x80, 0x81, 0x82, 0x80000000u, 0x80000003u, 0xC3u};
  std::vector<uint8_t> start(image);
  uint8_t out_native[0x400 + 72], out_game[0x400 + 72];
  int differ = 0, first = -1;
  uint64_t x = 0x9E3779B97F4A7C15ull;
  for (int k = 0; k < kSelfTestCases; ++k) {
    // The case's image: scene matrices and planes, mesh, LODs, matrix, params, material.
    for (uint32_t a = 0; a < image; a += 4) StW(base, s + a, SelfTestValue(x, k));
    *Host(base, scene + 1032) = 0;
    StW(base, mesh + 8, 1);
    StW(base, mesh + 12, mesh);  // (the code's prefetch reads *(mesh+12)+4: a valid address)
    StW(base, mesh + 20, uint32_t(k % 4));
    StW(base, mesh + 24, lods);
    for (uint32_t l = 0; l < 4; ++l) StW(base, lods + 8 * l, (l + k) % 3 ? mesh : 0);
    StW(base, params, kFlags[k % 13]);
    StW(base, params + 12, uint32_t(k % 5));
    const uint32_t matrix = s + 0x1200 + 4 * uint32_t((k / 13) % 4);
    std::memcpy(start.data(), Host(base, s), image);
    const bool flush = (k & 1) != 0;
    const uint32_t top = arena + uint32_t(k % 64);
    const uint32_t use_params = (k % 7) ? params : 0, use_material = (k % 5) ? material : 0;
    auto prepare = [&] {
      std::memcpy(Host(base, s), start.data(), image);
      std::memset(Host(base, arena), 0xA5, 0x400);
      StW(base, kA.scene, scene);
      StW(base, kA.top, top);
      std::memcpy(Host(base, kA.scaled), saved_scaled, 64);
      std::memcpy(Host(base, kA.scaled_flag), saved_scaled + 64, 4);
      if (flush) ctx.fpscr.enableFlushModeUnconditional(); else ctx.fpscr.disableFlushModeUnconditional();
    };
    auto take = [&](uint8_t* out, uint32_t r3) {
      std::memcpy(out, Host(base, arena), 0x400);
      std::memcpy(out + 0x400, Host(base, kA.scaled), 64);
      std::memcpy(out + 0x440, Host(base, kA.scaled_flag), 4);
      const uint32_t mask = uint32_t(PPCFPSCRRegister::FlushMask);
      const uint32_t words[2] = {LdW(base, kA.top) ^ r3 << 1,
                                 (ctx.fpscr.getcsr() & mask) | (uint32_t(ctx.fpscr.csr) & mask) << 1};
      std::memcpy(out + 0x444, words, 8);
    };
    prepare();
    uint32_t node = 0;
    AddMesh(ctx.fpscr, base, mesh, matrix, use_params, use_material, &node, [](uint32_t) {});
    take(out_native, node);
    prepare();
    PPCContext g = ctx;
    g.r3.u64 = mesh;
    g.r4.u64 = matrix;
    g.r5.u64 = use_params;
    g.r6.u64 = use_material;
    g.r7.u64 = 0;
    __imp__sub_8214CD00(g, base);
    ctx.fpscr.csr = g.fpscr.csr;
    take(out_game, g.r3.u32);
    if (std::memcmp(out_native, out_game, sizeof(out_native)) != 0) {
      if (first < 0) first = k;
      ++differ;
    }
  }
  // Put the game's state back.
  StW(base, kA.top, saved_top);
  StW(base, kA.scene, saved_scene);
  std::memcpy(Host(base, kA.scaled), saved_scaled, 64);
  std::memcpy(Host(base, kA.scaled_flag), saved_scaled + 64, 4);
  ctx.fpscr.csr = saved_cached;
  ctx.fpscr.setcsr(saved_csr);
  mem->SystemHeapFree(s);
  if (differ) {
    g_off.store(true);
    REXLOG_ERROR("cod3: native nglListAddMesh self-test: {} cases, {} differences (first: case {}); native off",
                 kSelfTestCases, differ, first);
  } else {
    REXLOG_INFO("cod3: native nglListAddMesh self-test: {} cases, 0 differences", kSelfTestCases);
    g_self_passed.store(true);
  }
  g_self_tested.store(true);
}

}  // namespace
}  // namespace cod3_addmesh

// [native1201] 2026-12-01 the self-test's entry, for the level load (after WaitForWorker; game thread).
extern "C" void cod3_addmesh_self_test(PPCContext& ctx, uint8_t* base) {
  cod3_addmesh::g_cache_epoch.fetch_add(1, std::memory_order_release);  // new level starts with clean mesh cache
  if (REXCVAR_GET(cod3_native_addmesh)) cod3_addmesh::SelfTestOnce(ctx, base);
}

REXCVAR_DEFINE_COMMAND_ARGS(cod3_native_addmesh_report, cod3_addmesh::ReportCommand, "cod3/Performance",
                            "cod3_native_addmesh_report: native nglListAddMesh / submit counts, to the log");

// [native1201] 2026-12-01 nglListAddMesh (proposal: thread2's lists).
REX_HOOK_RAW(sub_8214CD00) {
  using namespace cod3_addmesh;
  const uint32_t mesh = ctx.r3.u32, matrix = ctx.r4.u32, params = ctx.r5.u32, material = ctx.r6.u32;
  const uint32_t callback = ctx.r7.u32;
  if (!REXCVAR_GET(cod3_native_addmesh) || g_off.load(std::memory_order_relaxed)) {
    __imp__sub_8214CD00(ctx, base);
    return;
  }
  if (cod3::native_capture::Want(cod3::native_capture::kAddMesh)) CaptureAddMesh(ctx, base);
  // Translated until the self-test has run (at level load, cod3_addmesh_self_test) and passed.
  if (!g_self_passed.load(std::memory_order_relaxed) || g_off.load(std::memory_order_relaxed)) {
    __imp__sub_8214CD00(ctx, base);
    return;
  }
  const bool check = Checking();
  static thread_local Saved before, native, game;  // used only on a checked call
  const uint32_t region = (LdW(base, kA.top) + 63) & ~63u;  // where the node goes
  if (check) before.Take(base, region);
  uint32_t node = 0;
  const bool use_cache = REXCVAR_GET(cod3_native_mesh_layout);
  iw::layout::ngl::NativeMeshCache* cache = use_cache ? &ThreadMeshCache() : nullptr;
  const auto cache_before = cache ? cache->stats() : iw::layout::ngl::NativeMeshCache::Stats{};
  const uint64_t cache_gen = use_cache ? g_cache_epoch.load(std::memory_order_acquire) : 0u;
  AddMesh(
      ctx.fpscr, base, mesh, matrix, params, material, &node,
      [&](uint32_t scene) {
        // 0x8212D0E8 [0x82146150], the scene's pending flush, in AddMesh's frame as the code calls it.
        ctx.r3.u64 = scene;
        CallFromFrame(ctx, base, kAddMeshFrame, kLrFlush, kFlushFunction);
        g_guest.fetch_add(1, std::memory_order_relaxed);
      },
      cache, cache_gen);
  if (cache) PublishMeshCacheDelta(cache_before, cache->stats());
  if (check) {
    native.Take(base, region);
    before.Put(base, region);
    ctx.r7.u64 = 0;  // the callback runs once, below
    __imp__sub_8214CD00(ctx, base);
    game.Take(base, region);
    g_checked.fetch_add(1, std::memory_order_relaxed);
    if (!game.Same(native) || ctx.r3.u32 != node) {
      g_off.store(true, std::memory_order_relaxed);
      REXLOG_ERROR("cod3: native nglListAddMesh differs from the game's code (mesh {:#x}, node {:#x}/{:#x}); "
                   "the game's code runs it from now on",
                   mesh, node, ctx.r3.u32);
    } else if (g_passed.fetch_add(1, std::memory_order_relaxed) + 1 == uint64_t(kChecks)) {
      REXLOG_INFO("cod3: native nglListAddMesh: {} calls the same as the game's code", kChecks);
    }
    node = ctx.r3.u32;
  }
  if (node == 0) {
    g_culled.fetch_add(1, std::memory_order_relaxed);
  } else {
    g_native.fetch_add(1, std::memory_order_relaxed);
    if (callback != 0) {
      ctx.r3.u64 = node;
      CallFromFrame(ctx, base, kAddMeshFrame, kLrCallback, callback);
    }
  }
  ctx.r3.u64 = node;
}

// [native1201] 2026-12-01 the list submit (proposal: thread2's lists).
REX_HOOK_RAW(sub_8214C2B8) {
  using namespace cod3_addmesh;
  const uint32_t node = ctx.r4.u32;
  if (!REXCVAR_GET(cod3_native_addmesh) || g_off.load(std::memory_order_relaxed) ||
      LdW(base, LdW(base, node + 128) + 8) == 0) {  // no surfaces: the code's loop would wrap; its own path
    __imp__sub_8214C2B8(ctx, base);
    return;
  }
  const uint32_t caller_r1 = ctx.r1.u32, r3 = ctx.r3.u32;
  if (Checking()) {
    // The virtual calls run once, in the game's code; the bookkeeping is recomputed from the same surfaces.
    // [native1201] 2026-12-07 AM-R3 (replaces AM-R2, which accepted the delta or 0 as well): the counters are
    // compared only when no render job reset fell in this call's window (g_reset_epoch above), and then only
    // start + delta passes. Revision 1 compared every call and switched native off at random (15 of 46 land SP
    // runs) when a reset came during one.
    const uint32_t mesh = LdW(base, node + 128);
    const uint64_t epoch0 = g_reset_epoch.load(std::memory_order_acquire);
    std::atomic_thread_fence(std::memory_order_seq_cst);
    const uint32_t frame0 = LdW(base, kA.frame);
    const uint32_t sum0 = LdW(base, kA.stats + 116), meshes0 = LdW(base, kA.stats + 112);
    __imp__sub_8214C2B8(ctx, base);
    const uint32_t sum_now = LdW(base, kA.stats + 116), meshes_now = LdW(base, kA.stats + 112);
    std::atomic_thread_fence(std::memory_order_seq_cst);
    const uint32_t frame1 = LdW(base, kA.frame);
    std::atomic_thread_fence(std::memory_order_seq_cst);
    const uint64_t epoch1 = g_reset_epoch.load(std::memory_order_acquire);
    const uint32_t reset_frame = uint32_t(epoch0);
    if ((epoch0 >> 32) == 0 || epoch0 != epoch1 || frame0 != frame1 || frame0 != reset_frame) {
      const uint64_t n = g_skipped.fetch_add(1, std::memory_order_relaxed);
      if (n < kSkipLogs)
        REXLOG_INFO("cod3: native list submit check {} not compared: frame {}..{}, last reset at frame {} "
                    "(resets {}..{})", n + 1, frame0, frame1, reset_frame, epoch0 >> 32, epoch1 >> 32);
      return;
    }
    uint32_t added = 0;
    uint32_t at = LdW(base, mesh + 12) + 4;
    for (uint32_t left = LdW(base, mesh + 8); left != 0; --left, at += 8)
      if (const uint32_t s = LdW(base, at)) added += LdW(base, s + 72);
    const uint32_t mesh_count = LdW(base, mesh + 28);
    const uint32_t stamped = LdW(base, mesh + 52), saved_r3 = LdW(base, caller_r1 + 20);
    const bool same = sum_now == sum0 + added && meshes_now == meshes0 + mesh_count && stamped == frame0 &&
                      saved_r3 == r3;
    g_checked.fetch_add(1, std::memory_order_relaxed);
    g_submit_compared.fetch_add(1, std::memory_order_relaxed);
    if (!same) {
      g_off.store(true, std::memory_order_relaxed);
      REXLOG_ERROR("cod3: native list submit's bookkeeping differs from the game's code; native off (+116 {} from "
                   "{} + {}; +112 {} from {} + {}; frame stamp {}, frame {}; r3 word {:08X} for {:08X})",
                   sum_now, sum0, added, meshes_now, meshes0, mesh_count, stamped, frame0, saved_r3, r3);
    }
    return;
  }
  const bool use_cache = REXCVAR_GET(cod3_native_mesh_layout);
  iw::layout::ngl::NativeMeshCache* cache = use_cache ? &ThreadMeshCache() : nullptr;
  const auto cache_before = cache ? cache->stats() : iw::layout::ngl::NativeMeshCache::Stats{};
  const uint64_t cache_gen = use_cache ? g_cache_epoch.load(std::memory_order_acquire) : 0u;
  Submit(
      base, caller_r1, r3, node,
      [&](uint32_t fn, uint32_t object, uint32_t n, uint32_t surface, uint32_t p) {
        ctx.r3.u64 = object;
        ctx.r4.u64 = n;
        ctx.r5.u64 = surface;
        ctx.r6.u64 = p;
        CallFromFrame(ctx, base, kSubmitFrame, kLrVirtual, fn);
      },
      cache, cache_gen);
  if (cache) PublishMeshCacheDelta(cache_before, cache->stats());
  ctx.r3.u64 = node;  // (r3 as the code leaves it: its last mr r3,r27)
  g_submits.fetch_add(1, std::memory_order_relaxed);
}

// [native1201] 2026-12-07 AM-R3: the render job's last call after it resets the submit counters (see
// g_reset_epoch). Its only caller is the render job, on the job worker; the stores before it are its resets.
#if defined(COD3_MP)
REX_EXTERN(__imp__sub_821492C8);
REX_HOOK_RAW(sub_821492C8) {
  __imp__sub_821492C8(ctx, base);
#else
REX_EXTERN(__imp__sub_82131408);
REX_HOOK_RAW(sub_82131408) {
  __imp__sub_82131408(ctx, base);
#endif
  using namespace cod3_addmesh;
  // After the call: its own stores don't touch the counters, and the resets came before it in the same thread.
  const uint64_t resets = (g_reset_epoch.load(std::memory_order_relaxed) >> 32) + 1;
  std::atomic_thread_fence(std::memory_order_seq_cst);
  g_reset_epoch.store(resets << 32 | LdW(base, kA.frame), std::memory_order_release);
  g_cache_epoch.fetch_add(1, std::memory_order_release);
  // [native1201] 2026-12-07 AM-R4: the totals once a minute by the real clock (log only), so a run's log has the
  // submit checks' compared / not compared counts. cod3_native_addmesh_report from autoexec never reaches the cvar
  // commands (no report line in any R2/R3 run). One clock read a render job; only the job worker comes here.
  static std::chrono::steady_clock::time_point next_report{};
  const auto now = std::chrono::steady_clock::now();
  if (next_report.time_since_epoch().count() == 0) {
    next_report = now + std::chrono::seconds(60);
  } else if (now >= next_report) {
    next_report = now + std::chrono::seconds(60);
    Report();
  }
}

#endif  // !COD3_ADDMESH_HOST_TEST

#else  // not x86-64: no hook is defined, so the game's own nglListAddMesh and submit run (the translated code)
}  // namespace cod3_addmesh
#if !defined(COD3_ADDMESH_HOST_TEST)
// The level load calls the self-test on every target; with nothing native there is nothing to test.
extern "C" void cod3_addmesh_self_test(PPCContext&, uint8_t*) {}
#endif
#endif  // COD3_ADDMESH_NATIVE
