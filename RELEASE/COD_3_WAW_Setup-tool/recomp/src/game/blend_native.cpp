// cod3 - [native1201] 2026-12-01 two animation math helpers as native code (F-hotspots hot-list item 5).
//
// PLAN.md listed 0x820A6A10 [cod3mp 0x820B5CD8] (1.2% of the cod3mp 4P main thread) and 0x820A6E50
// [0x820B6128] (0.8%) as "material-class helpers". Their generated code shows something else: two pure math
// functions. Neither writes any ngl list, node or allocator.
//
//   0x820A6A10(out r3, a r4, b r5, t f1): blends two quaternions (the pose evaluation 0x8216E680 and the
//     animation blenders 0x82175B78.. call it). d = a.b (vmsum4fp128); d < 0: b's weight and d negated.
//     d >= *0x8207C9B8: plain lerp, out = a(1-t) + b(+-t). Else, through polynomial approximations: below
//     *0x82062720 (0.5) one in d, else one in sqrt((1 - d) x 0.5) with three more constants. The angle's
//     powers come from vector multiplies; out = a w0 + b w1 with the slerp weights. It also stores r4, r5 and
//     t in the caller's parameter area (r1+28, +36, +44), as the code does.
//   0x820A6E50(m r3, row r4, col r5) -> f1: the cofactor of a 4x4 matrix: the 3x3 determinant without the row
//     and column (fixed products and fused steps), times -1 when row + col is odd. Its only caller is
//     0x820A6F88, a matrix inverse.
//
// Exactness: the generated code's operations in its order:
//   - scalars: rex::ppc::ScalarSingle, one rounding to single per instruction;
//   - vectors: rex::ppc::VmxFloat, VectorMultiplyAdd and XenonDotProduct, shuffle_epi32;
//   - the flush-mode switches in the same order (ctx.fpscr);
//   - stfs through a volatile (the compiler would fold float(double(f)) and keep a signalling NaN the guest quiets).
// NaN, inf, -0, denormals: the console's own, from the same SDK classes as the generated code; an in-binary
// self-test confirms it per binary. Two inputs still go to the game's code: a stack pointer that isn't 16-aligned (the blend's lvsl
// permutes depend on it) and a cofactor row or column outside 0..3 (the code then overwrites its own saved r31);
// the game never makes either call. One switch (cod3_native_blend) for the whole screen: no per-player state.
// Nothing reads a clock.
//
// Check mode as grass_native.cpp: the first kChecks calls of each, then one in kSpotEvery (every call with
// cod3_native_blend_check_all). The native result is computed first (no writes), then the game's code runs,
// and its output bytes, the three caller words and f1 are compared. A difference keeps the game's result and
// switches native off. cod3_native_blend (on), cod3_native_blend_report.
//
// Both programs: 0x820A6E50's generated code is identical in cod3mp; 0x820A6A10's differs only in constant
// addresses and the order of two independent loads. tools/mp_aliases.py rows: ../campaign_map_rows.tsv.

#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string_view>

#if !defined(COD3_BLEND_HOST_TEST)
#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/system/kernel_state.h>

#include "game/console_math.h"
#include "game/native_capture.h"  // real-call captures for the off-line replay
#endif
#include <rex/platform.h>
#include <rex/ppc.h>

#if defined(__clang__)
#pragma clang fp contract(off)
#pragma STDC FP_CONTRACT OFF
#endif

#if !defined(COD3_BLEND_HOST_TEST)
REXCVAR_DEFINE_BOOL(cod3_native_blend, true, "cod3/Performance",
                    "Two animation math helpers (quaternion blend, matrix cofactor) run as native code with the "
                    "same arithmetic as the game's (first calls checked; off: the translated Xbox 360 code)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_native_blend_check_all, false, "cod3/Performance",
                    "Testing: every quaternion blend and cofactor runs both ways and is compared")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
#endif

