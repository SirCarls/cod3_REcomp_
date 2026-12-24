// cod3 - [claude-9b] 2026-10-27 animation clocks that ran with the frame rate (owner 2026-10-27 03:57: "grass
// animations ... seem to be running fast, same goes for water and various other effects"), both programs.
// dev/agents/claude-9b-think/FINDINGS-ANIMSPEED.md and FINDINGS-WORLDCLOCK.md.
//
// The world's own clock (scene time, material parameter 0x19) is real time at any frame rate. Two others are not:
//  - ngl's fallback scene time (HUD, menus, the front end, the loading screen: scenes without a time of their own) is
//    the vblank count snapshot x 16.67 ms (0x8214F2A0), and the guest's vblank runs at guest_vblank_rate (1000 a
//    second here), so it ran 16.7 times fast. cod3_fix_ui_clock: after BeginNextFrame copies the count into the
//    snapshot, the snapshot is replaced with real time in 1/60 s (1/50 in 50 Hz modes). Only BeginNextFrame writes the
//    snapshot and only 0x8214F2A0 reads it, so nothing else changes (the count itself, which the vblank thread
//    increments, is left alone; nothing paces or waits on it).
//  - Material parameter 0x18 is ngl's frame counter: a shader that animates from it steps once per drawn frame.
//    cod3_fix_frame_param: the material parameter writer's 0x18 entries get a 60 Hz frame number instead (the counter
//    itself, ngl's cache stamp, is left alone). Off until a run shows which materials use it (cod3_debug_anim_clock).

#include "game/anim_clock.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/ppc.h>  // [clocksweep] CLOCKALIGN 4: simde and the FPU's flush mode, as the generated code

#include "game/guest.h"
#include "game/server_step.h"  // [thread2 clockalign] DrawInstantMs

REXCVAR_DEFINE_BOOL(cod3_fix_ui_clock, true, "cod3/Video",
                    "HUD, menu and loading-screen animations at their real speed (the game's fallback animation "
                    "clock counted the emulated display's 1000 Hz vblanks as 60 Hz ones); off: 16.7 times fast, as "
                    "before")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_fix_frame_param, false, "cod3/Video",
                    "Materials that animate by the frame number step 60 times a second at any frame rate (material "
                    "parameter 0x18); off: once per drawn frame, as the game does")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [thread2 clockalign] 2026-12-07 (owner: "I see trees and skeletons mis-align ... an update clock mis-match";
// helpers/clockalign/CLOCKALIGN.md). The world scene's time (0x82909D50, the scene's +0x41C, the material time 0x19:
// the grass and foliage sway, water, sky, the objective glow's pulse) is the sum of Com_Frame's whole milliseconds, one
// add per drawn frame in RE_BeginFrame (0x820CF548; cod3mp 0x820E1A70): the frame's start, whole ms. Everything the
// game moves (soldiers, their bones, vehicles, the camera's scripted and linked modes) is drawn at another moment: one
// update behind, between the last two updates by Back(), with the part of a millisecond the game didn't count. On (the
// default): the scene time moves with that moment (server_step::DrawInstantMs), so every drawn part of a frame shares
// one time; off: the game's sum, as before (the proof switch). Never moves it back; a jump over 250 ms (a load, a
// hitch) or a frame with no such moment (paused, menus, cod3_server_hz 0, a cod3mp client) keeps the game's step and
// starts again from there. One for the whole screen, as the game's (every split-screen view's scene shares it).
REXCVAR_DEFINE_BOOL(cod3_scene_time_draw_instant, true, "cod3/Video",
                    "The world's shader time (sway, water, sky, glow pulses) runs at the same moment the moving "
                    "things and bones are drawn at (between the game's updates); off: the sum of each drawn frame's "
                    "whole milliseconds, as the game does")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_INT32(cod3_debug_clock_align, 0, "cod3",
                     "Debug: for this many drawn frames (-1 every frame), one 'ca1' line a frame: Com_Frame's step, "
                     "the scene time's step taken, the draw moment (ms, -1 none), the world scene time before and "
                     "after (s)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native thread2 clocksweep] 2026-12-08 CLOCKALIGN 4 (helpers/clockalign/CLOCKALIGN.md section 1 item 4,
// CLOCKSWEEP.md 8.5). The campaign's 0x8253C8A8 sets an entity on a moving surface (its base +0x20..+0x28 and origin
// +0x150..+0x158) from 0x820CEEF0, the surface's height at (x, y): four waves summed, read at the world scene time
// 0x82909D50. That runs inside the game's updates (G-side: 0x82560000's callers and 0x82541DE8), but the scene time
// is the last drawn frame's, so on a frame with two updates both read one time and the entity holds then jumps. On
// (the default, with cod3_scene_time_draw_instant's lock): inside a fixed update the height is worked out natively with
// the same arithmetic as the game's, at the scene time of that update's end (the lock's base + TickEnd / 1000), the
// moment the update stands for; the drawn waves are at the draw moment on that same lock, so entity and water agree.
// Nothing is written in guest memory but what the game's own caller writes (the scene time is not touched). Off, or
// outside an update, or with no lock: the game's code, as before. The first calls are checked: the port at the game's
// own scene time against the game's code, bit for bit; a difference keeps the game's result for the session. Campaign
// only (cod3mp's twin is not read yet). One for the whole screen (game state, one for every view).
// [clocksweep pass 5b] 2026-12-08 DEFAULT OFF: not draw-side. 0x820CEEF0's only caller 0x8253C8A8 is called from
// G_RunMover (0x8256A460), G_RunFrameForEntity (0x8256C010) and 0x82541DE8 (which then calls SV_LinkEntity), for
// entities with flag +0x278 & 0x20000000; it writes the entity's trajectory base +0x20..+0x28 (sent in snapshots) and
// its current origin +0x150..+0x158 (linking, collision). That is server state, so on it would change what the game
// simulates. Kept for study only; the fix to make is draw-side (CLOCKSWEEP.md 8.5).
REXCVAR_DEFINE_BOOL(cod3_wave_height_at_update, false, "cod3",
                    "Study only (changes the game's own state): things placed on moving water in a game update use "
                    "that update's moment; off (the default): the last drawn frame's, as the game does")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_debug_wave_height, false, "cod3",
                    "Debug: a 'wv1' line a second: wave height calls in updates, at the update's moment, checked "
                    "against the game's code, mismatches, and the largest height change the moment made")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_debug_anim_clock, false, "cod3",
                    "Log once a second how far the game's animation clocks moved against real time (the frame "
                    "seconds, the world scene's time, the frame counter, the fallback clock) and how many material "
                    "parameters of the frame-number and time kinds were written");

