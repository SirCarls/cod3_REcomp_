// cod3 - [rexglue-native thread2 clocksweep b3] 2026-12-08 every bullet tracer drawn natively at its view's render
// instant R (cod3_draw_tracers_at_frame, off by default until exact, CLOCKSWEEP.md 8.1; campaign only: cod3mp's
// addresses differ and Δ is 0 there).
// helpers/clocksweep/b3/B3.md has the whole reading; D = dev/waw-decomp/cod3/decomp.
//
// What the game does (all read in D and in the generated listing):
//   - 0x82436400 (D 82430000.c:3486, CoD2's CG_SpawnTracer) spawns a tracer from start to end of a kind (0..5): a
//     local entity from CG_AllocLocalEntity 0x82434FC8 (D :2778, appended at the active list's tail, the sentinel
//     0x82A2ADC8's prev), type 2 (+0x08), kind (+0x0A), trType 2 = TR_LINEAR (+0x10), trTime cg.time + 30 (+0x14),
//     trBase start + dir x (length >> 1) (+0x1C), trDelta dir x speed (+0x28), endTime cg.time + 1000 x the distance
//     still to go / speed (+0x0C); speed, length and width from the kind's 16-byte row at 0x825D09D8.
//   - CG_AddLocalEntities 0x8243C850 (D :7330) frees each entity whose endTime is not past cg.time (0x82A95244) and
//     draws type 2 through 0x8243AAB8 (D :6238): p0 = BG_EvaluateTrajectory(+0x10, cg.time) (0x82478430, D
//     82470000.c:5476: TR_LINEAR is base + delta x (t - trTime) x 0.001, not held at trTime, so the spawn frame's p0 is
//     30 ms behind the base), p1 = p0 + VectorNormalize2(trDelta) x length, then 0x82435810(width, p0, p1).
//   - 0x82435810 (D :3132, CoD2's CG_DrawTracer) makes the streak toward the camera of the active local client
//     (0x82A2A1C8; its view origin 0x82A99F10 + client x 0x16D0) as two mesh sections of the 0x820D3EC0 class
//     (nodes 0x82001CE4, Render 0x820D4548). Section 0 is the streak, drawn additively (blend SRCALPHA, ONE). Section 1
//     writes the target's alpha only (color mask 8), which no native pass reads: not drawn here (B3.md 6).
//     No native path draws 0x82001CE4 nodes (ngl_side.cpp's "drawn by nothing else natively"), so before B3 no tracer
//     was drawn natively at all.
//
// What this file does (main thread; every guest access a read):
//   - 0x82436400's hook, after the game's spawn: copies the new entity's fields into a fixed table, with Δ0, the lag
//     the tracer's start was placed at (B3.md 3): an event tracer (spawned in the client frame: a bullet event
//     0x8244BAE8 whose muzzle B1 carried onto the drawn body or is the player's own view, or event 0x26's 0x82438AB8)
//     takes this frame's Δ; one spawned inside an update (Bullet_Fire_Extended -> 0x8244D320 -> 0x8244BAE8, or ->
//     0x82438AB8), or whose muzzle B1 left at the update, takes 0.
//   - 0x8243C850's hook, after the game's pass: each copy evaluated at its R-domain time t = cg.time - Δ + Δ0 (the
//     coordinator's ruling 1: cg.time - (now - R) for this view, with the trajectory's time moved by the Δ0 it was
//     made at), with the game's own TR_LINEAR and 0x82435810's section 0 corners, kept for the list being made.
//   - 0x8243AAB8's hook: the game's draw of a tracer that has a copy is not called (a render-side skip: that draw only
//     adds mesh nodes to the render list; nothing of the game reads them).
// Off (cod3_draw_tracers_at_frame false): the hooks only call the game's functions; nothing is kept or drawn.

#include "game/tracer_native.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/ppc/intrinsics.h>  // FusedMultiplyAddSingle: the codegen's own fmadds (SDK patch 0358)

#include "game/console_math.h"
#include "game/guest.h"
#include "game/ngl_side.h"
#include "game/server_step.h"
#include "game/tracer_start.h"