namespace cod3_blend {

struct Addresses {
  uint32_t one, zero, half, vec;  // floats 1, 0, 0.5 (by use) and the blend's 16-byte constant
  uint32_t lerp_from;             // d at or above this: plain lerp
  uint32_t c[7];                  // the approximations' constants, 0x8207C9B4 down to 0x8207C9A0
  uint32_t c7, c8;
};
#if defined(COD3_MP)
constexpr Addresses kA{0x8206178Cu, 0x820641A0u, 0x82062C94u, 0x82063F50u, 0x82085688u,
                       {0x82085684u, 0x82085680u, 0x8208567Cu, 0x82085678u, 0x82085674u, 0x82085670u, 0},
                       0x8268362Cu, 0x82681E60u};
#else
constexpr Addresses kA{0x82064200u, 0x82062C54u, 0x82062720u, 0x820653A0u, 0x8207C9B8u,
                       {0x8207C9B4u, 0x8207C9B0u, 0x8207C9ACu, 0x8207C9A8u, 0x8207C9A4u, 0x8207C9A0u, 0},
                       0x825CE628u, 0x826A13D0u};
#endif

#if REX_PLATFORM_WIN32 || (REX_PLATFORM_MAC && defined(REX_ARCH_ARM64))
constexpr uint32_t kHighViewOffset = 0x1000;
#else
constexpr uint32_t kHighViewOffset = 0;
#endif
inline uint8_t* Host(uint8_t* base, uint32_t a) { return base + a + (a >= 0xE0000000u ? kHighViewOffset : 0u); }
inline uint32_t LdW(uint8_t* base, uint32_t a) {
  uint32_t v;
  std::memcpy(&v, Host(base, a), 4);
  return __builtin_bswap32(v);
}
inline void StW(uint8_t* base, uint32_t a, uint32_t v) {
  v = __builtin_bswap32(v);
  std::memcpy(Host(base, a), &v, 4);
}
inline float BitsF(uint32_t b) { return std::bit_cast<float>(b); }
inline double LdF(uint8_t* base, uint32_t a) { return double(BitsF(LdW(base, a))); }
inline double Rs(double x) { return double(float(x)); }
inline uint32_t FBits(double x) {  // stfs (see the header: a volatile against folding)
  volatile double held = x;
  return std::bit_cast<uint32_t>(float(held));
}
inline bool NaNBits(uint32_t b) { return (b & 0x7FFFFFFFu) > 0x7F800000u; }

using V = simde__m128i;
inline V LoadV(uint8_t* base, uint32_t a) {
  const V mask = simde_mm_loadu_si128(reinterpret_cast<const simde__m128i*>(rex::ppc::VectorMaskL));
  return simde_mm_shuffle_epi8(simde_mm_loadu_si128(reinterpret_cast<const simde__m128i*>(Host(base, a & ~0xFu))),
                               mask);
}
inline V Swap(V v) {  // a vector register's bytes as stvx writes them
  return simde_mm_shuffle_epi8(v, simde_mm_loadu_si128(reinterpret_cast<const simde__m128i*>(rex::ppc::VectorMaskL)));
}
inline simde__m128 Fv(V v) { return simde_mm_castsi128_ps(v); }
inline V Iv(simde__m128 v) { return simde_mm_castps_si128(v); }
// The arithmetic: the calls the generated code makes, with the operands in the instructions' order. Each gives the
// console's bits, its NaN included, so nothing here depends on the operand order a compiler picks.
using Console = rex::ppc::ScalarSingle;
inline V Mul(V a, V b) { return Iv(rex::ppc::VmxFloat::Multiply(Fv(a), Fv(b))); }  // vmulfp
inline V MulAdd(V a, V b, V c) {                                                  // vmaddfp
  return Iv(cod3::ConsoleVector::MultiplyAdd(Fv(a), Fv(b), Fv(c)));
}
#if defined(__x86_64__) || defined(_M_X64)
#define COD3_BLEND_NATIVE 1
inline V Dot(V a, V b) {  // vmsum4fp128
  return Iv(rex::ppc::XenonDotProduct::Dot4(Fv(a), Fv(b)));
}
inline uint32_t Elem(V v, int k) {  // element k in PPC order
  alignas(16) uint32_t t[4];
  simde_mm_store_si128(reinterpret_cast<simde__m128i*>(t), v);
  return t[3 - k];
}
inline V FromElems(uint32_t e0, uint32_t e1, uint32_t e2, uint32_t e3) {
  return simde_mm_set_epi32(int(e0), int(e1), int(e2), int(e3));
}
inline bool VecNaN(V v) {
  return simde_mm_movemask_epi8(simde_mm_cmpgt_epi32(simde_mm_and_si128(v, simde_mm_set1_epi32(0x7FFFFFFF)),
                                                     simde_mm_set1_epi32(0x7F800000))) != 0;
}

// The blend's result: the 16 bytes for out (as stored, guest byte order) and the caller's three words.
struct BlendResult {
  uint8_t out[16];
  uint32_t t_bits;
};

// 0x820A6A10 without writing anything; false: the game's code must run (see the header).
bool Blend(PPCFPSCRRegister& fp, uint8_t* base, uint32_t caller_r1, uint32_t a_addr, uint32_t b_addr, double t,
           BlendResult* r) {
  if (caller_r1 & 0xFu) return false;
  const V b = LoadV(base, b_addr), a = LoadV(base, a_addr);
  fp.enableFlushMode();
  const V dot = Dot(a, b);
  fp.disableFlushModeUnconditional();
  r->t_bits = FBits(t);
  double d = double(BitsF(Elem(dot, 0)));
  const double one = LdF(base, kA.one), zero = LdF(base, kA.zero);
  const double one_minus_t = Console::Subtract(one, t);
  const uint32_t w_zero = FBits(zero), w_one = FBits(one), w_a = FBits(one_minus_t);
  uint32_t w_b;
  if (!(std::isnan(d) || std::isnan(zero)) && d < zero) {  // the other hemisphere: b negated
    w_b = FBits(std::bit_cast<double>(std::bit_cast<uint64_t>(t) ^ 0x8000000000000000ull));
    d = std::bit_cast<double>(std::bit_cast<uint64_t>(d) ^ 0x8000000000000000ull);
  } else {
    fp.disableFlushMode();
    w_b = FBits(t);
  }
  V weights = FromElems(w_a, w_b, w_one, w_zero);  // r1-32: {1 - t, +-t, 1, 0}
  fp.disableFlushMode();
  if (!(std::isnan(d) || std::isnan(LdF(base, kA.lerp_from))) && d < LdF(base, kA.lerp_from)) {
    const double half = LdF(base, kA.half);
    double x;
    if (!(std::isnan(d) || std::isnan(half)) && d < half) {
      double f13 = Console::Multiply(d, d);
      const double f10 = LdF(base, kA.c[0]);
      const double f12 = Console::Multiply(f13, d);
      double f9 = LdF(base, kA.c[1]);
      const double f11 = Console::Multiply(f12, f13);
      f13 = Console::Multiply(f11, f13);
      f9 = Console::Multiply(f11, f9);
      const double f11b = LdF(base, kA.c[2]);
      f13 = Console::MultiplySubtract(f13, f10, f9);
      f13 = Console::NegativeMultiplySubtract(f12, f11b, f13);
      f13 = Console::Subtract(f13, d);
      x = Console::Add(f13, LdF(base, kA.c[3]));
    } else {
      fp.disableFlushMode();
      double f0 = Console::Subtract(one, d);
      const double f10 = LdF(base, kA.c[4]);
      f0 = Console::Multiply(f0, half);
      const double f9 = LdF(base, kA.c[5]);
      const double f8 = LdF(base, kA.c7);
      f0 = Console::SquareRoot(f0);
      double f13 = Console::Multiply(f0, f0);
      const double f7 = LdF(base, kA.c8);
      const double f12 = Console::Multiply(f13, f0);
      double f11 = Console::Multiply(f12, f13);
      f13 = Console::Multiply(f11, f13);
      f11 = Console::Multiply(f11, f7);
      f13 = Console::MultiplyAdd(f13, f10, f11);
      f13 = Console::MultiplyAdd(f12, f9, f13);
      x = Console::MultiplyAdd(f0, f8, f13);
    }
    fp.disableFlushMode();
    // The angle's odd powers times the weights, then a polynomial with the constant vector (16-aligned stack:
    // lvsl is the identity, so the stored single is splat).
    const V c = LoadV(base, kA.vec);
    const V c1 = simde_mm_shuffle_epi32(c, 0x55), c2 = simde_mm_shuffle_epi32(c, 0xAA);
    const V c3 = simde_mm_shuffle_epi32(c, 0xFF);
    const V xs = simde_mm_set1_epi32(int(FBits(x)));
    fp.enableFlushModeUnconditional();
    V v0 = Mul(weights, xs);
    V v13 = Mul(v0, v0);
    const V v12 = Mul(v13, v0);
    const V v11 = Mul(v13, v12);
    v13 = Mul(v13, v11);
    v0 = MulAdd(v13, c1, v0);
    v0 = MulAdd(v11, c2, v0);
    v0 = MulAdd(v12, c3, v0);
    fp.disableFlushModeUnconditional();
    double f0 = double(BitsF(Elem(v0, 2)));
    f0 = Console::Divide(one, f0);
    const V scale = simde_mm_set1_epi32(int(FBits(f0)));
    fp.enableFlushModeUnconditional();
    weights = Mul(v0, scale);
  }
  // 0x820A6C28: out = a x weight 0 + b x weight 1.
  const V w0 = simde_mm_shuffle_epi32(weights, 0xFF), w1 = simde_mm_shuffle_epi32(weights, 0xAA);
  fp.enableFlushMode();
  V out = Mul(a, w0);
  out = MulAdd(b, w1, out);
  simde_mm_storeu_si128(reinterpret_cast<simde__m128i*>(r->out), Swap(out));
  return true;
}

void BlendWrite(uint8_t* base, uint32_t caller_r1, uint32_t out, uint32_t a, uint32_t b, const BlendResult& r) {
  StW(base, caller_r1 + 36, b);
  StW(base, caller_r1 + 28, a);
  StW(base, caller_r1 + 44, r.t_bits);
  std::memcpy(Host(base, out & ~0xFu), r.out, 16);
}

// 0x820A6E50 -> f1 (as a double holding the single); false: the game's code must run.
bool Cofactor(PPCFPSCRRegister& fp, uint8_t* base, uint32_t m, int32_t row, int32_t col, double* f1) {
  if (row < 0 || row > 3 || col < 0 || col > 3) return false;
  // Flush off before the copies, as the code's first lfs/stfs (a denormal copied with DAZ on would be 0). The
  // game's code, if it runs instead, switches it off first too.
  fp.disableFlushMode();
  uint32_t s[3][4];
  int out_row = 0;
  for (int i = 0; i < 4; ++i) {
    if (i == row) continue;
    int k = 0;
    for (int j = 0; j < 4; ++j) {
      if (j == col) continue;
      const uint32_t w = LdW(base, m + 16 * i + 4 * j);
      s[out_row][k++] = FBits(double(BitsF(w)));
    }
    ++out_row;
  }
  auto e = [&](int r, int c) { return double(BitsF(s[r][c])); };
  const double sign = Rs(double(int64_t(((row ^ col) & 1) ? -1 : 1)));
  const double f6 = Console::Multiply(e(2, 2), e(1, 1));
  const double f3 = Console::Multiply(e(1, 1), e(0, 2));
  const double f0a = Console::Multiply(e(2, 2), e(1, 0));
  const double f5 = Console::Multiply(e(2, 1), e(1, 0));
  const double f12 = Console::Multiply(e(2, 1), e(1, 2));
  const double f4 = Console::Multiply(e(1, 2), e(2, 0));
  double f11 = Console::Multiply(f6, e(0, 0));
  f11 = Console::MultiplyAdd(f5, e(0, 2), f11);
  f11 = Console::MultiplyAdd(f4, e(0, 1), f11);
  f11 = Console::NegativeMultiplySubtract(f3, e(2, 0), f11);
  const double f13 = Console::NegativeMultiplySubtract(f12, e(0, 0), f11);
  const double f0 = Console::NegativeMultiplySubtract(f0a, e(0, 1), f13);
  *f1 = Console::Multiply(f0, sign);
  return true;
}

}  // namespace cod3_blend