namespace {

namespace g = cod3::guest;
using Clock = std::chrono::steady_clock;

#if defined(COD3_MP)
constexpr uint32_t kFrameCounter = 0x82A8C1A0;     // ngl's frame counter (material parameter 0x18)
constexpr uint32_t kVblankSnapshot = 0x82A8C1A8;   // the vblank count at frame start (fallback scene time)
constexpr uint32_t kFifty = 0x82A8C1D9;            // byte: 50 Hz mode (20 ms a vblank)
constexpr uint32_t kFrameSeconds = 0x825FEBE0;     // Com_Frame's seconds this frame (float)
constexpr uint32_t kWorldListTime = 0x82A869E0;    // the world scene's time, summed by RE_BeginFrame (float)
#else
constexpr uint32_t kFrameCounter = 0x8290F28C;
constexpr uint32_t kVblankSnapshot = 0x8290F294;
constexpr uint32_t kFifty = 0x8290F2C5;
constexpr uint32_t kFrameSeconds = 0x825F4E14;
constexpr uint32_t kWorldListTime = 0x82909D50;
#endif
constexpr uint32_t kParamFrameNumber = 0x18;
constexpr uint32_t kParamTime = 0x19;
constexpr uint32_t kParamList = 0x30;     // the writer's r3 + 0x30: the first entry
constexpr uint32_t kParamNext = 0x0C;     // an entry: the next one,
constexpr uint32_t kParamType = 0x10;     //   its type,
constexpr uint32_t kParamDest = 0x14;     //   where its value goes (a u32)
constexpr int kMaxParams = 256;

const Clock::time_point g_epoch = Clock::now();
std::atomic<uint64_t> g_frame_params{0}, g_time_params{0};

double RealSeconds() { return std::chrono::duration<double>(Clock::now() - g_epoch).count(); }
bool Valid(uint32_t p) { return p >= 0x10000 && (p & 3) == 0; }

// The debug log's running sums, since its last line.
struct Sums {
  bool started = false;
  double real0 = 0, frame_seconds = 0;
  float world0 = 0;
  uint32_t counter0 = 0, snapshot0 = 0;
  uint64_t frames = 0;
} g_sums;

void DebugLine(uint8_t* base) {
  const double now = RealSeconds();
  const float world = g::ReadF32(base, kWorldListTime);
  const uint32_t counter = g::ReadU32(base, kFrameCounter);
  const uint32_t snapshot = g::ReadU32(base, kVblankSnapshot);
  Sums& s = g_sums;
  if (!s.started) {
    s = Sums{true, now, 0, world, counter, snapshot, 0};
    return;
  }
  ++s.frames;
  s.frame_seconds += g::ReadF32(base, kFrameSeconds);
  if (now - s.real0 < 1.0) return;
  const double real = now - s.real0;
  const double ms_per_vblank = g::ReadU8(base, kFifty) ? 20.0 : 1000.0 / 60.0;
  REXLOG_INFO("cod3: animation clocks over {:.2f} s of real time, {} frames: frame seconds {:.2f}, world scene time "
              "{:.2f}, frame counter +{} ({:.1f} a second), fallback clock {:.2f} s; material parameters a frame: "
              "frame number {:.1f}, time {:.1f}",
              real, s.frames, s.frame_seconds, world - s.world0, counter - s.counter0,
              (counter - s.counter0) / real, (snapshot - s.snapshot0) * ms_per_vblank / 1000.0,
              double(g_frame_params.exchange(0)) / double(s.frames), double(g_time_params.exchange(0)) / double(s.frames));
  s = Sums{true, now, 0, world, counter, snapshot, 0};
}

// After the material parameter writer: its frame-number entries (counted, and with cod3_fix_frame_param written as a
// 60 Hz frame number) and its time entries (counted).
void AfterParams(uint8_t* base, uint32_t ctx_ptr) {
  const bool fix = REXCVAR_GET(cod3_fix_frame_param);
  const bool debug = REXCVAR_GET(cod3_debug_anim_clock);
  if (!(fix || debug) || !Valid(ctx_ptr)) return;
  const uint32_t frame60 = static_cast<uint32_t>(std::floor(RealSeconds() * 60.0));
  uint32_t entry = g::ReadU32(base, ctx_ptr + kParamList);
  for (int i = 0; i < kMaxParams && Valid(entry); ++i, entry = g::ReadU32(base, entry + kParamNext)) {
    const uint32_t type = g::ReadU32(base, entry + kParamType);
    if (type == kParamFrameNumber) {
      if (debug) g_frame_params.fetch_add(1, std::memory_order_relaxed);
      const uint32_t dest = g::ReadU32(base, entry + kParamDest);
      if (fix && Valid(dest)) g::WriteU32(base, dest, frame60);
    } else if (type == kParamTime && debug) {
      g_time_params.fetch_add(1, std::memory_order_relaxed);
    }
  }
}

// [thread2 clockalign] the world scene time's lock to the draw moment: scene time = base + moment / 1000
struct SceneLock {
  bool locked = false;
  double base_s = 0.0;
} g_scene_lock;
int32_t g_align_lines_left = 0, g_align_lines_asked = 0;
// the last frame's, for cod3::anim_clock::LastSceneMoment (written on the game thread, read by the native side's trace)
std::atomic<uint64_t> g_moment_frame{0};
std::atomic<double> g_moment_ms{-1.0}, g_moment_scene_s{0.0};

// The step (s) RE_BeginFrame adds to the world scene time this frame, given the game's (Com_Frame's msec / 1000).
double SceneStep(uint8_t* base, double game_s) {
  double moment = -1.0;
  const bool have = cod3::server_step::DrawInstantMs(&moment);
  const double current = g::ReadF32(base, kWorldListTime);
  double step = game_s;
  if (!REXCVAR_GET(cod3_scene_time_draw_instant) || !have || !(game_s > 0.0) || !std::isfinite(current)) {
    g_scene_lock.locked = false;  // the game's step; locked again at the next frame that has a moment
  } else if (!g_scene_lock.locked) {
    g_scene_lock = SceneLock{true, current + game_s - moment * 0.001};
  } else {
    const double target = g_scene_lock.base_s + moment * 0.001;
    const double delta = target - current;
    if (delta > 0.25 || delta < -0.25) {
      g_scene_lock = SceneLock{true, current + game_s - moment * 0.001};  // a jump: start again from here
    } else {
      step = std::max(delta, 0.0);  // never back (Back()'s +-1 ms at an update's end without the steady delay)
    }
  }
  g_moment_ms.store(have ? moment : -1.0, std::memory_order_relaxed);
  g_moment_scene_s.store(double(float(current + step)), std::memory_order_relaxed);
  g_moment_frame.fetch_add(1, std::memory_order_release);
  const int32_t asked = REXCVAR_GET(cod3_debug_clock_align);
  if (asked != g_align_lines_asked) g_align_lines_left = g_align_lines_asked = asked;
  if (g_align_lines_left != 0) {
    if (g_align_lines_left > 0) --g_align_lines_left;
    REXLOG_INFO("cod3: ca1 {} {:.3f} {:.3f} {:.3f} {:.6f} {:.6f}", g_moment_frame.load(std::memory_order_relaxed),
                game_s * 1000.0, step * 1000.0, have ? moment : -1.0, current, float(current + step));
  }
  return step;
}

}  // namespace

