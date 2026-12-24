// cod3 - [native1201] 2026-12-01 the grass cull of every view as native code (F-hotspots item 1, group 1).
//
// Each view, the grass sort driver (0x823F2DB0 [cod3mp 0x8240C840]) calls the cull, sub_823F26A8 [sub_8240C138]
// with r3 the grass manager. In the cod3mp 4-player profile the cull, grassmanager::FrustumCullGPatch 0x823F10A8
// [0x8240AB38] and the box test 0x820FA740 [0x8210C668] are 1.3% + 2.5% + 1.1% of the main thread
// (native1201/F-hotspots/PLAN.md). This file does what the three do, with the small helpers they call:
//
//   cull(manager)
//     list = manager+424 {pointer, capacity, count}: the blocks this view keeps; count = 0.
//       (capacity < 0, a list that doesn't own its buffer, goes to the game's code: it reallocates first.)
//     camera position: 16 bytes at (camera + 624) & ~15, camera = *0x8290E9A4, else *0x8290E9AC, else the constant
//       0x82065230 (0x823F1ED8). Frustum (0x820FA7E8): the 6 planes at camera+656, negated, and for each plane the
//       box corner to test first (0 or 1 per axis, from the plane's signs) and the opposite corner.
//     slots: the table 0x82A1DAA0 (2048 x 16 bytes), handed out in order up to limit = min(2048, *0x825CC590);
//       heap: 0x82A25AA0 (2048 x {float distance, slot}), a max-heap on distance, its count 0x82A2AD80 = 0.
//     for each cell (manager+64, manager+72 of them, 8 bytes) and each of its blocks (16 bytes) with +8 and +12 set:
//       block origin = cell origin + (index / width, index % width) x cell size; a sphere test of the block's centre
//       against the camera (VMX128: vsubfp and vmsum3fp128, flush-to-zero on), then its box against the frustum
//       (0x820FA620: 1 outside, 0 inside, 2 crossing). Inside: every patch to FrustumCullGPatch. Crossing: the
//       patches sorted into the block's 4 quarters (25 a quarter), each quarter's box tested, its patches to
//       FrustumCullGPatch with the quarter's result.
//       A block that kept a patch is pushed on the list ({cell, block}, 0x820C88C0; it grows through tlMemAlloc).
//   FrustumCullGPatch(patch): the patch centre's distance d to the camera (VMX128 again, then sqrt); crossing: the
//     patch's box against the frustum (0x820FA740); the density from d (the near band 0x826A2510 when *0x825A2158
//     == 2; 1/d^2 past *0x825CC594; linear to the factor *0x825CC598 before it), capped at 0x82064200, dropped below
//     0x82062C54 or 0x8207C614. Kept: a new slot while the heap has room (0x823EEDF0 pushes it), else it replaces
//     the heap's farthest when nearer (its slot reused, then 0x823EEE70 sifts it down). Slot: {patch, density,
//     d, u16 manager+432 (the list's count: the block's index in it), u8 0}.
//
// What it writes in guest memory: the list (count, entries; a push past the capacity calls the game's 0x820C88C0,
// so the allocator sees the same calls), the slots it hands out, the heap and its count. Nothing of the ngl scene
// lists: the sort driver makes the render nodes from the slots afterwards (ngl_side.cpp reads those, and the heap
// count as kGrassKept, untouched in layout and order). No frame allocator, no clock: the cull reads the camera,
// the level's grass and its settings only, so its result is the same at every frame rate.
//
// How: two steps. Plan() reads guest memory only and works the whole call out natively: the heap and the slots
// in native arrays, the pushes in a list. Apply() then writes them. Anything Plan() can't follow exactly (a list
// capacity below 0, no camera, a corner index other than 0 or 1, a quarter index outside the 4 x 25 the game's
// frame holds, a slot outside the table) goes to the game's code with nothing written.
//
// Exactness: the floating point is the generated code's, operation for operation: rex::ppc::ScalarSingle for every
// single-precision instruction (one rounding), fcfid as double(int64), fctiwz with its NaN and
// overflow rules, divw with its 0 and INT_MIN/-1 rule; the VMX128 parts with the same simde operations
// (VmxFloat::Subtract, XenonDotProduct::Dot3) on the same lanes, with the FPU's flush mode switched on for them
// and off around them exactly as the generated code does (ctx.fpscr), so denormals go the same way. The lane the
// guest leaves as stack garbage takes no part in it (its product is never summed); it is 0 here.
//
// The first calls (kChecks) are checked: Plan() runs, the game's code runs, and every byte of the slot table, the
// heap, its count and the list's entries and count is compared with what Apply() would write (the slot table
// and heap are saved before, so bytes the plan doesn't touch must be unchanged too). A difference keeps the
// game's result and switches the native cull off for the session. After kChecks equal calls one call in
// kSpotEvery is still compared (every call with cod3_native_grass_check_all, for tests). cod3_native_grass (on)
// switches it off at any time; cod3_native_grass_report writes the counts to the log.
//
// Both programs: the same instructions in cod3mp (generated code compared, addresses masked: only the constants'
// and globals' addresses differ, and the error print 0x823F135C -> nullsub, empty, is left out there). cod3mp's
// cull is hooked by ultrawide.cpp (cod3mp_split_grass scales two distances around the call), so there this file
// only exports cod3_grass_cull(), which ultrawide.cpp calls where it called the translated body (handoff patch).

#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

#if !defined(COD3_GRASS_HOST_TEST)
#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/system/kernel_state.h>

#include "game/native_capture.h"  // real-call captures for the off-line replay
#include "game/console_budgets.h"  // [native1201] C14: the steady Long collector
#endif
#include <rex/platform.h>
#include <rex/ppc.h>
#include <rex/ppc/func.h>

#include "x360_native/guest_mem.h"
#include "x360_native/layout/native_grass_cache.h"

// No contraction into fma anywhere: the generated code's separate roundings are the result.
#if defined(__clang__)
#pragma clang fp contract(off)
#pragma STDC FP_CONTRACT OFF
#endif