#if !defined(COD3_BLEND_HOST_TEST)

REX_EXTERN(__imp__sub_820A6A10);  // quaternion blend (cod3mp: sub_820B5CD8)
REX_EXTERN(__imp__sub_820A6E50);  // cofactor (cod3mp: sub_820B6128)

namespace cod3_blend {
namespace {
constexpr uint64_t kChecks = 64, kSpotEvery = 2048;
std::atomic<uint64_t> g_calls[2], g_native[2], g_checked[2], g_guest[2];
std::atomic<bool> g_off{false};
constexpr const char* kName[2] = {"quaternion blend", "cofactor"};

bool Checking(int f) {
  const uint64_t n = g_calls[f].fetch_add(1, std::memory_order_relaxed);
  return n < kChecks || n % kSpotEvery == 0 || REXCVAR_GET(cod3_native_blend_check_all);
}
void Differs(int f) {
  g_off.store(true, std::memory_order_relaxed);
  REXLOG_ERROR("cod3: native {} differs from the game's code; the game's code runs both from now on", kName[f]);
}
void Report() {
  for (int f = 0; f < 2; ++f)
    REXLOG_INFO("cod3: native {}: {} calls, {} native, {} compared, {} by the game's code{}", kName[f],
                g_calls[f].load(), g_native[f].load(), g_checked[f].load(), g_guest[f].load(),
                g_off.load() ? " (native off after a difference)" : "");
}
void ReportCommand(std::string_view) { Report(); }
// The in-binary self-test (thread2 1201b BL1, as nglListAddMesh's): once, on the first call of either function
// (both are pure: they write only their output and the caller's parameter words, here all in scratch memory),
// 512 cases each run natively and through the translated body on inputs full of NaNs (quiet and signalling,
// both signs, colliding payloads), infinities, -0, denormals and the smallest normal, flush on and off at
// entry; every written byte, f1 and the flush mode left are compared. One log line; a difference switches the
// native code off for the session. Until it has run, the first call runs translated.
constexpr int kSelfTestCases = 512;
std::atomic<int> g_self{0};  // 0 not run, 1 running, 2 done

uint32_t SelfValue(uint64_t& x, int k) {
  x ^= x << 13;
  x ^= x >> 7;
  x ^= x << 17;
  const uint32_t r = uint32_t(x >> 11), sign = (r & 1) ? 0x80000000u : 0u, payload = 1u + ((r >> 3) & 0x3FFFFEu);
  switch ((r >> 25) % 10) {
    case 0: return sign | 0x7FC00000u | payload;
    case 1: return (sign | 0x7F800000u | payload) & ~0x00400000u;
    case 2: return sign | 0x7F800000u;
    case 3: return sign;
    case 4: return sign | (payload & 0x7FFFFFu);
    case 5: return sign | 0x00800000u;
    case 6: return sign | 0x7FC00000u | uint32_t(k);
    default: return std::bit_cast<uint32_t>(float(int32_t(r % 2001) - 1000) / 1000.0f);
  }
}

void SelfTest(PPCContext& ctx, uint8_t* base) {
  int expected = 0;
  if (!g_self.compare_exchange_strong(expected, 1)) return;
  auto* mem = rex::system::kernel_state()->memory();
  const uint32_t s = mem ? mem->SystemHeapAlloc(0x4000) : 0;
  if (!s) {
    g_off.store(true);
    REXLOG_WARN("cod3: native blend self-test: no scratch memory; native off");
    g_self.store(2);
    return;
  }
  const uint32_t a = s, b = s + 0x10, out = s + 0x20, m = s + 0x40, stack = s + 0x3000;  // stack: 16-aligned
  const uint32_t csr = ctx.fpscr.getcsr(), cached = ctx.fpscr.csr;
  const uint32_t mask = uint32_t(PPCFPSCRRegister::FlushMask);
  uint64_t x = 0xC0D3B1E7D5EEDull;
  int differ = 0, first = -1;
  for (int k = 0; k < kSelfTestCases; ++k) {
    for (uint32_t w = 0; w < 0x80; w += 4) StW(base, s + w, SelfValue(x, k));
    const double t = double(BitsF(SelfValue(x, k)));
    const bool flush = k & 1;
    uint8_t start[0x80], caller[24];
    std::memcpy(start, Host(base, s), 0x80);
    std::memcpy(caller, Host(base, stack + 28), 24);
    auto prepare = [&] {
      std::memcpy(Host(base, s), start, 0x80);
      std::memcpy(Host(base, stack + 28), caller, 24);
      if (flush) ctx.fpscr.enableFlushModeUnconditional(); else ctx.fpscr.disableFlushModeUnconditional();
    };
    uint8_t native[48], game[48];
    // The blend.
    prepare();
    BlendResult r;
    PPCContext g = ctx;
    bool ok = Blend(ctx.fpscr, base, stack, a, b, t, &r);
    if (ok) BlendWrite(base, stack, out, a, b, r);
    std::memcpy(native, Host(base, out), 16);
    std::memcpy(native + 16, Host(base, stack + 28), 20);
    const uint32_t fn = (ctx.fpscr.getcsr() & mask) | (uint32_t(ctx.fpscr.csr) & mask) << 1;
    prepare();
    g.r1.u64 = stack;
    g.r3.u64 = out;
    g.r4.u64 = a;
    g.r5.u64 = b;
    g.f1.f64 = t;
    __imp__sub_820A6A10(g, base);
    ctx.fpscr.csr = g.fpscr.csr;
    std::memcpy(game, Host(base, out), 16);
    std::memcpy(game + 16, Host(base, stack + 28), 20);
    const uint32_t fg = (ctx.fpscr.getcsr() & mask) | (uint32_t(ctx.fpscr.csr) & mask) << 1;
    bool same = !ok || (std::memcmp(native, game, 36) == 0 && fn == fg);
    // The cofactor.
    prepare();
    double f1 = 0;
    const int32_t row = k % 4, col = (k / 4) % 4;
    ok = Cofactor(ctx.fpscr, base, m, row, col, &f1);
    const uint32_t cn = (ctx.fpscr.getcsr() & mask) | (uint32_t(ctx.fpscr.csr) & mask) << 1;
    prepare();
    g = ctx;
    g.r1.u64 = stack;
    g.r3.u64 = m;
    g.r4.s64 = row;
    g.r5.s64 = col;
    __imp__sub_820A6E50(g, base);
    ctx.fpscr.csr = g.fpscr.csr;
    const uint32_t cg = (ctx.fpscr.getcsr() & mask) | (uint32_t(ctx.fpscr.csr) & mask) << 1;
    same = same && (!ok || (std::bit_cast<uint64_t>(f1) == std::bit_cast<uint64_t>(g.f1.f64) && cn == cg));
    if (!same) {
      if (first < 0) first = k;
      ++differ;
    }
  }
  ctx.fpscr.csr = cached;
  ctx.fpscr.setcsr(csr);
  mem->SystemHeapFree(s);
  if (differ) {
    g_off.store(true);
    REXLOG_ERROR("cod3: native blend self-test: {} cases, {} differences (first: case {}); native off",
                 kSelfTestCases, differ, first);
  } else {
    REXLOG_INFO("cod3: native blend self-test: {} cases, 0 differences", kSelfTestCases);
  }
  g_self.store(2);
}

}  // namespace
}  // namespace cod3_blend