namespace cod3::anim_clock {

SceneMoment LastSceneMoment() {
  SceneMoment m;
  m.frame = g_moment_frame.load(std::memory_order_acquire);
  m.moment_ms = g_moment_ms.load(std::memory_order_relaxed);
  m.scene_s = g_moment_scene_s.load(std::memory_order_relaxed);
  return m;
}

void AfterBeginNextFrame(uint8_t* base) {
  if (REXCVAR_GET(cod3_fix_ui_clock)) {
    const double hz = g::ReadU8(base, kFifty) ? 50.0 : 60.0;
    g::WriteU32(base, kVblankSnapshot, static_cast<uint32_t>(std::floor(RealSeconds() * hz)));
  }
  if (REXCVAR_GET(cod3_debug_anim_clock)) DebugLine(base);
  else g_sums.started = false;
}

}  // namespace cod3::anim_clock

// The material parameter writer (campaign 0x82141D40, cod3mp 0x82159AF8; r3: the draw's parameter context).
#if defined(COD3_MP)
REX_EXTERN(__imp__sub_82159AF8);
REX_HOOK_RAW(sub_82159AF8) {
  const uint32_t params = ctx.r3.u32;
  __imp__sub_82159AF8(ctx, base);
  AfterParams(base, params);
}
#else
REX_EXTERN(__imp__sub_82141D40);
REX_HOOK_RAW(sub_82141D40) {
  const uint32_t params = ctx.r3.u32;
  __imp__sub_82141D40(ctx, base);
  AfterParams(base, params);
}
#endif