#if !defined(COD3_GRASS_HOST_TEST)
REXCVAR_DEFINE_BOOL(cod3_native_grass, true, "cod3/Performance",
                    "The grass cull of every view (which patches are drawn, and how dense) runs as native code "
                    "with the same arithmetic as the game's (its first calls are checked against the game's "
                    "code; off: the translated Xbox 360 code)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_native_grass_check_all, false, "cod3/Performance",
                    "Testing: every grass cull runs both ways and every byte it writes is compared with the "
                    "game's code (slower)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_native_grass_layout, true, "cod3/Performance",
                    "Whole-screen: cache immutable CoD3 grass block headers and patch arrays in host byte order "
                    "per level generation so per-view culls skip repeated big-endian swaps (shared across all "
                    "1-4 split-screen views; off: read big-endian guest words each cull)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
#endif

#if defined(COD3_GRASS_HOST_TEST)
namespace cod3::budgets {  // (the host tests have no Long collector)
inline bool CollectingLongGrass() { return false; }
inline bool KeepLongGrassPatch(uint32_t, float, float, uint16_t) { return false; }
inline size_t LongGrassCount() { return 0; }
inline bool LongGrassEntry(size_t, uint32_t*, float*, float*, uint16_t*) { return false; }
}  // namespace cod3::budgets
#endif

namespace cod3_grass {

// ---------------------------------------------------------------------------
// The two programs' addresses (generated code: cod3_recomp.72.cpp sub_823F26A8, .12.cpp FrustumCullGPatch,
// .5.cpp sub_820FA740, .28.cpp sub_820FA620, .58.cpp sub_820FA7E8 / sub_820C88C0, .36.cpp sub_823F1ED8,
// .30.cpp sub_823EEDF0, .5.cpp sub_823EEE70; cod3mp: their twins)
// ---------------------------------------------------------------------------

struct Addresses {
  uint32_t camera, camera_2, camera_default;  // the camera pointers 0x823F1ED8 tries, and its constant vector
  uint32_t limit;                             // u32: patches kept (console_budgets.cpp kGrassBudget)
  uint32_t full_density;                      // float: distance where density reaches the factor (also squared)
  uint32_t density_factor;                    // float
  uint32_t block_pad;                         // float: added to a block's radius (ultrawide.cpp kGrassDistance)
  uint32_t half;                              // float 0.5 (centres)
  uint32_t slots, heap, heap_count;           // the kept patches: 2048 x 16 bytes, 2048 x 8 bytes, u32
  uint32_t outside;                           // float: plane distance above which a box is outside
  uint32_t corner_pos, corner_neg;            // doubles: the corner index for a plane coefficient >= 0 / < 0
  uint32_t density_cap, density_floor;        // floats
  uint32_t near_mode, near_distance;          // u32 (== 2: the near band), float
  uint32_t near_end, near_scale, density_min; // floats
  uint32_t push;                              // 0x820C88C0: the list's push (grows the buffer)
};

#if defined(COD3_MP)
constexpr Addresses kA{0x82A8C12Cu, 0x82A8C134u, 0x82063DD0u, 0x825D5414u, 0x825D5418u, 0x825D541Cu, 0x825D5440u,
                       0x82062C94u, 0x82BAF920u, 0x82BB7920u, 0x82BCCAB0u, 0x82001574u, 0x82085410u, 0x82085408u,
                       0x8206178Cu, 0x820641A0u, 0x825B24E0u, 0x82683098u, 0x820854ACu, 0x8208556Cu, 0x820852B4u,
                       0x820D8998u};
#else
constexpr Addresses kA{0x8290E9A4u, 0x8290E9ACu, 0x82065230u, 0x825CC590u, 0x825CC594u, 0x825CC598u, 0x825CC59Cu,
                       0x82062720u, 0x82A1DAA0u, 0x82A25AA0u, 0x82A2AD80u, 0x820014D4u, 0x8207C8D8u, 0x8207C9F8u,
                       0x82064200u, 0x82062C54u, 0x825A2158u, 0x826A2510u, 0x8207C7E4u, 0x8207C8D0u, 0x8207C614u,
                       0x820C88C0u};
#endif

constexpr uint32_t kTableSize = 2048;   // slots and heap entries (the cull caps the limit there)
constexpr uint32_t kSlotBytes = 16;
constexpr int kQuarterSlots = 25;       // patches a quarter holds in the cull's frame (r1+560, 4 x 25 words)
constexpr uint32_t kCullFrame = 1152;   // the cull's frame: a push through the game's code goes below it

// Manager fields.
constexpr uint32_t kList = 424, kCells = 64, kCellCount = 72, kGrid = 76;
constexpr uint32_t kPatchOffset = 404, kQuarterSize = 408, kPatchesPerSide = 412, kMinHalfHeight = 416;

// ---------------------------------------------------------------------------
// Guest memory, the way the generated code reaches it (REX_LOAD / REX_STORE)
// ---------------------------------------------------------------------------

// Delegate host offset + big-endian boundary helpers to shared iw::gm (zero duplicate bswap / 0xE0000000 offset).
inline uint8_t* Host(uint8_t* base, uint32_t addr) { return iw::gm::Host(base, addr); }
inline uint32_t LdW(uint8_t* base, uint32_t a) { return iw::gm::LdU32(base, a); }
inline int32_t LdS(uint8_t* base, uint32_t a) { return int32_t(iw::gm::LdU32(base, a)); }
inline uint64_t LdD(uint8_t* base, uint32_t a) { return iw::gm::LdU64(base, a); }
inline void StW(uint8_t* base, uint32_t a, uint32_t v) { iw::gm::StU32(base, a, v); }
inline void StH(uint8_t* base, uint32_t a, uint16_t v) { iw::gm::StU16(base, a, v); }

// Single and double values as the generated code holds them (an FPR is a double).
inline float BitsF(uint32_t b) {
  float f;
  std::memcpy(&f, &b, 4);
  return f;
}
// stfs: frsp's rounding of the register. Through a volatile, because the compiler folds float(double(f)) to f,
// which would keep a signalling NaN that the guest's lfs/stfs round trip quiets.
inline uint32_t FBits(double x) {
  volatile double held = x;
  const float f = float(held);
  uint32_t b;
  std::memcpy(&b, &f, 4);
  return b;
}
inline double LdF(uint8_t* base, uint32_t a) { return double(BitsF(LdW(base, a))); }  // lfs
inline double Rs(double x) { return double(float(x)); }                                  // frsp
// fmuls, fadds, fsubs and fmadds: the calls the generated code makes, one rounding to single and the console's NaN,
// with the operands in the instructions' order.
using Console = rex::ppc::ScalarSingle;
#if defined(__x86_64__) || defined(_M_X64)
#define COD3_GRASS_NATIVE 1  // elsewhere the plan compiles, but cod3_grass_cull never runs it: the game's cull runs
#endif

inline double Cfid(int32_t v) { return double(int64_t(v)); }                             // extsw + fcfid
inline bool Lt(double a, double b) { return !(std::isnan(a) || std::isnan(b)) && a < b; }  // fcmpu lt
inline bool Gt(double a, double b) { return !(std::isnan(a) || std::isnan(b)) && a > b; }  // fcmpu gt
inline int32_t Divw(int32_t n, int32_t d) { return (d && !(n == INT32_MIN && d == -1)) ? n / d : 0; }
inline int32_t Fctiwz(double x) {
  return std::isnan(x) ? int32_t(0x80000000u)
                       : (x >= double(INT_MAX)) ? INT_MAX : simde_mm_cvttsd_si32(simde_mm_load_sd(&x));
}

// The squared length of a - b over the first three elements, as the generated code does it: both loaded with
// lvx128 (element 0 in lane 3), vsubfp and vmsum3fp128 with the flush mode on, the result
// read back with lfs (all four lanes hold it). The fourth element takes no part.
inline double DistanceSquared(PPCFPSCRRegister& fp, const float a[4], const float b[4]) {
  const simde__m128 va = simde_mm_set_ps(a[0], a[1], a[2], a[3]);
  const simde__m128 vb = simde_mm_set_ps(b[0], b[1], b[2], b[3]);
  fp.enableFlushModeUnconditional();
  const simde__m128 d = rex::ppc::VmxFloat::Subtract(va, vb);
  const simde__m128 s = rex::ppc::XenonDotProduct::Dot3(d, d);
  fp.disableFlushModeUnconditional();
  return double(simde_mm_cvtss_f32(s));
}

// ---------------------------------------------------------------------------
// The plan: one call of the cull, worked out natively
// ---------------------------------------------------------------------------

enum Why : int { kOk = 0, kOff, kListOwned, kNoCamera, kCorner, kQuarter, kSlot, kWhyCount };
constexpr const char* kWhyName[kWhyCount] = {"native", "off", "list", "camera", "corner", "quarter", "slot"};

struct Frustum {
  int32_t first[6][3];   // r1+320+0: the corner tested first (0 or 1 per axis)
  int32_t second[6][3];  // r1+320+72: the other corner (1 - first)
  uint32_t plane[6][4];  // r1+320+144: -nx, -ny, -nz, -d (single bits)
};

struct Slot {
  uint32_t patch, density, distance;
  uint16_t tag;
};

struct Plan {
  uint8_t* base = nullptr;
  PPCFPSCRRegister* fp = nullptr;
  uint32_t manager = 0, list = 0, grid = 0;
  float camera[4] = {};
  Frustum frustum{};
  double outside = 0;
  uint32_t limit = 0, cursor = 0, end = 0;
  uint32_t heap_key[kTableSize] = {}, heap_slot[kTableSize] = {};
  uint32_t heap_count = 0;
  Slot slot[kTableSize] = {};
  bool written[kTableSize] = {};
  uint16_t written_list[kTableSize] = {};
  uint32_t written_count = 0;
  std::vector<uint64_t> pushes;  // {cell, block}, in order
  bool long_grass = false;  // [native1201] C14: a steady Long view (console_budgets.cpp collects its patches)
  struct LongPatch {
    uint32_t patch;
    float density, distance;
    uint16_t cell;
  };
  // C14 / thread2 1201b B1: a Long view's patches, held until the native result commits (a plan that stops for
  // the game's code hands nothing on: the game's cull then collects them itself).
  std::vector<LongPatch> long_kept;
  iw::layout::ngl::NativeGrassCache* grass_cache = nullptr;
  uint64_t cache_gen = 0;
  Why why = kOk;

  void Reset() {
    for (uint32_t k = 0; k < written_count; ++k) written[written_list[k]] = false;
    written_count = 0;
    heap_count = 0;
    pushes.clear();
    long_kept.clear();
    why = kOk;
  }
};

// 0x820FA620: a box {x0, y0, z0, x1, y1, z1} against the 6 planes: 1 outside one, else 2 if the far corner
// is outside one (crossing), else 0.
int BoxAgainstFrustum(const Plan& p, const double box[6]) {
  int result = 0;
  for (int i = 0; i < 6; ++i) {
    const int32_t* c = p.frustum.first[i];
    const uint32_t* pl = p.frustum.plane[i];
    const double nx = BitsF(pl[0]), ny = BitsF(pl[1]), nz = BitsF(pl[2]), d = BitsF(pl[3]);
    double t = Console::Multiply(box[c[0] * 3 + 0], nx);
    t = Console::MultiplyAdd(box[c[2] * 3 + 2], nz, t);
    t = Console::MultiplyAdd(box[c[1] * 3 + 1], ny, t);
    t = Console::Subtract(t, d);
    if (Gt(t, p.outside)) return 1;
    const int32_t* e = p.frustum.second[i];
    t = Console::Multiply(box[e[0] * 3 + 0], nx);
    t = Console::MultiplyAdd(box[e[2] * 3 + 2], nz, t);
    t = Console::MultiplyAdd(box[e[1] * 3 + 1], ny, t);
    t = Console::Subtract(t, d);
    if (Gt(t, p.outside)) result = 2;
  }
  return result;
}

// 0x820FA740: 1 when the box is outside one of the planes (its products in another order than 0x820FA620's).
bool BoxOutside(const Plan& p, const double box[6]) {
  for (int i = 0; i < 6; ++i) {
    const int32_t* c = p.frustum.first[i];
    const uint32_t* pl = p.frustum.plane[i];
    const double nx = BitsF(pl[0]), ny = BitsF(pl[1]), nz = BitsF(pl[2]), d = BitsF(pl[3]);
    double t = Console::Multiply(box[c[1] * 3 + 1], ny);
    t = Console::MultiplyAdd(box[c[0] * 3 + 0], nx, t);
    t = Console::MultiplyAdd(box[c[2] * 3 + 2], nz, t);
    t = Console::Subtract(t, d);
    if (Gt(t, p.outside)) return true;
  }
  return false;
}

// A slot write (all five fields, as FrustumCullGPatch writes them); false: not a slot of the table.
bool WriteSlot(Plan& p, uint32_t addr, uint32_t patch, double density, double distance) {
  const uint32_t off = addr - kA.slots;
  if (off >= kTableSize * kSlotBytes || (off % kSlotBytes) != 0) return false;
  const uint32_t k = off / kSlotBytes;
  // +12: manager+432, which is the list's count (list = manager+424): the index this block gets in the list
  // when it is pushed after its patches. Natively that is the pushes so far.
  p.slot[k] = Slot{patch, FBits(density), FBits(distance), uint16_t(p.pushes.size())};
  if (!p.written[k]) {
    p.written[k] = true;
    p.written_list[p.written_count++] = uint16_t(k);
  }
  return true;
}

// 0x823EEDF0: push {distance, slot} on the max-heap.
void HeapPush(Plan& p, uint32_t slot, double distance) {
  uint32_t i = p.heap_count;
  if (i >= kTableSize) return;
  p.heap_count = i + 1;
  while (i != 0) {
    const uint32_t parent = (i - 1) >> 1;
    if (!Lt(double(BitsF(p.heap_key[parent])), distance)) break;
    p.heap_key[i] = p.heap_key[parent];
    p.heap_slot[i] = p.heap_slot[parent];
    i = parent;
  }
  p.heap_key[i] = FBits(distance);
  p.heap_slot[i] = slot;
}

// 0x823EEE70: sift entry i down.
void HeapSiftDown(Plan& p, uint32_t i) {
  const uint32_t n = p.heap_count;
  if (i >= n) return;
  for (;;) {
    const uint32_t left = (i << 1) | 1, right = left + 1;
    uint32_t largest = i;
    if (left < n && Gt(double(BitsF(p.heap_key[left])), double(BitsF(p.heap_key[i])))) largest = left;
    if (right < n && Gt(double(BitsF(p.heap_key[right])), double(BitsF(p.heap_key[largest])))) largest = right;
    if (largest == i) return;
    std::swap(p.heap_key[i], p.heap_key[largest]);
    std::swap(p.heap_slot[i], p.heap_slot[largest]);
    i = largest;
    if (!(largest < n)) return;
  }
}

// grassmanager::FrustumCullGPatch, 0x823F10A8: one patch. *kept is set when it is kept (or would be but for
// the heap). block_x, block_y: the block's origin (f2, f3); far2: f1 (full_density^2 x factor); test: r10.
void CullPatch(Plan& p, uint32_t patch, double far2, double block_x, double block_y, int test, bool* kept,
               const iw::layout::ngl::NativeGrassPatch* cached_patch = nullptr, bool count_avoided = false) {
  uint8_t* base = p.base;
  PPCFPSCRRegister& fp = *p.fp;
  fp.disableFlushMode();
  double size = LdF(base, p.grid + 12);
  int32_t index;
  double z0, z1;
  if (cached_patch != nullptr) {
    index = cached_patch->index;
    z0 = double(BitsF(cached_patch->z0_bits));
    z1 = double(BitsF(cached_patch->z1_bits));
    if (count_avoided) p.grass_cache->NoteSwapsAvoided(3u);
  } else {
    index = LdS(base, patch + 0);
    z0 = LdF(base, patch + 4);
    z1 = LdF(base, patch + 8);
  }
  const int32_t per_side = LdS(base, p.manager + kPatchesPerSide);
  const double z_sum = Console::Add(z0, z1);
  const int32_t row = Divw(index, per_side);
  const double offset = LdF(base, p.manager + kPatchOffset);
  const double z_mid = Console::Multiply(z_sum, LdF(base, kA.half));
  const int32_t col = int32_t(uint32_t(index) - uint32_t(per_side) * uint32_t(row));
  const double fr = Rs(Cfid(row)), fc = Rs(Cfid(col));
  const double y = Console::MultiplyAdd(fr, size, block_y);
  const double x = Console::MultiplyAdd(fc, size, block_x);
  const float centre[4] = {float(Console::Add(offset, x)), float(Console::Add(offset, y)), float(z_mid), 0.0f};
  const double d2 = DistanceSquared(fp, p.camera, centre);
  const double distance = Console::SquareRoot(d2);
  if (test == 2) {
    size = LdF(base, p.grid + 12);
    const double box[6] = {x, y, z0, Console::Add(size, x), Console::Add(size, y), z1};
    if (BoxOutside(p, box)) return;
  }

  fp.disableFlushMode();
  const double floor = LdF(base, kA.density_floor);
  double density = distance;
  if (LdS(base, kA.near_mode) == 2) {
    const double near_dist = LdF(base, kA.near_distance);
    if (Lt(distance, near_dist)) {
      density = floor;
    } else if (Lt(distance, LdF(base, kA.near_end))) {
      density = Console::Multiply(Console::Subtract(distance, near_dist), LdF(base, kA.near_scale));
    }
  }
  double cap = LdF(base, kA.density_cap);
  const double full = LdF(base, kA.full_density);
  if (Gt(density, full)) {
    density = Console::Multiply(density, density);
    density = Console::Divide(far2, density);
  } else {
    density = Console::Divide(density, full);
    const double span = Console::Subtract(LdF(base, kA.density_factor), cap);
    density = Console::MultiplyAdd(span, density, cap);
  }
  if (Lt(density, floor)) return;
  if (!Gt(density, cap)) {
    cap = density;
    if (Lt(density, LdF(base, kA.density_min))) return;
  }
  // cap is now the density written (f13).
  // [native1201] 2026-12-01 C14: a steady Long view keeps every patch that got here, in this order, through
  // console_budgets.cpp's collector (what its FrustumCullGPatch hook does for the game's cull): no heap, no slot.
  // The cell gets recorded as kept; the cell index is the list's count (manager+0x1B0), i.e. the pushes so far.
  if (p.long_grass) {
    *kept = true;
    p.long_kept.push_back({patch, float(cap), float(distance), uint16_t(p.pushes.size())});
    return;
  }

  if (!(p.heap_count >= p.limit)) {  // room: a new slot
    const uint32_t slot = p.cursor;
    if (slot == 0) return;  // the table is used up (an error print in the campaign; nothing in cod3mp)
    *kept = true;
    p.cursor = slot + kSlotBytes;
    if (!(p.cursor < p.end)) p.cursor = 0;
    if (!WriteSlot(p, slot, patch, cap, distance)) {
      p.why = kSlot;
      return;
    }
    HeapPush(p, slot, distance);
    return;
  }
  if (p.heap_count == 0) {  // a limit of 0
    *kept = true;
    return;
  }
  if (Gt(distance, double(BitsF(p.heap_key[0])))) return;  // farther than every kept patch
  *kept = true;
  const uint32_t slot = p.heap_slot[0];
  if (slot == 0) return;
  if (!WriteSlot(p, slot, patch, cap, distance)) {
    p.why = kSlot;
    return;
  }
  p.heap_key[0] = FBits(distance);
  HeapSiftDown(p, 0);
}

// The cull, 0x823F26A8: fills the plan; p.why != kOk when the game's code must run instead.
void Plan_Cull(Plan& p, uint32_t manager) {
  uint8_t* base = p.base;
  PPCFPSCRRegister& fp = *p.fp;
  p.manager = manager;
  p.list = manager + kList;
  p.long_grass = cod3::budgets::CollectingLongGrass();
  if (LdS(base, p.list + 4) < 0) {
    p.why = kListOwned;
    return;
  }
  p.grid = LdW(base, manager + kGrid);
  p.outside = LdF(base, kA.outside);

  // 0x823F1ED8: the camera's position.
  const uint32_t camera = LdW(base, kA.camera);
  uint32_t from = kA.camera_default;
  if (camera != 0) {
    from = camera + 624;
  } else if (const uint32_t camera_2 = LdW(base, kA.camera_2); camera_2 != 0) {
    from = camera_2 + 624;
  }
  from &= ~0xFu;
  for (int k = 0; k < 4; ++k) p.camera[k] = BitsF(LdW(base, from + 4 * k));
  if (camera == 0) {  // 0x820FA7E8 would read planes at address 656
    p.why = kNoCamera;
    return;
  }

  // 0x820FA7E8: the frustum.
  fp.disableFlushMode();
  const double corner_neg = std::bit_cast<double>(LdD(base, kA.corner_neg));
  const double corner_pos = std::bit_cast<double>(LdD(base, kA.corner_pos));
  for (int i = 0; i < 6; ++i) {
    const uint32_t plane = camera + 656 + 16 * i;
    double v[4];
    for (int k = 0; k < 4; ++k) {
      v[k] = std::bit_cast<double>(std::bit_cast<uint64_t>(LdF(base, plane + 4 * k)) ^ 0x8000000000000000ull);
      p.frustum.plane[i][k] = FBits(v[k]);
    }
    // The first axis uses the negated register, the other two the stored single read back (the same value).
    for (int k = 0; k < 3; ++k) {
      const double n = k == 0 ? v[0] : double(BitsF(p.frustum.plane[i][k]));
      const int32_t c = Fctiwz(n >= 0.0 ? corner_pos : corner_neg);
      if (c != 0 && c != 1) {
        p.why = kCorner;
        return;
      }
      p.frustum.first[i][k] = c;
      p.frustum.second[i][k] = int32_t(1u - uint32_t(c));
    }
  }

  uint32_t limit = LdW(base, kA.limit);
  if (limit > kTableSize) limit = kTableSize;
  p.limit = limit;
  p.end = kA.slots + (limit << 4);
  p.cursor = kA.slots;
  p.heap_count = 0;

  const uint32_t cells = LdW(base, manager + kCells);
  const uint32_t cells_end = cells + (LdW(base, manager + kCellCount) << 3);
  fp.disableFlushMode();
  const double full = LdF(base, kA.full_density);
  const double full2 = Console::Multiply(full, full);
  const double far2 = Console::Multiply(full2, LdF(base, kA.density_factor));
  if (cells == cells_end) return;
  const double half = LdF(base, kA.half);

  for (uint32_t cell = cells; cell != cells_end; cell += 8) {
    const uint32_t blocks_of = LdW(base, cell + 4);
    const uint32_t origin = LdW(base, cell + 0);
    const uint32_t blocks = LdW(base, blocks_of + 0);
    const uint32_t blocks_end = blocks + (LdW(base, blocks_of + 8) << 4);
    for (uint32_t block = blocks; block != blocks_end; block += 16) {
      if (LdW(base, block + 8) == 0 || LdW(base, block + 12) == 0) continue;
      const uint32_t info = LdW(base, block + 0);
      const uint32_t patches_base = LdW(base, block + 4);
      const uint64_t hits_before = p.grass_cache != nullptr ? p.grass_cache->stats().hits : 0u;
      const iw::layout::ngl::NativeGrassBlockEntry* blk =
          (p.grass_cache != nullptr && p.cache_gen != 0u)
              ? p.grass_cache->LookupOrLoad(base, block, info, patches_base, p.cache_gen)
              : nullptr;
      const bool blk_is_hit = blk != nullptr && p.grass_cache->stats().hits > hits_before;
      const bool blk_hit = blk != nullptr && blk->has_complete_patches();
      fp.disableFlushMode();
      const double cell_size = LdF(base, p.grid + 8);
      const int32_t width = LdS(base, origin + 28);
      const double origin_x = LdF(base, origin + 4), origin_y = LdF(base, origin + 8);
      const double offset = LdF(base, manager + kQuarterSize);
      const double min_half = LdF(base, manager + kMinHalfHeight);
      const int32_t index = blk != nullptr ? blk->block_index : LdS(base, info + 0);
      const double z1 = blk != nullptr ? double(BitsF(blk->z1_bits)) : LdF(base, info + 12);
      const double z0 = blk != nullptr ? double(BitsF(blk->z0_bits)) : LdF(base, info + 8);
      if (blk_is_hit) p.grass_cache->NoteSwapsAvoided(3u);
      const int32_t row = Divw(index, width);
      const double z_span = Console::Subtract(z1, z0);
      double z_mid = Console::Add(z0, z1);
      const int32_t col = int32_t(uint32_t(index) - uint32_t(width) * uint32_t(row));
      double half_height = Console::Multiply(z_span, half);
      z_mid = Console::Multiply(z_mid, half);
      const bool taller = Gt(min_half, half_height);
      const double fr = Rs(Cfid(row)), fc = Rs(Cfid(col));
      const double y = Console::MultiplyAdd(fr, cell_size, origin_y);
      const double x = Console::MultiplyAdd(fc, cell_size, origin_x);
      const float centre[4] = {float(Console::Add(offset, x)), float(Console::Add(offset, y)), float(z_mid),
                               0.0f};
      if (taller) half_height = min_half;
      fp.disableFlushMode();
      double radius = Console::Add(LdF(base, kA.block_pad), half_height);
      // The generated code does the subtraction, then radius^2 with the flush mode off, then the dot product.
      const simde__m128 va = simde_mm_set_ps(centre[0], centre[1], centre[2], centre[3]);
      const simde__m128 vb = simde_mm_set_ps(p.camera[0], p.camera[1], p.camera[2], p.camera[3]);
      fp.enableFlushModeUnconditional();
      const simde__m128 dv = rex::ppc::VmxFloat::Subtract(va, vb);
      fp.disableFlushModeUnconditional();
      radius = Console::Multiply(radius, radius);
      fp.enableFlushModeUnconditional();
      const simde__m128 dd = rex::ppc::XenonDotProduct::Dot3(dv, dv);
      fp.disableFlushModeUnconditional();
      if (Gt(double(simde_mm_cvtss_f32(dd)), radius)) continue;

      fp.disableFlushMode();
      const double size = LdF(base, p.grid + 8);
      const double box_z0 = blk != nullptr ? double(BitsF(blk->z0_bits)) : LdF(base, info + 8);
      const double box_z1 = blk != nullptr ? double(BitsF(blk->z1_bits)) : LdF(base, info + 12);
      if (blk_is_hit) p.grass_cache->NoteSwapsAvoided(2u);
      const double box[6] = {x, y, box_z0, Console::Add(size, x), Console::Add(size, y), box_z1};
      const int test = BoxAgainstFrustum(p, box);
      if (test == 1) continue;
      bool kept = false;

      if (test == 0) {
        const int32_t n_patches = blk != nullptr ? blk->patch_count : LdS(base, LdW(base, block + 0) + 4);
        if (blk_is_hit) p.grass_cache->NoteSwapsAvoided(2u);
        for (int32_t k = 0, off = 0; k < n_patches; ++k, off += 12) {
          const auto* cp = blk_hit ? &blk->patches[static_cast<size_t>(k)] : nullptr;
          CullPatch(p, patches_base + uint32_t(off), far2, x, y, 0, &kept, cp, blk_is_hit);
          if (p.why != kOk) return;
        }
      } else {
        uint32_t count[4] = {0, 0, 0, 0};
        uint32_t quarter[4 * kQuarterSlots];
        int32_t quarter_idx[4 * kQuarterSlots];
        int32_t n = blk != nullptr ? blk->patch_count : LdS(base, LdW(base, block + 0) + 4);
        if (blk_is_hit) p.grass_cache->NoteSwapsAvoided(2u);
        if (n > 0) {
          const int32_t per_side = LdS(base, manager + kPatchesPerSide);
          const int32_t half_side = per_side >> 1;
          uint32_t patch = patches_base;
          for (int32_t idx = 0; idx < n; ++idx, patch += 12) {
            int32_t packed;
            if (blk_hit) {
              packed = blk->patches[static_cast<size_t>(idx)].index;
              if (blk_is_hit) p.grass_cache->NoteSwapsAvoided(1u);
            } else {
              packed = LdS(base, patch + 0);
            }
            const int32_t r = Divw(packed, per_side);
            const int32_t c = int32_t(uint32_t(packed) - uint32_t(per_side) * uint32_t(r));
            const uint32_t q = (uint32_t(Divw(r, half_side)) << 1) + uint32_t(Divw(c, half_side));
            if (q > 3) {
              p.why = kQuarter;
              return;
            }
            const uint32_t at = q * kQuarterSlots + count[q];
            if (at >= 4 * kQuarterSlots) {  // past the frame's 100 words: the guest's own stack
              p.why = kQuarter;
              return;
            }
            ++count[q];
            quarter[at] = patch;
            quarter_idx[at] = idx;
          }
        }
        for (uint32_t q = 0; q < 4; ++q) {
          if (count[q] < 1) continue;
          const int32_t qr = int32_t(q) >> 1;
          const int32_t qc = int32_t(q - (uint32_t(qr) << 1));
          fp.disableFlushMode();
          const double qsize = LdF(base, manager + kQuarterSize);
          const double qz1 = blk != nullptr ? double(BitsF(blk->z1_bits)) : LdF(base, LdW(base, block + 0) + 12);
          const double qz0 = blk != nullptr ? double(BitsF(blk->z0_bits)) : LdF(base, LdW(base, block + 0) + 8);
          if (blk_is_hit) p.grass_cache->NoteSwapsAvoided(4u);
          const double qy = Console::MultiplyAdd(Rs(Cfid(qr)), qsize, y);
          const double qx = Console::MultiplyAdd(Rs(Cfid(qc)), qsize, x);
          const double qbox[6] = {qx, qy, qz0, Console::Add(qsize, qx), Console::Add(qsize, qy), qz1};
          const int qtest = BoxAgainstFrustum(p, qbox);
          if (qtest == 1) continue;
          for (uint32_t j = 0; j < count[q]; ++j) {
            const uint32_t at = q * kQuarterSlots + j;
            const auto* cp = blk_hit ? &blk->patches[static_cast<size_t>(quarter_idx[at])] : nullptr;
            CullPatch(p, quarter[at], far2, x, y, qtest, &kept, cp, blk_is_hit);
            if (p.why != kOk) return;
          }
        }
      }
      if (kept) p.pushes.push_back((uint64_t(cell) << 32) | block);
    }
  }
}

// Writes the plan: the list, the heap count and entries, the slots. Returns the pushes that went through the
// game's push (the list's buffer grew).
uint32_t Apply(Plan& p, PPCContext& ctx, uint8_t* base) {
  PPCFunc* push = nullptr;  // looked up only when the list must grow
  uint32_t grown = 0;
  StW(base, p.list + 8, 0);
  StW(base, kA.heap_count, p.heap_count);
  for (uint32_t k = 0; k < p.written_count; ++k) {
    const uint32_t i = p.written_list[k];
    const uint32_t a = kA.slots + i * kSlotBytes;
    const Slot& s = p.slot[i];
    StW(base, a + 0, s.patch);
    StW(base, a + 4, s.density);
    StW(base, a + 8, s.distance);
    StH(base, a + 12, s.tag);
    *Host(base, a + 14) = 0;
  }
  for (uint32_t i = 0; i < p.heap_count; ++i) {
    StW(base, kA.heap + i * 8, p.heap_key[i]);
    StW(base, kA.heap + i * 8 + 4, p.heap_slot[i]);
  }
  for (const uint64_t rec : p.pushes) {
    const int32_t count = LdS(base, p.list + 8), capacity = LdS(base, p.list + 4);
    if (count < capacity) {  // 0x820C8970: room
      const uint32_t at = LdW(base, p.list + 0) + (uint32_t(count) << 3);
      StW(base, at, uint32_t(rec >> 32));
      StW(base, at + 4, uint32_t(rec));
      StW(base, p.list + 8, uint32_t(count + 1));
      continue;
    }
    // The game's push grows the buffer (tlMemAlloc / tlMemFree); the record goes where the cull keeps it.
    const uint32_t saved_r1 = ctx.r1.u32;
    const uint32_t frame = saved_r1 - kCullFrame;
    StW(base, frame + 176, uint32_t(rec >> 32));
    StW(base, frame + 180, uint32_t(rec));
    ctx.r1.u64 = frame;
    ctx.r3.u64 = p.list;
    ctx.r4.u64 = frame + 176;
    if (!push) push = rex::runtime::ResolveIndirectFunction(kA.push);
    push(ctx, base);
    ctx.r1.u64 = saved_r1;
    ++grown;
  }
  p.fp->disableFlushMode();  // as the game's code leaves it
  return grown;
}

}  // namespace cod3_grass

#if !defined(COD3_GRASS_HOST_TEST)

#if defined(COD3_MP)
REX_EXTERN(__imp__sub_8240C138);  // the cull (ultrawide.cpp owns the hook of sub_8240C138)
#define COD3_GRASS_GUEST_CULL __imp__sub_8240C138
#else
REX_EXTERN(__imp__sub_823F26A8);  // the cull
#define COD3_GRASS_GUEST_CULL __imp__sub_823F26A8
#endif

namespace cod3_grass {
namespace {

constexpr int kChecks = 64;            // the first calls, run both ways
constexpr uint64_t kSpotEvery = 2048;  // after those, one call in this many too

std::mutex g_lock;
int g_checks_left = kChecks;
uint64_t g_spot = 0;
std::atomic<bool> g_off{false};
std::atomic<bool> g_announced{false};
std::atomic<uint64_t> g_native{0}, g_checked{0}, g_passed{0}, g_kept{0}, g_grown{0};
std::atomic<uint64_t> g_cache_hits{0}, g_cache_misses{0}, g_swaps_avoided{0};
std::atomic<uint64_t> g_grass_cache_epoch{1};
std::atomic<uint64_t> g_why[kWhyCount];
std::atomic<int64_t> g_next_report_ns{0};

inline uint64_t NowNs() {
  return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
                      std::chrono::steady_clock::now().time_since_epoch())
                      .count());
}

void Report() {
  std::string why;
  for (int k = 1; k < kWhyCount; ++k) {
    const uint64_t v = g_why[k].load(std::memory_order_relaxed);
    if (v) why += std::string(why.empty() ? "" : ", ") + kWhyName[k] + " " + std::to_string(v);
  }
  REXLOG_INFO("cod3: native grass cull so far: {} culls native ({} patches kept, {} list growths through the "
              "game's push; cache hits {}, misses {}, swaps avoided {}), {} compared with the game's code, {}; "
              "by the game's code: {}",
              g_native.load(), g_kept.load(), g_grown.load(),
              g_cache_hits.load(std::memory_order_relaxed), g_cache_misses.load(std::memory_order_relaxed),
              g_swaps_avoided.load(std::memory_order_relaxed), g_checked.load(),
              g_off.load(std::memory_order_relaxed) ? "one differed (native off since)" : "all the same",
              why.empty() ? std::string("none") : why);
}

// A minute after the first call, then every 10 minutes (the log only; nothing in the game reads this).
void MaybeReport() {
  const int64_t now = int64_t(NowNs());
  int64_t next = g_next_report_ns.load(std::memory_order_relaxed);
  if (next == 0) {
    g_next_report_ns.compare_exchange_strong(next, now + 60'000'000'000ll);
    return;
  }
  if (now < next) return;
  if (!g_next_report_ns.compare_exchange_strong(next, now + 600'000'000'000ll)) return;
  Report();
}

void ReportCommand(std::string_view) { Report(); }

// Compares the game's result with the plan: the slot table and heap byte for byte (what the plan doesn't write
// must be as it was), the heap count, and the list's count and entries. Returns the first differing guest
// address, or 0.
uint32_t Compare(const Plan& p, uint8_t* base, const std::vector<uint8_t>& slots_before,
                 const std::vector<uint8_t>& heap_before) {
  std::vector<uint8_t> want(slots_before);
  for (uint32_t k = 0; k < p.written_count; ++k) {
    const uint32_t i = p.written_list[k];
    uint8_t* s = want.data() + i * kSlotBytes;
    const Slot& v = p.slot[i];
    const uint32_t w[3] = {iw::gm::Swap(v.patch), iw::gm::Swap(v.density), iw::gm::Swap(v.distance)};
    std::memcpy(s, w, 12);
    const uint16_t t = iw::gm::Swap(v.tag);
    std::memcpy(s + 12, &t, 2);
    s[14] = 0;
  }
  const uint8_t* slots = Host(base, kA.slots);
  for (uint32_t k = 0; k < want.size(); ++k)
    if (slots[k] != want[k]) return kA.slots + k;
  std::vector<uint8_t> heap_want(heap_before);
  for (uint32_t i = 0; i < p.heap_count; ++i) {
    const uint32_t w[2] = {iw::gm::Swap(p.heap_key[i]), iw::gm::Swap(p.heap_slot[i])};
    std::memcpy(heap_want.data() + i * 8, w, 8);
  }
  const uint8_t* heap = Host(base, kA.heap);
  for (uint32_t k = 0; k < heap_want.size(); ++k)
    if (heap[k] != heap_want[k]) return kA.heap + k;
  if (LdW(base, kA.heap_count) != p.heap_count) return kA.heap_count;
  if (LdW(base, p.list + 8) != p.pushes.size()) return p.list + 8;
  const uint32_t entries = LdW(base, p.list + 0);
  for (uint32_t i = 0; i < p.pushes.size(); ++i) {
    if (LdW(base, entries + i * 8) != uint32_t(p.pushes[i] >> 32)) return entries + i * 8;
    if (LdW(base, entries + i * 8 + 4) != uint32_t(p.pushes[i])) return entries + i * 8 + 4;
  }
  return 0;
}

// The cull's read set for a capture: the manager, the list, the camera and its planes, the settings and
// constants, the grid, every cell, block, block info and patch it can walk, and the slot table, heap and list
// buffer it writes (as they were). Counts are capped so a damaged level can't make a capture huge.
void CaptureCull(PPCContext& ctx, uint8_t* base) {
  namespace nc = cod3::native_capture;
  nc::Record rec(nc::kGrass, ctx, base);
  const uint32_t m = ctx.r3.u32;
  rec.Add(m, 440);
  rec.Add(LdW(base, m + kList), std::min<uint32_t>(LdW(base, m + kList + 4), 4096) * 8);
  for (const uint32_t g : {kA.camera, kA.camera_2, kA.limit, kA.full_density, kA.density_factor, kA.block_pad,
                           kA.half, kA.outside, kA.density_cap, kA.density_floor, kA.near_mode, kA.near_distance,
                           kA.near_end, kA.near_scale, kA.density_min})
    rec.Add(g, 4);
  rec.Add(kA.corner_pos, 8);
  rec.Add(kA.corner_neg, 8);
  rec.Add(kA.camera_default, 16);
  for (const uint32_t c : {LdW(base, kA.camera), LdW(base, kA.camera_2)})
    if (c) rec.Add(c + 624, 16 + 32 + 96);  // position (+624) and planes (+656..+751)
  rec.Add(kA.slots, kTableSize * kSlotBytes);
  rec.Add(kA.heap, kTableSize * 8);
  rec.Add(kA.heap_count, 4);
  rec.Add(LdW(base, m + kGrid), 16);
  const uint32_t cells = LdW(base, m + kCells), n = std::min<uint32_t>(LdW(base, m + kCellCount), 4096);
  rec.Add(cells, n * 8);
  for (uint32_t c = 0; c < n; ++c) {
    rec.Add(LdW(base, cells + 8 * c), 32);
    const uint32_t of = LdW(base, cells + 8 * c + 4);
    rec.Add(of, 16);
    const uint32_t blocks = LdW(base, of), nb = std::min<uint32_t>(LdW(base, of + 8), 4096);
    rec.Add(blocks, nb * 16);
    for (uint32_t b = 0; b < nb; ++b) {
      const uint32_t info = LdW(base, blocks + 16 * b);
      rec.Add(info, 16);
      rec.Add(LdW(base, blocks + 16 * b + 4), std::min<uint32_t>(LdW(base, info + 4), 4096) * 12);
    }
  }
}

#if defined(COD3_GRASS_NATIVE)
// The in-binary self-test (thread2 round 3, G-R1; like nglListAddMesh's): once a session, at level load (the
// SV_SpawnServer wiring calls cod3_grass_self_test after OnLevelExit and WaitForWorkerIdle, when no view is being
// culled). 128 grass worlds of its own in scratch memory, full of NaNs (quiet and signalling, both signs,
// colliding payloads), infinities, -0, denormals, flush on and off at entry, are culled natively and by the
// game's code; the slot table, the heap and its count, and the block list are compared byte for byte. The game's
// state it touches (the camera pointers, the slot table, heap and count) is put back afterwards. One log line;
// a difference keeps the cull translated for the session.
constexpr int kSelfTestWorlds = 128;
std::atomic<bool> g_self_tested{false}, g_self_passed{false};

uint32_t SelfValue(uint64_t& x, uint32_t normal_bits, int k) {
  x ^= x << 13;
  x ^= x >> 7;
  x ^= x << 17;
  const uint32_t r = uint32_t(x >> 11), sign = (r & 1) ? 0x80000000u : 0u, payload = 1u + ((r >> 3) & 0x3FFFFEu);
  if ((r >> 27) % 8 != 0) return normal_bits;
  switch ((r >> 20) % 7) {
    case 0: return sign | 0x7FC00000u | payload;
    case 1: return (sign | 0x7F800000u | payload) & ~0x00400000u;
    case 2: return sign | 0x7F800000u;
    case 3: return sign;
    case 4: return sign | (payload & 0x7FFFFFu);
    case 5: return sign | 0x7FC00000u | uint32_t(k);
    default: return sign | 0x00800000u;
  }
}

void SelfTestGrass(PPCContext& ctx, uint8_t* base) {
  auto* mem = rex::system::kernel_state()->memory();
  const uint32_t s = mem ? mem->SystemHeapAlloc(0x40000) : 0;
  if (!s) {
    REXLOG_WARN("cod3: native grass cull self-test: no scratch memory; the cull stays translated");
    return;
  }
  const uint32_t m = s, grid = s + 0x1000, cells = s + 0x2000, camera = s + 0x20000, list_buf = s + 0x30000;
  const uint32_t saved_camera = LdW(base, kA.camera), saved_camera_2 = LdW(base, kA.camera_2);
  std::vector<uint8_t> saved_tables(Host(base, kA.slots), Host(base, kA.slots) + kTableSize * (kSlotBytes + 8));
  const uint32_t saved_count = LdW(base, kA.heap_count);
  const uint32_t csr = ctx.fpscr.getcsr(), cached = ctx.fpscr.csr;
  std::vector<uint8_t> image(0x28000), out_native, out_game;
  static Plan plan;
  uint64_t x = 0x6A55C0115E1F7E57ull;
  int differ = 0, first = -1, compared = 0;
  auto f = [](float v) { return std::bit_cast<uint32_t>(v); };
  for (int k = 0; k < kSelfTestWorlds; ++k) {
    std::memset(Host(base, s), 0, 0x28000);
    auto put = [&](uint32_t a, uint32_t normal) { StW(base, a, SelfValue(x, normal, k)); };
    StW(base, m + kCells, cells);
    StW(base, m + kCellCount, 2);
    StW(base, m + kGrid, grid);
    put(m + kPatchOffset, f(5.0f));
    put(m + kQuarterSize, f(50.0f));
    StW(base, m + kPatchesPerSide, 10);
    put(m + kMinHalfHeight, f(4.0f));
    StW(base, m + kList, list_buf);
    StW(base, m + kList + 4, 1024);
    put(grid + 8, f(100.0f));
    put(grid + 12, f(10.0f));
    for (uint32_t c = 0; c < 2; ++c) {
      const uint32_t origin = s + 0x2100 + 0x40 * c, of = s + 0x2200 + 0x40 * c, blocks = s + 0x3000 + 0x400 * c;
      StW(base, cells + 8 * c, origin);
      StW(base, cells + 8 * c + 4, of);
      put(origin + 4, f(-200.0f + 150.0f * float(c)));
      put(origin + 8, f(-150.0f));
      StW(base, origin + 28, 3);
      StW(base, of, blocks);
      StW(base, of + 8, 9);
      for (uint32_t b = 0; b < 9; ++b) {
        const uint32_t info = s + 0x4000 + 0x400 * c + 0x20 * b, patches = s + 0x8000 + 0x4000 * c + 0x500 * b;
        StW(base, blocks + 16 * b, info);
        StW(base, blocks + 16 * b + 4, patches);
        StW(base, blocks + 16 * b + 8, 1);
        StW(base, blocks + 16 * b + 12, 1);
        StW(base, info, b);
        StW(base, info + 4, 100);
        put(info + 8, f(-5.0f));
        put(info + 12, f(10.0f + float(b)));
        for (uint32_t i = 0; i < 100; ++i) {
          StW(base, patches + 12 * i, i);
          put(patches + 12 * i + 4, f(-2.0f + 0.01f * float(i)));
          put(patches + 12 * i + 8, f(3.0f + 0.02f * float(i)));
        }
      }
    }
    for (uint32_t w = 0; w < 4; ++w) put(camera + 624 + 4 * w, f(w == 2 ? 20.0f : 0.5f * float(w)));
    for (uint32_t i = 0; i < 6; ++i)  // planes of a wide view around the camera
      for (uint32_t w = 0; w < 4; ++w)
        put(camera + 656 + 16 * i + 4 * w, f(w == 3 ? -800.0f : (w == i % 3 ? (i < 3 ? 1.0f : -1.0f) : 0.0f)));
    std::memcpy(image.data(), Host(base, s), image.size());
    const bool flush = k & 1;
    auto prepare = [&] {
      std::memcpy(Host(base, s), image.data(), image.size());
      std::memcpy(Host(base, kA.slots), saved_tables.data(), saved_tables.size());
      StW(base, kA.heap_count, saved_count);
      StW(base, kA.camera, camera);
      StW(base, kA.camera_2, camera);
      if (flush) ctx.fpscr.enableFlushModeUnconditional(); else ctx.fpscr.disableFlushModeUnconditional();
    };
    auto take = [&](std::vector<uint8_t>& out) {
      out.assign(Host(base, kA.slots), Host(base, kA.slots) + saved_tables.size());
      const uint32_t mask = uint32_t(PPCFPSCRRegister::FlushMask);
      for (const uint32_t w : {LdW(base, kA.heap_count), LdW(base, m + kList + 8),
                               (ctx.fpscr.getcsr() & mask) | (uint32_t(ctx.fpscr.csr) & mask) << 1})
        for (int b = 0; b < 4; ++b) out.push_back(uint8_t(w >> (8 * b)));
      out.insert(out.end(), Host(base, list_buf), Host(base, list_buf) + 1024 * 8);
    };
    prepare();
    plan.Reset();
    plan.base = base;
    plan.fp = &ctx.fpscr;
    plan.grass_cache = nullptr;
    plan.cache_gen = 0u;
    Plan_Cull(plan, m);
    if (plan.why != kOk) continue;  // (a world the plan hands to the game's code: nothing native to compare)
    Apply(plan, ctx, base);
    take(out_native);
    prepare();
    PPCContext g = ctx;
    g.r3.u64 = m;
    COD3_GRASS_GUEST_CULL(g, base);
    ctx.fpscr.csr = g.fpscr.csr;
    take(out_game);
    ++compared;
    if (out_native != out_game) {
      if (first < 0) first = k;
      ++differ;
    }
  }
  std::memcpy(Host(base, kA.slots), saved_tables.data(), saved_tables.size());
  StW(base, kA.heap_count, saved_count);
  StW(base, kA.camera, saved_camera);
  StW(base, kA.camera_2, saved_camera_2);
  ctx.fpscr.csr = cached;
  ctx.fpscr.setcsr(csr);
  mem->SystemHeapFree(s);
  if (differ || compared == 0) {
    REXLOG_ERROR("cod3: native grass cull self-test: {} worlds, {} compared, {} differences (first: world {}); "
                 "the cull stays translated",
                 kSelfTestWorlds, compared, differ, first);
  } else {
    REXLOG_INFO("cod3: native grass cull self-test: {} worlds, 0 differences", compared);
    g_self_passed.store(true);
  }
}

#endif

}  // namespace
}  // namespace cod3_grass

REXCVAR_DEFINE_COMMAND_ARGS(cod3_native_grass_report, cod3_grass::ReportCommand, "cod3/Performance",
                            "cod3_native_grass_report: how many grass culls ran as native code and how many were "
                            "compared with the game's code, written to the log");

// [native1201] 2026-12-01 the cull, native where Plan() can follow it, else the game's code. cod3mp: called by
// ultrawide.cpp's hook of sub_8240C138 in place of __imp__sub_8240C138.
extern "C" void cod3_grass_cull(PPCContext& ctx, uint8_t* base) {
  using namespace cod3_grass;
  static thread_local Plan* plan = [] {
    auto* p = new Plan();
    p->pushes.reserve(4096);
    return p;
  }();
#if !defined(COD3_GRASS_NATIVE)
  if (true) {  // not x86-64: the game's cull, always
#else
  // Translated until the self-test (cod3_grass_self_test, at level load) has run and passed.
  if (!REXCVAR_GET(cod3_native_grass) || g_off.load(std::memory_order_relaxed) ||
      !g_self_passed.load(std::memory_order_relaxed)) {
#endif
    g_why[kOff].fetch_add(1, std::memory_order_relaxed);
    COD3_GRASS_GUEST_CULL(ctx, base);
    MaybeReport();
    return;
  }
  if (cod3::native_capture::Want(cod3::native_capture::kGrass)) CaptureCull(ctx, base);
  static thread_local iw::layout::ngl::NativeGrassCache* grass_cache = [] {
    return new iw::layout::ngl::NativeGrassCache();
  }();
  Plan& p = *plan;
  p.Reset();
  p.base = base;
  p.fp = &ctx.fpscr;
  const bool use_cache = REXCVAR_GET(cod3_native_grass_layout);
  const auto before_stats = grass_cache->stats();
  p.grass_cache = use_cache ? grass_cache : nullptr;
  p.cache_gen = use_cache ? g_grass_cache_epoch.load(std::memory_order_relaxed) : 0u;
  Plan_Cull(p, ctx.r3.u32);
  if (use_cache) {
    const auto after_stats = grass_cache->stats();
    g_cache_hits.fetch_add(after_stats.hits - before_stats.hits, std::memory_order_relaxed);
    g_cache_misses.fetch_add(after_stats.misses - before_stats.misses, std::memory_order_relaxed);
    g_swaps_avoided.fetch_add(after_stats.swaps_avoided - before_stats.swaps_avoided, std::memory_order_relaxed);
  }
  if (p.why != kOk) {
    g_why[p.why].fetch_add(1, std::memory_order_relaxed);
    COD3_GRASS_GUEST_CULL(ctx, base);
    MaybeReport();
    return;
  }
  if (!g_announced.exchange(true)) {
    REXLOG_INFO("cod3: native grass cull on; its first {} calls are checked against the game's code "
                "(cod3_native_grass)",
                kChecks);
  }
  bool check = false;
  {  // (a Long view is checked too: its list is compared with what the game's cull collects, below)
    std::lock_guard<std::mutex> lock(g_lock);
    if (g_checks_left > 0) {
      --g_checks_left;
      check = true;
    } else if (++g_spot % kSpotEvery == 0 || REXCVAR_GET(cod3_native_grass_check_all)) {
      check = true;
    }
  }
  if (check) {
    const uint8_t* slots = Host(base, kA.slots);
    const uint8_t* heap = Host(base, kA.heap);
    const std::vector<uint8_t> slots_before(slots, slots + kTableSize * kSlotBytes);
    const std::vector<uint8_t> heap_before(heap, heap + kTableSize * 8);
    // Long (thread2 1201b): the game's cull runs with the collector on and its FrustumCullGPatch hook collects;
    // that is the reference (G-L1). The plan's held patches must equal what it added, entry for entry. The
    // game's result stays, as on every checked call; the plan hands nothing on.
    const size_t long_mark = cod3::budgets::LongGrassCount();
    COD3_GRASS_GUEST_CULL(ctx, base);
    g_checked.fetch_add(1, std::memory_order_relaxed);
    bool long_same = !p.long_grass || cod3::budgets::LongGrassCount() - long_mark == p.long_kept.size();
    for (size_t i = 0; long_same && p.long_grass && i < p.long_kept.size(); ++i) {
      uint32_t patch = 0;
      float density = 0, distance = 0;
      uint16_t cell = 0;
      cod3::budgets::LongGrassEntry(long_mark + i, &patch, &density, &distance, &cell);
      const auto& k = p.long_kept[i];
      long_same = patch == k.patch && std::bit_cast<uint32_t>(density) == std::bit_cast<uint32_t>(k.density) &&
                  std::bit_cast<uint32_t>(distance) == std::bit_cast<uint32_t>(k.distance) && cell == k.cell;
    }
    if (!long_same) {
      g_off.store(true, std::memory_order_relaxed);
      REXLOG_ERROR("cod3: native grass cull's Long list differs from the game's cull + the Long collector "
                   "({} patches native, {} collected); the game's code culls from now on",
                   p.long_kept.size(), cod3::budgets::LongGrassCount() - long_mark);
    } else if (const uint32_t at = Compare(p, base, slots_before, heap_before); at != 0) {
      g_off.store(true, std::memory_order_relaxed);
      REXLOG_ERROR("cod3: native grass cull differs from the game's code at {:#010x} (plan: {} kept, {} blocks "
                   "pushed; game: {} kept, {} blocks); the game's code culls from now on",
                   at, p.heap_count, p.pushes.size(), LdW(base, kA.heap_count), LdW(base, p.list + 8));
    } else if (g_passed.fetch_add(1, std::memory_order_relaxed) + 1 == uint64_t(kChecks)) {
      REXLOG_INFO("cod3: native grass cull: {} calls the same as the game's code; native from now on", kChecks);
    }
    MaybeReport();
    return;
  }
  g_grown.fetch_add(Apply(p, ctx, base), std::memory_order_relaxed);
  // The native result commits: a Long view's patches go to the collector now, in the order the cull reached them.
  for (const auto& k : p.long_kept) cod3::budgets::KeepLongGrassPatch(k.patch, k.density, k.distance, k.cell);
  g_native.fetch_add(1, std::memory_order_relaxed);
  g_kept.fetch_add(p.heap_count, std::memory_order_relaxed);
  MaybeReport();
}

// [native1201] 2026-12-01 the grass self-test's entry, once a session at level load (SV_SpawnServer wiring).
extern "C" void cod3_grass_self_test(PPCContext& ctx, uint8_t* base) {
#if defined(COD3_GRASS_NATIVE)
  cod3_grass::g_grass_cache_epoch.fetch_add(1u, std::memory_order_relaxed);
  // (the switch first: with grass off at this load, the test stays due for the next one; round 4, G-R6)
  if (!REXCVAR_GET(cod3_native_grass) || cod3_grass::g_self_tested.exchange(true)) return;
  cod3_grass::SelfTestGrass(ctx, base);
#else
  (void)ctx;
  (void)base;
#endif
}

#if !defined(COD3_MP)
// [native1201] 2026-12-01 the campaign's cull (cod3mp: ultrawide.cpp's hook calls cod3_grass_cull).
REX_HOOK_RAW(sub_823F26A8) { cod3_grass_cull(ctx, base); }
#endif

#endif  // !COD3_GRASS_HOST_TEST