REXCVAR_DEFINE_COMMAND_ARGS(cod3_native_blend_report, cod3_blend::ReportCommand, "cod3/Performance",
                            "cod3_native_blend_report: native quaternion blend / cofactor counts, to the log");

// [native1201] 2026-12-01 the blend self-test's entry, for the level-load sequence (after addmesh's). With the
// switch off nothing is marked done: the test stays due (the next level load, or the first call with it on).
extern "C" void cod3_blend_self_test(PPCContext& ctx, uint8_t* base) {
  if (REXCVAR_GET(cod3_native_blend)) cod3_blend::SelfTest(ctx, base);
}

// [native1201] 2026-12-01 quaternion blend.
REX_HOOK_RAW(sub_820A6A10) {
  using namespace cod3_blend;
  if (g_self.load(std::memory_order_relaxed) != 2) {
    SelfTest(ctx, base);
    __imp__sub_820A6A10(ctx, base);  // (this call: translated)
    return;
  }
  const uint32_t out = ctx.r3.u32, a = ctx.r4.u32, b = ctx.r5.u32, r1 = ctx.r1.u32;
  BlendResult r;
  if (cod3::native_capture::Want(cod3::native_capture::kBlend)) {  // the read set
    cod3::native_capture::Record rec(cod3::native_capture::kBlend, ctx, base);
    rec.AddBlock(a);
    rec.AddBlock(b);
    rec.AddBlock(out);
    for (const uint32_t c : {kA.one, kA.zero, kA.half, kA.lerp_from, kA.c[0], kA.c[1], kA.c[2], kA.c[3], kA.c[4],
                             kA.c[5], kA.c7, kA.c8})
      rec.Add(c, 4);
    rec.AddBlock(kA.vec);
    rec.Add(r1 - 64, 112);  // its scratch below the stack pointer and the caller's words it writes
  }
  if (!REXCVAR_GET(cod3_native_blend) || g_off.load(std::memory_order_relaxed) ||
      !Blend(ctx.fpscr, base, r1, a, b, ctx.f1.f64, &r)) {
    g_guest[0].fetch_add(1, std::memory_order_relaxed);
    __imp__sub_820A6A10(ctx, base);
    return;
  }
  if (Checking(0)) {
    __imp__sub_820A6A10(ctx, base);
    g_checked[0].fetch_add(1, std::memory_order_relaxed);
    if (std::memcmp(Host(base, out & ~0xFu), r.out, 16) != 0 || LdW(base, r1 + 28) != a ||
        LdW(base, r1 + 36) != b || LdW(base, r1 + 44) != r.t_bits)
      Differs(0);
    return;
  }
  BlendWrite(base, r1, out, a, b, r);
  g_native[0].fetch_add(1, std::memory_order_relaxed);
}