// [thread2 clockalign] 2026-12-07 RE_BeginFrame's add to the world scene time (campaign 0x820CF548, cod3mp 0x820E1A70:
// f1 = Com_Frame's seconds; scene time += f1, and the scene's +0x41C = it): the step SceneStep chooses instead. The
// game's own float add stays, so with the lock the result is the float nearest base + moment.
#if defined(COD3_MP)
REX_EXTERN(__imp__sub_820E1A70);
REX_HOOK_RAW(sub_820E1A70) {
  ctx.f1.f64 = SceneStep(base, ctx.f1.f64);
  __imp__sub_820E1A70(ctx, base);
}
#else
REX_EXTERN(__imp__sub_820CF548);
REX_HOOK_RAW(sub_820CF548) {
  ctx.f1.f64 = SceneStep(base, ctx.f1.f64);
  __imp__sub_820CF548(ctx, base);
}
#endif

// ---------------------------------------------------------------------------------------------------------------------
// [rexglue-native thread2 clocksweep] 2026-12-08 CLOCKALIGN 4: 0x820CEEF0, the moving surface's height, natively
// ---------------------------------------------------------------------------------------------------------------------
#if !defined(COD3_MP)
// No contraction into fma: the generated code's separate roundings are the result.
#if defined(__clang__)
#pragma clang fp contract(off)
#endif
namespace {

// Addresses (campaign; generated code cod3_recomp.72.cpp sub_820CEEF0 and sub_820A44C8, decomp 820C0000.c).
constexpr uint32_t kWaveTable = 0x829099F0;   // + index x 208: one surface's waves (+0 its base height, then vectors)
constexpr uint32_t kWaveStride = 208;
constexpr uint32_t kWaveConsts = 0x82001400;  // r31: masks and the sine's coefficients (+0 .. +192), +64 a float
constexpr uint32_t kWaveScaleA = 0x8207C748;  // float: the phase scale of the first step
constexpr uint32_t kWaveScaleB = 0x820014DC;  // float: the phase scale of the last step
constexpr uint32_t kSinOffsetA = 0x8207CAB0;  // sub_820A44C8: its two offsets (sine, cosine lanes)
constexpr uint32_t kSinOffsetB = 0x82062C54;
constexpr uint32_t kSinConsts = 0x82065600;   // its mask, then +0x110.. its scale, steps and coefficients

using V = simde__m128;
// A guest vector as lvx128 leaves it (element 0 in lane 3), its bits as they are.
V Ld(uint8_t* base, uint32_t a) {
  return simde_mm_castsi128_ps(simde_mm_set_epi32(int32_t(g::ReadU32(base, a)), int32_t(g::ReadU32(base, a + 4)),
                                                  int32_t(g::ReadU32(base, a + 8)), int32_t(g::ReadU32(base, a + 12))));
}
V Set(float e0, float e1, float e2, float e3) { return simde_mm_set_ps(e0, e1, e2, e3); }
float El(V v, int i) {  // element i
  alignas(16) float h[4];
  simde_mm_store_ps(h, v);
  return h[3 - i];
}
V AndC(V a, V b) {  // vandc: a & ~b
  return simde_mm_castsi128_ps(simde_mm_andnot_si128(simde_mm_castps_si128(b), simde_mm_castps_si128(a)));
}
V Xor(V a, V b) {
  return simde_mm_castsi128_ps(simde_mm_xor_si128(simde_mm_castps_si128(a), simde_mm_castps_si128(b)));
}
// vmaddfp a x b + c and vnmsubfp -(a x b - c), each lane rounded once with the VMX NaN and NJ handling: the SDK
// functions the generated code calls since patch 0359 (operands vA, vC, vB). Mul-then-add rounded twice and
// differed from the PS3 in 2,632 of 6,500 vmaddfp cases (native1201 F-hotspots/ORACLE.md). [native1201]
V Madd(V a, V b, V c) {
  alignas(16) float fa[4], fb[4], fc[4], fd[4];
  simde_mm_store_ps(fa, a); simde_mm_store_ps(fb, b); simde_mm_store_ps(fc, c);
  rex::ppc::VectorMultiplyAdd(fd, fa, fb, fc);
  return simde_mm_load_ps(fd);
}
V Nmsub(V a, V b, V c) {
  alignas(16) float fa[4], fb[4], fc[4], fd[4];
  simde_mm_store_ps(fa, a); simde_mm_store_ps(fb, b); simde_mm_store_ps(fc, c);
  rex::ppc::VectorNegativeMultiplySubtract(fd, fa, fb, fc);
  return simde_mm_load_ps(fd);
}
// vrefp: the hardware's reciprocal estimate bit for bit, as the generated code since patch 0365 (1/x before).
V Refp(V x) { return rex::ppc::VectorReciprocalEstimate(x); }

// The game's sine step (both functions end the same way): -|a| scaled, its distance to the next whole number, folded,
// then an odd polynomial to the 9th power. scale/b/c at k+off, coefficients x^1..x^9 at the five next vectors.
V SinSteps(uint8_t* base, V a, V mask, V scale, V b, V c, uint32_t k1, uint32_t k3, uint32_t k5, uint32_t k7,
           uint32_t k9) {
  V v = Xor(AndC(a, mask), mask);
  v = rex::ppc::VmxFloat::Multiply(v, scale);
  const V up = simde_mm_round_ps(v, SIMDE_MM_FROUND_TO_POS_INF | SIMDE_MM_FROUND_NO_EXC);
  v = rex::ppc::VmxFloat::Subtract(up, v);
  v = rex::ppc::VmxFloat::Subtract(v, b);
  v = AndC(v, mask);
  const V x = rex::ppc::VmxFloat::Subtract(v, c);
  const V x2 = rex::ppc::VmxFloat::Multiply(x, x);
  const V x4 = rex::ppc::VmxFloat::Multiply(x2, x2);
  const V x3 = rex::ppc::VmxFloat::Multiply(x, x2);
  const V x5 = rex::ppc::VmxFloat::Multiply(x, x4);
  const V x7 = rex::ppc::VmxFloat::Multiply(x3, x4);
  V acc = rex::ppc::VmxFloat::Multiply(rex::ppc::VmxFloat::Multiply(x5, x4), Ld(base, k9));
  acc = Madd(x7, Ld(base, k7), acc);
  acc = Madd(x5, Ld(base, k5), acc);
  acc = Madd(x3, Ld(base, k3), acc);
  return Madd(x, Ld(base, k1), acc);
}

// sub_820A44C8: in + {A, B, A, B} through the sine step (sine and cosine of each pair).
V SinCos(uint8_t* base, V in) {
  const float oa = g::ReadF32(base, kSinOffsetA), ob = g::ReadF32(base, kSinOffsetB);
  const V k = Ld(base, kSinConsts);
  return SinSteps(base, rex::ppc::VmxFloat::Add(in, Set(oa, ob, oa, ob)), k, Ld(base, kSinConsts + 0x110),
                  Ld(base, kSinConsts + 0x120), Ld(base, kSinConsts + 0x130), kSinConsts + 0x140, kSinConsts + 0x150,
                  kSinConsts + 0x160, kSinConsts + 0x170, kSinConsts + 0x180);
}

// sub_820CEEF0(f1 x, f2 y, r3 index) with the scene time `t` in place of its one read of 0x82909D50. Reads guest
// memory only. The flush mode as the generated code: on for the vector steps, off for the single adds and at the end.
float WaveHeight(PPCContext& ctx, uint8_t* base, float x, float y, uint32_t index, float t) {
  auto& fp = ctx.fpscr;
  const uint32_t w = kWaveTable + index * kWaveStride;
  const uint32_t k = kWaveConsts;
  const float k64 = g::ReadF32(base, k + 64), scale_a = g::ReadF32(base, kWaveScaleA);
  fp.enableFlushModeUnconditional();
  const V a = rex::ppc::VmxFloat::Multiply(rex::ppc::VmxFloat::Multiply(Ld(base, w + 112), simde_mm_set1_ps(k64)), simde_mm_set1_ps(scale_a));
  const float a0 = El(a, 0), a1 = El(a, 1), a2 = El(a, 2), a3 = El(a, 3);
  const V s1 = SinCos(base, Set(a0, a0, a1, a1));
  const V s2 = SinCos(base, Set(a2, a2, a3, a3));
  const V k0 = Ld(base, k), k16 = Ld(base, k + 16), k32 = Ld(base, k + 32), k48 = Ld(base, k + 48);
  const V w128 = simde_mm_max_ps(Ld(base, w + 128), k32), w144 = simde_mm_max_ps(Ld(base, w + 144), k32);
  const V r128e = Refp(w128), r144e = Refp(w144);  // vrefp
  const V r128 = rex::ppc::VmxFloat::Multiply(Nmsub(r128e, w128, k48), r128e);
  const V r144 = rex::ppc::VmxFloat::Multiply(Nmsub(r144e, w144, k48), r144e);
  const V xy = Set(x, y, x, y);
  const V w160 = Ld(base, w + 160), w192 = Ld(base, w + 192);
  const V lo = simde_mm_max_ps(simde_mm_round_ps(w160, SIMDE_MM_FROUND_TO_NEAREST_INT | SIMDE_MM_FROUND_NO_EXC), k16);
  const V near192 = simde_mm_round_ps(w192, SIMDE_MM_FROUND_TO_NEAREST_INT | SIMDE_MM_FROUND_NO_EXC);
  const V m = rex::ppc::VmxFloat::Multiply(rex::ppc::VmxFloat::Subtract(xy, Ld(base, w + 80)), s1);
  const V n = rex::ppc::VmxFloat::Multiply(rex::ppc::VmxFloat::Subtract(xy, Ld(base, w + 96)), s2);
  fp.disableFlushModeUnconditional();  // the four single adds (fadds)
  const float m0 = El(m, 0), m1 = El(m, 1), m2 = El(m, 2), m3 = El(m, 3);
  const float n0 = El(n, 0), n1 = El(n, 1), n2 = El(n, 2), n3 = El(n, 3);
  const V p = Set(float(double(m1) + double(m0)), float(double(m3) + double(m2)), float(double(n1) + double(n0)),
                  float(double(n3) + double(n2)));
  const float scale_b = g::ReadF32(base, kWaveScaleB);
  fp.enableFlushModeUnconditional();
  const V clamp = rex::ppc::VmxFloat::Multiply(w160, simde_mm_min_ps(lo, k32));
  const V phase = rex::ppc::VmxFloat::Subtract(Ld(base, w + 176), rex::ppc::VmxFloat::Subtract(rex::ppc::VmxFloat::Multiply(w192, simde_mm_set1_ps(t)), near192));
  const V pa = AndC(p, k0);
  V u = rex::ppc::VmxFloat::Add(phase, rex::ppc::VmxFloat::Multiply(pa, r144));
  const V fade = simde_mm_max_ps(simde_mm_min_ps(rex::ppc::VmxFloat::Multiply(pa, r128), k32), k16);
  u = rex::ppc::VmxFloat::Multiply(rex::ppc::VmxFloat::Multiply(u, simde_mm_set1_ps(scale_b)), simde_mm_set1_ps(k64));
  const V amp = rex::ppc::VmxFloat::Multiply(rex::ppc::VmxFloat::Subtract(k32, fade), clamp);
  const V wave = SinSteps(base, u, k0, Ld(base, k + 80), Ld(base, k + 96), Ld(base, k + 112), k + 128, k + 144,
                          k + 160, k + 176, k + 192);
  const float sum = simde_mm_cvtss_f32(rex::ppc::XenonDotProduct::Dot4(wave, amp));
  fp.disableFlushModeUnconditional();
  return float(double(g::ReadF32(base, w)) + double(sum));
}

constexpr int kWaveChecks = 64;  // calls checked against the game's code before the port is trusted
struct WaveCounts {
  int checked = 0;
  bool failed = false;
  uint64_t calls = 0, at_update = 0, checks = 0, mismatches = 0;
  float most_change = 0.0f;
  std::chrono::steady_clock::time_point next{};
} g_wave;

void WaveLog() {
  if (!REXCVAR_GET(cod3_debug_wave_height)) return;
  const auto now = std::chrono::steady_clock::now();
  if (now < g_wave.next) return;
  g_wave.next = now + std::chrono::seconds(1);
  REXLOG_INFO("cod3: wv1 calls {} at_update {} checked {} mismatches {} off {} most_change {:.4f}", g_wave.calls,
              g_wave.at_update, g_wave.checks, g_wave.mismatches, g_wave.failed ? 1 : 0, g_wave.most_change);
  g_wave.calls = g_wave.at_update = g_wave.mismatches = 0;
  g_wave.most_change = 0.0f;
}

}  // namespace