REXCVAR_DEFINE_BOOL(cod3_draw_tracers_at_frame, false, "cod3/Game",
                    "Not finished (off by default until it matches the console: the alpha-only pass and tracers started "
                    "mid-update are still missing). Bullet tracers drawn natively, each at its view's drawn moment "
                    "(the frame's render instant), with the game's own length, width, speed and texture (off: as "
                    "before, no tracer drawn natively)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_INT32(cod3_debug_tracer_frames, 0, "cod3",
                     "Debug: log the next N frames that have a tracer, one tr3 line each (tracers drawn by kind, the "
                     "largest time shift, the game's draws skipped, the guest-write watch's count)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [clocksweep 5b] CLOCKSWEEP.md 8.9: the corner check rexmatch can't do (the native streak is a fragment of 0x82435810,
// whose corners go into a mesh, not out through a call). Off by default; costs nothing while 0.
REXCVAR_DEFINE_INT32(cod3_debug_tracer_match, 0, "cod3",
                     "Debug: check the next N tracer draws: the game's own draw runs (as with the switch off), its "
                     "section 0 corners are read from the mesh it writes, and B3's native corners for the same tracer "
                     "at cg.time are compared bit for bit; one tm1 line a second and one at the end (0: off)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_debug_tracer_guest_writes, false, "cod3",
                    "Debug: hash the game memory the native tracers read (the local entity pool and lists, cg.time, "
                    "the view origin) before and after each native step and count any change; shown in the tr3 line, "
                    "it must read 0. For proof runs; costs a little time")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

namespace {

namespace g = cod3::guest;
namespace tn = cod3::tracer_native;

// cg (0x82A95240) +4: cg.time, the time CG_AddLocalEntities draws at (0x8243C850: r28 = 0x82A95240, lwz 4(r28))
constexpr uint32_t kCgTime = 0x82A95244;
// The local client 0x82435810 reads the camera of, and the per-client view origins it reads (lwz 0x82A2A1C8; mulli
// 0x16D0; lfs 0x82A99F10..)
constexpr uint32_t kActiveClient = 0x82A2A1C8;
constexpr uint32_t kViewOrigins = 0x82A99F10;
constexpr uint32_t kViewStride = 0x16D0;
// The local entities: the active list's sentinel {next, prev} (CG_AllocLocalEntity appends at prev), the free list,
// and the pool (20 of 0xA0 bytes; CG_InitLocalEntities 0x82430F08)
constexpr uint32_t kActiveSentinel = 0x82A2ADC8;
constexpr uint32_t kNewestEntity = kActiveSentinel + 4;
constexpr uint32_t kFreeList = 0x82A114CC;
constexpr uint32_t kPool = 0x82A98050;
constexpr uint32_t kPoolEntries = 20;
constexpr uint32_t kEntityBytes = 0xA0;
// A local entity's fields (0x82436400's stores)
constexpr uint32_t kLeType = 0x08;     // short: 2 is a tracer
constexpr uint32_t kLeKind = 0x0A;     // short: the tracer table's row
constexpr uint32_t kLeEndTime = 0x0C;  // int
constexpr uint32_t kLeTrType = 0x10;   // int: 2, TR_LINEAR
constexpr uint32_t kLeTrTime = 0x14;   // int
constexpr uint32_t kLeTrBase = 0x1C;   // 3 floats
constexpr uint32_t kLeTrDelta = 0x28;  // 3 floats
constexpr int16_t kTracerType = 2;
constexpr int32_t kTrLinear = 2;
// The tracer table, 16 bytes a kind: +0 speed (int), +4 length (int), +8 width (float), +12 unused by the draw
constexpr uint32_t kTracerTable = 0x825D09D8;
constexpr int kTracerKinds = 6;
// The tracer texture, an NGL texture object (CG_RegisterGraphics 0x8244B0A8: 'gfx/misc/tracer'), and its flags
// (+0x18; 4: animated, the frame chosen by the frame counter 0x8290F484 in 0x8213EB90)
constexpr uint32_t kTracerTexture = 0x82A96E58;
constexpr uint32_t kTextureFlags = 0x18;
constexpr uint32_t kTextureAnimated = 4;
// 0x82435810's constants, read live where it reads them: 0.5 (the middle), 1.0, 0.0 (the width's floor), 1.1 (the
// flare at the tail), 0.05 and 0.9 (the strip's inner rows), 25.0 (width per scaled distance); the distance scale
// 0x82AAD920 is a float the renderer sets (also read by 0x8242D868), so read every frame. 0.001: BG_EvaluateTrajectory's
// milliseconds to seconds (lfs -14828 of 0x82080000).
constexpr uint32_t kHalf = 0x82062720;
constexpr uint32_t kOne = 0x82064200;
constexpr uint32_t kZero = 0x82062C54;
constexpr uint32_t kTailFlare = 0x82062C18;
constexpr uint32_t kNearRow = 0x826A13CC;
constexpr uint32_t kFarRow = 0x826A13B8;
constexpr uint32_t kWidthPerDistance = 0x825CE624;
constexpr uint32_t kDistanceScale = 0x82AAD920;
constexpr uint32_t kMilliseconds = 0x8207C614;

// One tracer the game spawned, as copied at its spawn (main thread only).
struct Tracer {
  bool live = false;
  bool event = false;      // the client frame's bullet event (its start at the drawn muzzle); else an update's
  uint32_t entity = 0;     // the local entity it was spawned in (the key, with tr_time and base: the game reuses slots)
  int32_t tr_time = 0;     // cg.time + 30 at the spawn
  int32_t end_time = 0;    // the game's endTime
  float base[3] = {};      // trBase
  float delta[3] = {};     // trDelta
  float length = 0.0f;     // the kind's length (int, as the game's draw converts it)
  float width = 0.0f;      // the kind's width
  double lag_at_spawn = 0.0;  // Δ0 (ms): the lag of the drawn moment behind cg.time its start was placed at
};
Tracer g_tracers[tn::kMaxTracers];
uint32_t g_live = 0;
int32_t g_last_cg_time = 0;

// The lists' corners: the last four lists made (the native worker draws one or two lists behind the game thread).
constexpr uint32_t kListsKept = 4;
std::mutex g_lists_mutex;
tn::ListTracers g_lists[kListsKept];
tn::ListTracers g_building;  // main thread; copied into g_lists under the lock
std::atomic<uint32_t> g_drawn_natively{0};

// The frame's counts for the tr3 line (main thread).
struct FrameCounts {
  uint32_t event = 0, update = 0, skipped = 0, unmatched = 0, dropped = 0, bad = 0, guest_writes = 0;
  double most_shift = 0.0;  // the largest |Δ - Δ0| applied (ms)
};
FrameCounts g_counts;
uint64_t g_guest_writes_total = 0;
int32_t g_lines_left = 0, g_lines_asked = 0;
bool g_was_on = false;  // the switch at the last frame (turned off: everything kept is forgotten once)

// 0x8244BAE8's scope: B1's at-update tag reads when it was entered (CG_CalcMuzzlePoint runs inside it, before the
// spawn), so a spawn can tell whether its muzzle was left at the update while the body is drawn elsewhere.
thread_local int t_bullet_depth = 0;
thread_local uint32_t t_at_update_on_entry = 0;

bool On() { return REXCVAR_GET(cod3_draw_tracers_at_frame); }

// The guest-write watch (cod3_debug_tracer_guest_writes): FNV-1a over everything the native steps read that the game
// keeps (the pool, the lists' heads, cg.time, the active client and its view origin). Read only: a change across a
// native step would be a write by it.
uint64_t WatchHash(uint8_t* base) {
  uint64_t h = 1469598103934665603ull;
  const auto mix = [&](uint32_t at, uint32_t bytes) {
    const uint8_t* p = g::Ptr(base, at);
    for (uint32_t i = 0; i < bytes; ++i) h = (h ^ p[i]) * 1099511628211ull;
  };
  mix(kPool, kPoolEntries * kEntityBytes);
  mix(kActiveSentinel, 8);
  mix(kFreeList, 4);
  mix(kCgTime, 4);
  mix(kActiveClient, 4);
  const uint32_t client = g::ReadU32(base, kActiveClient);
  if (client < 4) mix(kViewOrigins + client * kViewStride, 12);
  return h;
}
struct Watch {
  uint8_t* base;
  bool on;
  uint64_t before;
  explicit Watch(uint8_t* b) : base(b), on(REXCVAR_GET(cod3_debug_tracer_guest_writes)), before(on ? WatchHash(b) : 0) {}
  // Compared once, at the end of the native step (or when it returns early).
  void Done() {
    if (on && WatchHash(base) != before) {
      ++g_counts.guest_writes;
      ++g_guest_writes_total;
    }
    on = false;
  }
  ~Watch() { Done(); }
};

void ReadVec(uint8_t* base, uint32_t at, float out[3]) {
  for (int k = 0; k < 3; ++k) out[k] = g::ReadF32(base, at + 4 * k);
}
bool InPool(uint32_t entity) {
  return entity >= kPool && entity < kPool + kPoolEntries * kEntityBytes && (entity - kPool) % kEntityBytes == 0;
}
bool SameBits(const float* a, const float* b) { return std::memcmp(a, b, 3 * sizeof(float)) == 0; }

// The copy of the tracer in this entity now (the entity, its trTime and trBase as copied), or -1.
int CopyOf(uint8_t* base, uint32_t entity) {
  if (g_live == 0 || !InPool(entity)) return -1;
  const int32_t tr_time = g::ReadS32(base, entity + kLeTrTime);
  float now_base[3];
  ReadVec(base, entity + kLeTrBase, now_base);
  for (uint32_t i = 0; i < tn::kMaxTracers; ++i) {
    const Tracer& t = g_tracers[i];
    if (t.live && t.entity == entity && t.tr_time == tr_time && SameBits(t.base, now_base)) return static_cast<int>(i);
  }
  return -1;
}

void Forget() {
  for (Tracer& t : g_tracers) t.live = false;
  g_live = 0;
  std::lock_guard<std::mutex> lock(g_lists_mutex);
  for (tn::ListTracers& l : g_lists) l.count = 0;
}

// The game's streak, 0x82435810 section 0, for p0 -> p1 seen from cam: false when it isn't a number (a tracer seen
// end on: the game's corners aren't numbers either). The listing works in single precision (vaddfp, vmulfp, vmsum3fp,
// the scalar width in fmuls): float throughout, in its order.
struct StreakConstants {
  float half, one, zero, tail_flare, near_row, far_row, width_per_distance, distance_scale;
};
bool Streak(const float p0[3], const float p1[3], const float cam[3], float width, const StreakConstants& c,
            float out[tn::kCornersPerTracer][3]) {
  float view[3], along[3];
  for (int k = 0; k < 3; ++k) {
    view[k] = (p0[k] + p1[k]) * c.half - cam[k];  // the middle, from the camera
    along[k] = p1[k] - p0[k];
  }
  // across = view x along, made unit (vmsum3fp, then 1 / sqrt)
  const float across[3] = {view[1] * along[2] - view[2] * along[1], view[2] * along[0] - view[0] * along[2],
                           view[0] * along[1] - view[1] * along[0]};
  const float across_squared = cod3::ConsoleVector::Dot3(across, across);
  const float inverse = c.one / std::sqrt(across_squared);
  const float distance = std::sqrt(cod3::ConsoleVector::Dot3(view, view));
  // wider with distance: width x (1 + max(distance / scale x 25, 0))
  const float grow = std::max(distance / c.distance_scale * c.width_per_distance, c.zero);
  const float w = width * (c.one + grow);
  float side[3], flare[3];
  for (int k = 0; k < 3; ++k) {
    side[k] = across[k] * inverse * w;
    flare[k] = side[k] * c.tail_flare;
  }
  for (int k = 0; k < 3; ++k) {
    const float near_row = p0[k] + along[k] * c.near_row, far_row = p0[k] + along[k] * c.far_row;
    out[0][k] = p0[k] + flare[k];  // uv (0, 0)
    out[1][k] = p0[k] - flare[k];  // uv (0, 1)
    out[2][k] = near_row + flare[k];  // uv (0.5, 0)
    out[3][k] = near_row - flare[k];  // uv (0.5, 1)
    out[4][k] = far_row + side[k];  // uv (0.5, 0)
    out[5][k] = far_row - side[k];  // uv (0.5, 1)
    out[6][k] = p1[k] + side[k];  // uv (1, 0)
    out[7][k] = p1[k] - side[k];  // uv (1, 1)
  }
  for (uint32_t i = 0; i < tn::kCornersPerTracer; ++i)
    for (int k = 0; k < 3; ++k)
      if (!std::isfinite(out[i][k])) return false;
  return true;
}

// BG_EvaluateTrajectory's TR_LINEAR at time t (ms; a fraction when re-clocked): (t - trTime) to float, x 0.001 in
// single precision (fmuls), then base + delta x that as one fused step each (fmadds), as 0x824784F4 does: the
// codegen's own rex::ppc::FusedMultiplyAddSingle (one rounding to single; SDK patch 0358).
void Linear(const Tracer& t, double at, float milli, float out[3]) {
  const float seconds = static_cast<float>(at - static_cast<double>(t.tr_time)) * milli;
  for (int k = 0; k < 3; ++k) {
    out[k] = static_cast<float>(
        rex::ppc::FusedMultiplyAddSingle(double(t.delta[k]), double(seconds), double(t.base[k])));
  }
}

// 0x8243AAB8's head: p1 = p0 + VectorNormalize2(trDelta) x length, as 0x8243AAB8 does it (fmadds f0,f0,f31,f11:
// rex::ppc::FusedMultiplyAddSingle(dir, length, p0), the codegen's own call; SDK patch 0358).
// [clocksweep 5b] VectorNormalize2 0x82526E08 as the recompiled code does it, found by rexmatch's reading
// (CLOCKSWEEP.md 8.9): y*y (fmuls), then x*x + that and z*z + that as fused steps (fmadds, FusedMultiplyAddSingle as
// the codegen calls it), the root (fsqrts), 1 / it
// (fdivs), each component times that (fmuls); a zero length gives +0 for every component (the constant 0.0f it
// stores), not delta x 0. The plain (x*x + y*y) + z*z before could differ in the last bit.
void HeadDirection(const float d[3], float out[3]) {
  const float yy = d[1] * d[1];
  const float xxyy = static_cast<float>(rex::ppc::FusedMultiplyAddSingle(double(d[0]), double(d[0]), double(yy)));
  const float squared =
      static_cast<float>(rex::ppc::FusedMultiplyAddSingle(double(d[2]), double(d[2]), double(xxyy)));
  const float length = std::sqrt(squared);
  if (length == 0.0f) {
    out[0] = out[1] = out[2] = 0.0f;
    return;
  }
  const float inverse = 1.0f / length;
  for (int k = 0; k < 3; ++k) out[k] = d[k] * inverse;
}
void Head(const Tracer& t, const float p0[3], float out[3]) {
  float dir[3];
  HeadDirection(t.delta, dir);
  for (int k = 0; k < 3; ++k) {
    out[k] = static_cast<float>(rex::ppc::FusedMultiplyAddSingle(double(dir[k]), double(t.length), double(p0[k])));
  }
}

// After CG_AddLocalEntities: every copy at this view's R, its corners kept for the list being made.
void FrameTracers(uint8_t* base) {
  Watch watch(base);
  const int32_t cg_time = g::ReadS32(base, kCgTime);
  if (cg_time < g_last_cg_time) Forget();  // a level (re)started: its clock began again
  g_last_cg_time = cg_time;
  double lag = 0.0;  // Δ: how far this frame's drawn moment R is behind cg.time (0: drawn at cg.time, as the game)
  if (!cod3::server_step::DrawLagMs(&lag)) lag = 0.0;
  const uint32_t client = g::ReadU32(base, kActiveClient);
  float cam[3] = {};
  if (client < 4) ReadVec(base, kViewOrigins + client * kViewStride, cam);
  const StreakConstants c{g::ReadF32(base, kHalf),     g::ReadF32(base, kOne),          g::ReadF32(base, kZero),
                          g::ReadF32(base, kTailFlare), g::ReadF32(base, kNearRow),     g::ReadF32(base, kFarRow),
                          g::ReadF32(base, kWidthPerDistance), g::ReadF32(base, kDistanceScale)};
  const float milli = g::ReadF32(base, kMilliseconds);
  tn::ListTracers& out = g_building;
  out.list = cod3::ngl_side::ListSends();
  out.count = 0;
  out.texture = g::ReadU32(base, kTracerTexture);
  out.animated = out.texture != 0 && (g::ReadU32(base, out.texture + kTextureFlags) & kTextureAnimated) != 0;
  for (Tracer& t : g_tracers) {
    if (!t.live) continue;
    // ruling 1: this view's R, cg.time - (now - R) = cg.time - Δ; the start was placed at Δ0, so its trajectory's time
    // is moved by Δ0 as well (B3.md 3: an event tracer's first drawn frame is then the game's own spawn frame)
    const double at = double(cg_time) - lag + t.lag_at_spawn;
    if (!(at < double(t.end_time))) {  // the game's own end (cg.time < endTime), in the R domain
      t.live = false;
      --g_live;
      continue;
    }
    if (!cod3::TracerStart::Started(at, t.tr_time)) continue;  // nor before its start, as the game's draw
    if (out.count >= tn::kMaxTracers) {
      ++g_counts.dropped;
      continue;
    }
    float p0[3], p1[3];
    Linear(t, at, milli, p0);
    Head(t, p0, p1);
    if (!Streak(p0, p1, cam, t.width, c, out.corners[out.count])) {
      ++g_counts.bad;
      continue;
    }
    ++out.count;
    ++(t.event ? g_counts.event : g_counts.update);
    g_counts.most_shift = std::max(g_counts.most_shift, std::fabs(lag - t.lag_at_spawn));
  }
  {
    std::lock_guard<std::mutex> lock(g_lists_mutex);
    tn::ListTracers& slot = g_lists[out.list % kListsKept];
    // one CG_AddLocalEntities a list in the campaign; a second (none seen) would replace the first's
    std::memcpy(static_cast<void*>(&slot), &out, sizeof slot);
  }
  const bool watched = watch.on;
  watch.Done();  // the native step ends here: the log line below shows its count
  // tr3 (cod3_debug_tracer_frames): frames that have a tracer, or a skipped or unmatched game draw
  const int32_t asked = REXCVAR_GET(cod3_debug_tracer_frames);
  if (asked != g_lines_asked) g_lines_left = g_lines_asked = asked;
  if (g_lines_left > 0 && (out.count > 0 || g_counts.skipped > 0 || g_counts.unmatched > 0)) {
    --g_lines_left;
    REXLOG_INFO("cod3: tr3 {} view {} drawn {} event {} update {} lag {:.3f} most_shift {:.3f} skipped {} unmatched {} "
                "dropped {} bad {} native {} guest_writes {} watch {} animated {}",
                cod3::server_step::FrameNumber(), client, out.count, g_counts.event, g_counts.update, lag,
                g_counts.most_shift, g_counts.skipped, g_counts.unmatched, g_counts.dropped, g_counts.bad,
                g_drawn_natively.load(std::memory_order_relaxed), g_counts.guest_writes, watched ? 1 : 0,
                out.animated ? 1 : 0);
  }
}

}  // namespace

namespace cod3::tracer_native {

bool TakeForList(uint64_t list, ListTracers* out) {
  std::lock_guard<std::mutex> lock(g_lists_mutex);
  const ListTracers& slot = g_lists[list % kListsKept];
  if (slot.list != list || slot.count == 0) return false;
  std::memcpy(static_cast<void*>(out), &slot, sizeof *out);
  return true;
}

void NoteDrawnNatively(uint32_t count) { g_drawn_natively.store(count, std::memory_order_relaxed); }

}  // namespace cod3::tracer_native

// 0x8244BAE8 (D 82440000.c:6767): a bullet's visuals (CG_CalcMuzzlePoint, then the tracer 0x82436400 and the whiz-by),
// from the client frame's entity events (0x8244E430 -> 0x8244D320 / 0x8244D1A0) or from an update
// (Bullet_Fire_Extended -> 0x8244D320). Only B1's at-update count noted on entry; the call is the game's.
REX_EXTERN(__imp__sub_8244BAE8);
REX_HOOK_RAW(sub_8244BAE8) {
  if (!On()) {
    __imp__sub_8244BAE8(ctx, base);
    return;
  }
  const uint32_t saved = t_at_update_on_entry;
  t_at_update_on_entry = cod3::server_step::TagReadsAtUpdate();
  ++t_bullet_depth;
  __imp__sub_8244BAE8(ctx, base);
  --t_bullet_depth;
  t_at_update_on_entry = saved;
}

// 0x82436400 (D 82430000.c:3486): the game spawns the tracer; then its entity (CG_AllocLocalEntity's, still in r3, and
// the active list's newest) is copied. Read only.
REX_EXTERN(__imp__sub_82436400);
REX_HOOK_RAW(sub_82436400) {
  __imp__sub_82436400(ctx, base);
  if (!On()) return;
  Watch watch(base);
  const uint32_t entity = ctx.r3.u32;
  if (!InPool(entity) || entity != g::ReadU32(base, kNewestEntity) ||
      static_cast<int16_t>(g::ReadU16(base, entity + kLeType)) != kTracerType ||
      g::ReadS32(base, entity + kLeTrType) != kTrLinear) {
    ++g_counts.unmatched;  // not the shape read in D: the game draws it (not natively, as before)
    return;
  }
  const int16_t kind = static_cast<int16_t>(g::ReadU16(base, entity + kLeKind));
  if (kind < 0 || kind >= kTracerKinds) {
    ++g_counts.unmatched;
    return;
  }
  Tracer* slot = nullptr;
  for (Tracer& t : g_tracers) {
    if (!t.live) {
      slot = &t;
      break;
    }
  }
  if (!slot) {
    ++g_counts.dropped;  // the table full (64 while the pool holds 20: not expected); the game draws it
    return;
  }
  Tracer& t = *slot;
  t.entity = entity;
  t.tr_time = g::ReadS32(base, entity + kLeTrTime);
  t.end_time = g::ReadS32(base, entity + kLeEndTime);
  ReadVec(base, entity + kLeTrBase, t.base);
  ReadVec(base, entity + kLeTrDelta, t.delta);
  const uint32_t row = kTracerTable + 16 * static_cast<uint32_t>(kind);
  t.length = static_cast<float>(g::ReadS32(base, row + 4));  // 0x8243AAB8: the int length as a double, then x
  t.width = g::ReadF32(base, row + 8);
  // B3.md 3: a tracer spawned in the client frame (a bullet event 0x8244BAE8, whose muzzle B1 carried onto the drawn
  // body or is the player's view; or event 0x26's 0x82438AB8 from the drawn entity) starts at a place drawn at this
  // frame's R, so it was placed at this frame's Δ. One spawned in an update (Bullet_Fire_Extended), or a bullet event
  // whose muzzle B1 left at the update (an at-update tag read since 0x8244BAE8 began), starts at the update's place:
  // Δ0 = 0.
  const bool muzzle_left_at_update =
      t_bullet_depth > 0 && cod3::server_step::TagReadsAtUpdate() != t_at_update_on_entry;
  t.event = cod3::server_step::InClientFrame() && !muzzle_left_at_update;
  double lag = 0.0;
  t.lag_at_spawn = t.event && cod3::server_step::DrawLagMs(&lag) ? lag : 0.0;
  t.live = true;
  ++g_live;
}

// 0x8243AAB8 (D 82430000.c:6238): the game's draw of one tracer. One with a native copy is drawn natively (at its R)
// and the game's draw isn't called: it only adds the streak's mesh nodes to the render list, which nothing reads
// natively. Any other is the game's, as before.
namespace {
// [clocksweep 5b] cod3_debug_tracer_match (CLOCKSWEEP.md 8.9). Inside one checked 0x8243AAB8: 0x82435810 opens its
// section 0 mesh writer with 0x820C0E58(writer, mesh) (writer +12 the vertex cursor and +16 the first vertex, both from
// 0x8214D500), writes 24-byte vertices (x, y, z, then three words) and closes the section with 0x8214D4F8. The bytes
// are read at that close, before the game goes on; nothing is written. Fixed storage, main thread only.
constexpr uint32_t kVertexBytes = 24;
constexpr uint32_t kWriterCursor = 12;
constexpr uint32_t kWriterFirst = 16;
struct MatchScope {
  bool on = false;
  int section = -1;      // 0x820C0E58 calls seen in this draw
  uint32_t writer = 0;   // section 0's writer
  uint32_t vertices = 0; // vertices read at section 0's close
  uint32_t words[tn::kCornersPerTracer][6] = {};
};
thread_local MatchScope t_match;
struct MatchCounts {
  uint64_t checked = 0, equal = 0, differed = 0, unreadable = 0, aux_differed = 0;
  bool first_logged = false;
} g_match;
std::chrono::steady_clock::time_point g_match_next{};

void MatchLog(const char* when) {
  REXLOG_INFO("cod3: tm1 {} checked {} equal {} differed {} unreadable {} aux_differed {}", when, g_match.checked,
              g_match.equal, g_match.differed, g_match.unreadable, g_match.aux_differed);
}

// The native corners for this entity at cg.time (Δ = Δ0 = 0: the game's own moment), from the same fields the spawn
// copies, compared with what the game's draw wrote.
void MatchCompare(uint8_t* base, uint32_t entity) {
  ++g_match.checked;
  if (t_match.vertices < tn::kCornersPerTracer) {
    ++g_match.unreadable;
    return;
  }
  Tracer t;
  t.tr_time = g::ReadS32(base, entity + kLeTrTime);
  ReadVec(base, entity + kLeTrBase, t.base);
  ReadVec(base, entity + kLeTrDelta, t.delta);
  const int16_t kind = static_cast<int16_t>(g::ReadU16(base, entity + kLeKind));
  const uint32_t row = kTracerTable + 16 * static_cast<uint32_t>(static_cast<int32_t>(kind));
  t.length = static_cast<float>(g::ReadS32(base, row + 4));
  t.width = g::ReadF32(base, row + 8);
  const uint32_t client = g::ReadU32(base, kActiveClient);
  float cam[3] = {};
  if (client < 4) ReadVec(base, kViewOrigins + client * kViewStride, cam);
  const StreakConstants c{g::ReadF32(base, kHalf),     g::ReadF32(base, kOne),          g::ReadF32(base, kZero),
                          g::ReadF32(base, kTailFlare), g::ReadF32(base, kNearRow),     g::ReadF32(base, kFarRow),
                          g::ReadF32(base, kWidthPerDistance), g::ReadF32(base, kDistanceScale)};
  float p0[3], p1[3], corners[tn::kCornersPerTracer][3];
  Linear(t, double(g::ReadS32(base, kCgTime)), g::ReadF32(base, kMilliseconds), p0);
  Head(t, p0, p1);
  const bool finite = Streak(p0, p1, cam, t.width, c, corners);
  // The other three words of a vertex: what ngl_side's TracerDraws hands ngl_vk (white, then u, v), as a guess at the
  // layout (counted apart, not in equal / differed, until the layout is read).
  constexpr float kU[tn::kCornersPerTracer] = {0.0f, 0.0f, 0.5f, 0.5f, 0.5f, 0.5f, 1.0f, 1.0f};
  constexpr float kV[tn::kCornersPerTracer] = {0.0f, 1.0f, 0.0f, 1.0f, 0.0f, 1.0f, 0.0f, 1.0f};
  bool same = finite, aux_same = true;
  for (uint32_t i = 0; i < tn::kCornersPerTracer; ++i) {
    for (int k = 0; k < 3; ++k) {
      uint32_t native_bits;
      std::memcpy(&native_bits, &corners[i][k], 4);
      if (native_bits != t_match.words[i][k]) {
        if (same && !g_match.first_logged) {
          float game;
          std::memcpy(&game, &t_match.words[i][k], 4);
          REXLOG_INFO("cod3: tm1 first difference: entity {:08x} corner {} axis {} game {:08x} ({}) native {:08x} ({}) "
                      "at cg.time {} trTime {} kind {}",
                      entity, i, k, t_match.words[i][k], game, native_bits, corners[i][k], g::ReadS32(base, kCgTime),
                      t.tr_time, kind);
          g_match.first_logged = true;
        }
        same = false;
      }
    }
    uint32_t u_bits, v_bits;
    std::memcpy(&u_bits, &kU[i], 4);
    std::memcpy(&v_bits, &kV[i], 4);
    if (t_match.words[i][3] != 0xFFFFFFFFu || t_match.words[i][4] != u_bits || t_match.words[i][5] != v_bits) {
      aux_same = false;
    }
  }
  ++(same ? g_match.equal : g_match.differed);
  if (!aux_same) ++g_match.aux_differed;
}
}  // namespace

// 0x820C0E58 (the mesh writer's open) and 0x8214D4F8 (a section's close): only inside a checked tracer draw.
REX_EXTERN(__imp__sub_820C0E58);
REX_HOOK_RAW(sub_820C0E58) {
  const uint32_t writer = ctx.r3.u32;
  __imp__sub_820C0E58(ctx, base);
  if (!t_match.on) return;
  if (++t_match.section == 0) t_match.writer = writer;
}
REX_EXTERN(__imp__sub_8214D4F8);
REX_HOOK_RAW(sub_8214D4F8) {
  if (t_match.on && t_match.section == 0 && t_match.vertices == 0 && t_match.writer) {
    const uint32_t first = g::ReadU32(base, t_match.writer + kWriterFirst);
    const uint32_t cursor = g::ReadU32(base, t_match.writer + kWriterCursor);
    const uint32_t count = cursor > first ? (cursor - first) / kVertexBytes : 0;
    if (count >= tn::kCornersPerTracer) {
      for (uint32_t i = 0; i < tn::kCornersPerTracer; ++i)
        for (uint32_t w = 0; w < 6; ++w) t_match.words[i][w] = g::ReadU32(base, first + i * kVertexBytes + 4 * w);
      t_match.vertices = tn::kCornersPerTracer;
    }
  }
  __imp__sub_8214D4F8(ctx, base);
}

REX_EXTERN(__imp__sub_8243AAB8);
REX_HOOK_RAW(sub_8243AAB8) {
  // A tracer isn't drawn before its flight starts (tracer_start.h). cod3mp's twin of this draw is hooked in
  // split_screen/tracer_views.cpp.
  if (!cod3::TracerStart::Started(base, ctx.r3.u32)) return;
  const int32_t to_check = REXCVAR_GET(cod3_debug_tracer_match);
  if (to_check > 0 && !t_match.on) {
    // The game's own draw runs (its mesh only goes into the render list, which nothing reads natively), checked.
    const uint32_t entity = ctx.r3.u32;
    t_match = MatchScope{};
    t_match.on = true;
    __imp__sub_8243AAB8(ctx, base);
    t_match.on = false;
    if (static_cast<int16_t>(g::ReadU16(base, entity + kLeType)) == kTracerType &&
        g::ReadS32(base, entity + kLeTrType) == kTrLinear) {
      MatchCompare(base, entity);
    }
    REXCVAR_SET(cod3_debug_tracer_match, to_check - 1);
    const auto now = std::chrono::steady_clock::now();
    if (to_check == 1) {
      MatchLog("end");
    } else if (now >= g_match_next) {
      MatchLog("so far");
      g_match_next = now + std::chrono::seconds(1);
    }
    if (On() && CopyOf(base, entity) >= 0) ++g_counts.skipped;  // drawn natively too, as without the check
    return;
  }
  if (On() && CopyOf(base, ctx.r3.u32) >= 0) {
    ++g_counts.skipped;
    return;
  }
  __imp__sub_8243AAB8(ctx, base);
}

// CG_AddLocalEntities 0x8243C850 (D 82430000.c:7330): the game's pass first (it frees and draws its own entities),
// then the native copies at this frame's R.
REX_EXTERN(__imp__sub_8243C850);
REX_HOOK_RAW(sub_8243C850) {
  const FrameCounts spawned = g_counts;  // spawn-side counts since the last frame (unmatched, dropped, guest writes)
  g_counts = FrameCounts{};
  g_counts.unmatched = spawned.unmatched;
  g_counts.dropped = spawned.dropped;
  g_counts.guest_writes = spawned.guest_writes;
  __imp__sub_8243C850(ctx, base);
  if (!On()) {
    if (g_was_on) Forget();  // switched off: nothing kept, nothing drawn
    g_was_on = false;
    return;
  }
  g_was_on = true;
  FrameTracers(base);
}