// [native1201] 2026-12-01 matrix cofactor.
REX_HOOK_RAW(sub_820A6E50) {
  using namespace cod3_blend;
  if (g_self.load(std::memory_order_relaxed) != 2) {
    SelfTest(ctx, base);
    __imp__sub_820A6E50(ctx, base);
    return;
  }
  double f1 = 0;
  if (cod3::native_capture::Want(cod3::native_capture::kCofactor)) {
    cod3::native_capture::Record rec(cod3::native_capture::kCofactor, ctx, base);
    rec.Add(ctx.r3.u32, 64);
  }
  if (!REXCVAR_GET(cod3_native_blend) || g_off.load(std::memory_order_relaxed) ||
      !Cofactor(ctx.fpscr, base, ctx.r3.u32, ctx.r4.s32, ctx.r5.s32, &f1)) {
    g_guest[1].fetch_add(1, std::memory_order_relaxed);
    __imp__sub_820A6E50(ctx, base);
    return;
  }
  if (Checking(1)) {
    __imp__sub_820A6E50(ctx, base);
    g_checked[1].fetch_add(1, std::memory_order_relaxed);
    if (std::bit_cast<uint64_t>(ctx.f1.f64) != std::bit_cast<uint64_t>(f1)) Differs(1);
    return;
  }
  ctx.f1.f64 = f1;
  g_native[1].fetch_add(1, std::memory_order_relaxed);
}

#endif  // !COD3_BLEND_HOST_TEST

#else  // not x86-64: nothing is hooked; the blend and the cofactor stay translated
}  // namespace cod3_blend
#if !defined(COD3_BLEND_HOST_TEST)
extern "C" void cod3_blend_self_test(PPCContext&, uint8_t*) {}  // (the level load calls it on every target)
#endif
#endif  // COD3_BLEND_NATIVE