REX_EXTERN(__imp__sub_820CEEF0);
REX_HOOK_RAW(sub_820CEEF0) {
  double end_ms = 0.0;
  const bool want = REXCVAR_GET(cod3_wave_height_at_update) && !g_wave.failed && g_scene_lock.locked &&
                    cod3::server_step::UpdateEndMs(&end_ms);
  ++g_wave.calls;
  if (!want) {
    __imp__sub_820CEEF0(ctx, base);
    WaveLog();
    return;
  }
  const float x = float(ctx.f1.f64), y = float(ctx.f2.f64);
  const uint32_t index = ctx.r3.u32;
  const float t_update = float(g_scene_lock.base_s + end_ms * 0.001);
  if (g_wave.checked < kWaveChecks) {
    // The check: the port at the game's own scene time against the game's code, bit for bit
    const float t_game = g::ReadF32(base, kWorldListTime);
    const float mine = WaveHeight(ctx, base, x, y, index, t_game);
    __imp__sub_820CEEF0(ctx, base);
    const float game = float(ctx.f1.f64);
    ++g_wave.checks;
    if (std::memcmp(&mine, &game, sizeof(float)) != 0) {
      ++g_wave.mismatches;
      g_wave.failed = true;  // the game's result stays, now and for the session
      REXLOG_WARN("cod3: wave height port differs from the game's code ({} vs {}); cod3_wave_height_at_update "
                  "stays off for this session", mine, game);
      WaveLog();
      return;
    }
    ++g_wave.checked;
  }
  const float at_update = WaveHeight(ctx, base, x, y, index, t_update);
  if (REXCVAR_GET(cod3_debug_wave_height)) {
    const float at_game = WaveHeight(ctx, base, x, y, index, g::ReadF32(base, kWorldListTime));
    g_wave.most_change = std::max(g_wave.most_change, std::fabs(at_update - at_game));
  }
  ++g_wave.at_update;
  ctx.f1.f64 = double(at_update);
  WaveLog();
}
#endif  // !COD3_MP
