// cod3 - animated models drawn between the game's updates (game/pose_blend.h).
//
// [acct2-main] 2026-11-28 round H. FRAMERATE-AUDIT-2026-11-28 G5: above 60 fps the soldiers' limbs move in 60 Hz steps
// while everything else is drawn smoothly. With cod3_server_hz (game/server_step.cpp) the game updates 60 times a
// second, and each drawn frame shows the moving things between their last two updates (server_step's Back()), one
// update behind at most. Their bones are not: only game updates write them, so a frame without an update draws the
// last update's pose. This draws the pose between the same two updates, by the same Back(), as claude-9b-think's
// FINDINGS-ANIM-BLEND proposes (stage 3 of it: every animated model; stage 1, the ridden vehicle's turret and gun, is
// game/ride_bones.cpp, which keeps that one model).
//
// The bones (FINDINGS-ANIM-BLEND, ride_bones.cpp): an animated model (entity +0x1FC) keeps its bones in one buffer,
// [model +0x70] + 0x30, 0x40 bytes a bone (four vec4 rows: the X, Y and Z axes and the origin, in the model's own
// space; w unused), byte model +0xAB of them. Only game updates write them (the animation queue, the scene actors,
// the ragdoll and wheel passes of the physics step, which game/physics_step.cpp runs inside the updates). The node
// draw 0x8242E450 (called from 0x8242EE10, the scene walk RE_RenderScene runs, inside CG_DrawActiveFrame) reads them:
// the skinned draw 0x8242D080 copies them into the frame's allocator (and 0x82427D18, the characters' draw, from
// there), the rigid draw 0x8242CB68 multiplies them by the node's matrix. The render job and the native renderer read
// those copies, never the buffer.
//
// Here:
//  - Snapshot at each update's end (0x8253F438's hook, after the game's code; cod3mp 0x8255FFA8): every model of the
//    animated list (0x82A50E24), its records raw, the last three updates'.
//  - Judge a pair (the last two snapshots) the first time the model is drawn after an update, so models out of view
//    cost only the copy: two updates in a row (the animation's update counter 0x82A2ABC0 +1), the same entity,
//    number, bone buffer, bone count and levels of detail; something moved; not A-B-A (back to the pose before last:
//    two writers, not a motion, FINDINGS-NPCPOSE candidate 1); and no bone that turned more than 45 degrees or moved
//    more than 16 units in one update (a cut to another animation, a ragdoll's first frame, a fast wheel). A guard
//    leaves the whole model as the update left it, so a body never tears.
//  - Blend at the model's first draw of the frame (0x8242E450's hook, before it runs): only if its buffer still holds
//    the last update's pose (no writer since). Each bone that moved gets its rows and origin `back` of the way from the
//    update's pose to the one before; the rows are made orthogonal again, each keeping its lerped length (ride_bones'
//    BlendRecord: a few degrees an update, where a row lerp is what FINDINGS-ANIM-BLEND allows). The w lanes are kept.
//    Later draws of the model in the same frame (shadows, other passes) copy the same pose.
//  - Restore in PutBackDrawn, before any game code: each bone's update bytes back, only where the buffer still holds
//    what was written (PutBackOne's rule). So the game's own code never sees a blended bone: AI, scripts, hit traces,
//    saves and the next update read the update's pose, as they would without this.
// The client game reads tags (effects bolted to a bone, the turret camera) before the frame's draws, so those still
// follow the update's pose, as before; only what is drawn changes. The first-person gun is posed every drawn frame by
// the game itself (0x8244F1D8) and is not in the animated list.
//
// cod3_blend_pose_bones 2 does everything but the writes, for the log; cod3_debug_pose_blend counts every step once a
// second, with the time it took; cod3_debug_pose_blend_trace follows one moving bone of one drawn model, a line a
// frame (tools: fps/fixH/pose.py).
//
// [acct2-main] 2026-11-28 round K (FRAMERATE-AUDIT-2026-11-28 G5 in cod3mp, H2). A cod3mp host draws its soldiers in
// 60 Hz steps too: round J (fps/fixJ, 2-player split screen, cod3_debug_pose_motion_mp) saw a player's body change
// pose 60 times a second at ~100 fps with cod3mp_server_hz 60, and once a frame with 0, whether the per-update
// systems ran with the updates or not. The host draws the game's own entities, posed in G_RunFrame (its tail calls
// the animation queue 0x8250EFF0, then 0x8255FFA8 marks the animated list's models ready to draw, one bit per local
// view at model +0xC0). The same code here, with cod3mp's addresses (below; each found as the twin of the campaign's
// in the translated code, fps/h2): game/mp/server_step_mp.cpp calls AfterUpdate (0x8255FFA8's hook), FrameStart
// (after the frame's updates) and Restore (before them); game/mp/pose_debug_mp.cpp's node draw hook (0x82446458)
// calls AtDraw. Split screen: each view draws each model; the first draw of the frame blends it and every view
// draws that pose. cod3mp has no animation update counter (nor the model's +0xAC stamp: its model struct is 4 bytes
// shorter from there), so the snapshot passes count the updates; and it leaves the vehicles (the rigid draw, entity
// +524 set) as the update left them: the ridden one's parts, the camera and the seat are placed from the update's
// pose, as the campaign's ride_bones.cpp keeps its ridden vehicle. Other machines in a match (clients) run no
// G_RunFrame: nothing is snapshot, nothing changes.
// [rexglue-native thread2] 2026-12-01 VEHICLES V4: cod3mp blends its vehicles too, as the campaign does, all but
// the ridden ones: game/mp/server_step_mp.cpp now finds each split-screen player's (the ps +0x49C handle cod3mp's
// turret camera 0x82460B60 reads) and every other player's, passes their models to FrameStart, and
// game/ride_bones.cpp blends those before the views' cameras read them and the client game seats riders by their tags. cod3mp_debug_vehicle_blend_old 1 is the old path (the proof
// switch).
//  Both programs: an update that took no snapshot (the game paused, its clock going on: FrameStart's `updates` moved
// and no AfterUpdate came) leaves the snapshots behind, so until the next one the update's pose is drawn.
#include "game/pose_blend.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <iterator>  // [rexglue-native thread2] V4: std::begin
#include <thread>
#include <unordered_map>
#include <vector>

#include <rex/cvar.h>
#include <rex/logging.h>

#include "game/guest.h"

REXCVAR_DEFINE_INT32(cod3_blend_pose_bones, 1, "cod3/Game",
                     "Soldiers and other animated models drawn between the game's updates (cod3_server_hz), as their "
                     "positions are, so limbs move smoothly above 60 fps: 1 on, 0 off (the last update's pose until "
                     "the next: 60 Hz steps), 2 verify only (everything but the writes; see cod3_debug_pose_blend). "
                     "Multiplayer: on the machine hosting the match (cod3mp_server_hz), every split-screen view")
    .range(0, 2)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

#if defined(COD3_MP)
// [rexglue-native thread2] 2026-12-01 VEHICLES V4 proof switch (removed at landing): the old path.
REXCVAR_DEFINE_BOOL(cod3mp_debug_vehicle_blend_old, false, "cod3",
                    "Debug: vehicles drawn as the last game update left them (60 Hz steps above 60 fps), as before "
                    "2026-12-01, and no split-screen player's turret blended (cod3_blend_ride_bones)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
#endif

// [rexglue-native thread2 vmalign] 2026-12-07 (owner 19:04: "I see arm and gun models mis-align for a frame or two ...
// there are more issues tied to this mis-matched timing/clock"). The blend at the model's first draw came after the
// client game had already read its tags (CG_DrawActiveFrame reads them before RE_RenderScene's node draws): an effect,
// a light, a linked model or a camera on a bone was placed by the update's pose u while the body was drawn at R, the
// draw moment (CLOCKALIGN pair 5). With this on, every model whose pair is good is blended once at the frame's start,
// inside the same window (FrameStart -> Restore, no game code in between), so the client game's tag reads and the
// draws see one pose at R. Off: the old order (blend at the first draw).
REXCVAR_DEFINE_BOOL(cod3_blend_pose_at_frame_start, true, "cod3/Game",
                    "With cod3_blend_pose_bones, blend each animated model at the start of the drawn frame, before the "
                    "client game reads its tags (effects, lights and models on a bone, bone cameras), so they and the "
                    "body are drawn at the same moment. Off: blended at the model's first draw, as before")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_BOOL(cod3_debug_pose_blend, false, "cod3",
                    "Log once a second what cod3_blend_pose_bones found and did: models tracked and drawn, the pairs "
                    "and why others weren't blended, bones blended and put back, draws outside the frame or on another "
                    "thread, and the time it took")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_INT32(cod3_debug_pose_blend_trace, 0, "cod3",
                     "Debug: for this many drawn frames, one line a frame for one moving bone of one drawn animated "
                     "model (the first found that moves; another when it goes): where it was drawn and where the last "
                     "update left it, in the model's space (also with cod3_blend_pose_bones 0)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

namespace cod3::pose_blend {
namespace {

namespace g = cod3::guest;
using Clock = std::chrono::steady_clock;

#if defined(COD3_MP)
// [acct2-main] 2026-11-28 round K: cod3mp's, each the twin of the campaign's below in the translated code (fps/h2:
// 0x8255FFA8 is 0x8253F438 with these constants; 0x820D2778, the detail level's setter, writes model +0xB4 where the
// campaign's 0x820C2568 writes +0xB8; the node draw 0x82446458 picks the rigid draw 0x82444358 by entity +524).
constexpr uint32_t kAnimatedList = 0x82C2A864;         // +0 the handles, +8 how many (0x8255FFA8; server_step_mp.cpp)
constexpr uint32_t kEntityHandles = 0x82BD1DC0 + 512;  // a handle's low 14 bits * 8: entity, generation
constexpr bool kHasUpdateCounter = false;              // none: the snapshot passes count the updates
constexpr uint32_t kAnimUpdateCounter = 0;
constexpr bool kHasEntNumber = false;                  // the handle (index and generation) names the entity
constexpr uint32_t kEntNumber = 0;
constexpr uint32_t kEntModel = 0x1EC;
constexpr uint32_t kModelLod = 0xB4;  // +0xB4, +0xB8, +0xBC: the levels of detail
constexpr uint32_t kEntVehicle = 524;  // a vehicle's own data: the node draw draws it rigid
#else
constexpr uint32_t kAnimatedList = 0x82A50E24;         // +0 the handles, +8 how many (0x8253F438; server_step.cpp)
constexpr uint32_t kEntityHandles = 0x82A2DAD0 + 512;  // a handle's low 14 bits * 8: entity, generation
constexpr bool kHasUpdateCounter = true;
constexpr uint32_t kAnimUpdateCounter = 0x82A2ABC0;    // the animation's update counter (ride_bones.cpp)
constexpr bool kHasEntNumber = true;
constexpr uint32_t kEntNumber = 500;
constexpr uint32_t kEntModel = 0x1FC;
constexpr uint32_t kModelLod = 0xB8;  // +0xB8, +0xBC, +0xC0: the levels of detail
constexpr uint32_t kEntVehicle = 540;  // a vehicle's own data (server_step.cpp kEntVehicleInfo): drawn rigid
#endif
constexpr uint32_t kModelBones = 0x70;
constexpr uint32_t kModelBoneCount = 0xAB;
constexpr uint32_t kNodeModel = 0x5C;   // the node draw's scene node: its model
constexpr uint32_t kNodeEntity = 0x60;  // and its entity
constexpr uint32_t kRecords = 0x30;
constexpr uint32_t kRecordSize = 0x40;
constexpr uint32_t kMaxBones = 255;
constexpr int32_t kMaxListed = 4096;
// A turn of more than 45 degrees in one update: the trace of the two rotations' product under 1 + 2 cos 45.
constexpr float kMinTurnTrace = 2.41421356f;
constexpr float kMaxBoneMove = 16.0f;  // units, in the model's space, in one update (1/60 s: 960 units a second)

bool ValidGuest(uint32_t p) { return p >= 0x10000 && (p & 3) == 0; }

float LoadF(const uint8_t* p) {
  uint32_t v;
  std::memcpy(&v, p, 4);
  v = __builtin_bswap32(v);
  float f;
  std::memcpy(&f, &v, 4);
  return f;
}
void StoreF(uint8_t* p, float f) {
  uint32_t v;
  std::memcpy(&v, &f, 4);
  v = __builtin_bswap32(v);
  std::memcpy(p, &v, 4);
}

// A bone record: three axis rows, then the origin (row vectors: a point p goes to p * rows + origin).
struct Mat {
  float r[3][3];
  float o[3];
};
Mat Load(const uint8_t* rec) {
  Mat m;
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j) m.r[i][j] = LoadF(rec + 16 * i + 4 * j);
  for (int j = 0; j < 3; ++j) m.o[j] = LoadF(rec + 48 + 4 * j);
  return m;
}
// The rows and the origin into a record in guest byte order; each row's w lane (+12, +28, +44, +60) is left as it is.
void Store(uint8_t* rec, const Mat& m) {
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j) StoreF(rec + 16 * i + 4 * j, m.r[i][j]);
  for (int j = 0; j < 3; ++j) StoreF(rec + 48 + 4 * j, m.o[j]);
}
float Dot(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
void Cross(const float a[3], const float b[3], float out[3]) {
  out[0] = a[1] * b[2] - a[2] * b[1];
  out[1] = a[2] * b[0] - a[0] * b[2];
  out[2] = a[0] * b[1] - a[1] * b[0];
}
float Len(const float a[3]) { return std::sqrt(Dot(a, a)); }
bool Finite(const Mat& m) {
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j)
      if (!std::isfinite(m.r[i][j])) return false;
  return std::isfinite(m.o[0]) && std::isfinite(m.o[1]) && std::isfinite(m.o[2]);
}

// Whether a's axes turn to b's by more than 45 degrees: the trace of b's rows times a's, the rows' lengths divided out
// (ride_bones.cpp's TurnDeg without the arc cosine). A degenerate row counts as a big turn.
bool TurnsFar(const Mat& a, const Mat& b) {
  float tr = 0.0f;
  for (int i = 0; i < 3; ++i) {
    const float la = Len(a.r[i]), lb = Len(b.r[i]);
    if (la < 1e-6f || lb < 1e-6f) return true;
    tr += Dot(a.r[i], b.r[i]) / (la * lb);
  }
  return tr < kMinTurnTrace;
}
float Move2(const Mat& a, const Mat& b) {
  const float d[3] = {b.o[0] - a.o[0], b.o[1] - a.o[1], b.o[2] - a.o[2]};
  return Dot(d, d);
}

// `back` of the way from cur to prev: the rows and the origin lerped, the rows made orthogonal again (with cur's
// handedness), each with its lerped length. False for a degenerate record (then it is left as the update left it).
// The same as ride_bones.cpp's BlendRecord (claude-9b-think), copied so that the two stages stay apart.
bool BlendRecord(const Mat& prev, const Mat& cur, float back, Mat& out) {
  float v[3][3], len[3];
  for (int i = 0; i < 3; ++i) {
    for (int j = 0; j < 3; ++j) v[i][j] = cur.r[i][j] + (prev.r[i][j] - cur.r[i][j]) * back;
    len[i] = Len(cur.r[i]) + (Len(prev.r[i]) - Len(cur.r[i])) * back;
  }
  float x[3], y[3], z[3], c[3];
  const float lx = Len(v[0]);
  if (lx < 1e-6f) return false;
  for (int j = 0; j < 3; ++j) x[j] = v[0][j] / lx;
  const float d = Dot(v[1], x);
  for (int j = 0; j < 3; ++j) y[j] = v[1][j] - d * x[j];
  const float ly = Len(y);
  if (ly < 1e-6f) return false;
  for (int j = 0; j < 3; ++j) y[j] /= ly;
  Cross(x, y, z);
  Cross(cur.r[0], cur.r[1], c);
  const float hand = Dot(c, cur.r[2]) < 0.0f ? -1.0f : 1.0f;
  for (int j = 0; j < 3; ++j) {
    out.r[0][j] = x[j] * len[0];
    out.r[1][j] = y[j] * len[1];
    out.r[2][j] = z[j] * hand * len[2];
    out.o[j] = cur.o[j] + (prev.o[j] - cur.o[j]) * back;
  }
  return true;
}

struct Snap {
  uint32_t counter = 0;  // the animation's update counter when it was taken
  int32_t lod[3] = {};
  std::vector<uint8_t> raw;  // the records as the update left them, in guest byte order
};

enum class Pair : int8_t { kUnjudged, kNo, kYes };

struct Track {
  uint32_t ent = 0, bones = 0, n = 0;
  int32_t number = -1;
  Snap snap[3];  // [0] the last update's, [1] the one before, [2] the one before that
  int have = 0;
  uint64_t seen = 0;        // the snapshot pass that last found it in the animated list
  Pair pair = Pair::kUnjudged;
  uint64_t drawn_frame = 0;  // the frame it was last drawn in (blended or not)
  float max_move = 0.0f;     // the pair's largest bone move (units), for the trace's choice
  int moving_bone = -1;      // the pair's bone that moved the most
};

std::unordered_map<uint32_t, Track> g_tracks;  // by model; game thread
uint64_t g_pass = 0;                           // snapshot passes (game updates seen)

struct Written {
  uint32_t at;                 // the record's guest address
  uint8_t update[kRecordSize];  // as the update left it
  uint8_t blend[kRecordSize];   // as written
};
std::vector<Written> g_written;

// This frame's window: from FrameStart to the next Restore. Game thread.
bool g_window = false;
int g_mode = 0;
float g_back = 0.0f;
uint32_t g_skip[kMaxSkip] = {};  // [rexglue-native thread2] V4: every ridden vehicle (ride_bones' slots)
uint64_t g_frame = 0;
// [acct2-main] round K: the snapshot pass and the caller's update count at the last FrameStart, and whether an update
// went by without a snapshot since the last one (then nothing is blended until the next snapshot).
uint64_t g_start_pass = 0, g_start_updates = 0;
bool g_stale = false;
// The thread that ran FrameStart (the game's main thread). The node draw is checked against it before it touches
// anything here, so a draw on another thread (none is expected: RE_RenderScene runs inside CG_DrawActiveFrame) only
// counts itself.
std::atomic<std::thread::id> g_frame_thread{};
std::atomic<uint64_t> g_other_thread{0};
uint32_t g_last_node_model = 0;  // the last node draw's model this frame (a model's parts come one after another)

// cod3_debug_pose_blend's counts (game thread).
struct Counts {
  uint64_t passes = 0, tracked = 0, frames = 0, drawn = 0;
  uint64_t pairs = 0, too_few = 0, not_consecutive = 0, changed_shape = 0, still = 0, aba = 0, guard_turn = 0,
           guard_move = 0, not_finite = 0;
  uint64_t blended = 0, blended_bones = 0, verified = 0, changed_since_update = 0, skipped = 0;
  uint64_t vehicles = 0, stale_frames = 0;  // [acct2-main] round K
  uint64_t early = 0;  // [vmalign] models blended at the frame's start (cod3_blend_pose_at_frame_start)
  uint64_t restored = 0, kept = 0, outside = 0;
  double snap_us = 0.0, blend_us = 0.0;
  float max_move = 0.0f;
};
Counts g_counts;
Clock::time_point g_log_next{};
// [rexglue-native thread2 helper] 2026-12-01 ridetest: Vehicles()' totals (cod3_debug_vehicle_counters), never reset.
std::atomic<uint64_t> g_veh_drawn{0}, g_veh_blended{0}, g_veh_ridden{0}, g_veh_old{0}, g_veh_changed{0},
    g_veh_verified{0};

// cod3_debug_pose_blend_trace: the model and bone followed.
struct TraceState {
  int32_t asked = 0, left = 0;
  uint32_t model = 0;
  int bone = -1;
  int32_t number = -1;
  uint64_t last_drawn = 0;
} g_trace;

void MaybeLog() {
  if (!REXCVAR_GET(cod3_debug_pose_blend)) return;
  const auto now = Clock::now();
  if (now < g_log_next) return;
  const bool first = g_log_next == Clock::time_point{};
  g_log_next = now + std::chrono::seconds(1);
  if (!first) {
    const Counts& c = g_counts;
    REXLOG_INFO("cod3: pose blend: mode {} updates {} (models tracked {:.1f} an update, snapshots {:.0f} us); frames {}: "
                "models drawn {} (pairs {}; not blended: one snapshot {}, not in a row {}, model changed {}, still {}, "
                "A-B-A {}, turned > 45 deg {}, moved > {} units {}, not finite {}); blended {} ({} bones, {:.0f} us), "
                "verify only {}, changed since the update {}, left alone (ridden) {}, vehicles {}, frames after an "
                "update without a snapshot {}; put back {} bones, kept {}; "
                "drawn outside the frame {}, on another thread {}; largest move {:.2f} units an update",
                g_mode, c.passes, c.passes ? double(c.tracked) / double(c.passes) : 0.0, c.snap_us, c.frames, c.drawn,
                c.pairs, c.too_few, c.not_consecutive, c.changed_shape, c.still, c.aba, c.guard_turn, kMaxBoneMove,
                c.guard_move, c.not_finite, c.blended, c.blended_bones, c.blend_us, c.verified,
                c.changed_since_update, c.skipped, c.vehicles, c.stale_frames, c.restored, c.kept, c.outside,
                g_other_thread.exchange(0), c.max_move);
  }
  g_counts = Counts{};
}

// The pair snap[1] -> snap[0]: whether it can be drawn between, and its largest bone move.
Pair Judge(Track& t) {
  Counts& c = g_counts;
  if (t.have < 2) {
    ++c.too_few;
    return Pair::kNo;
  }
  const Snap& cur = t.snap[0];
  const Snap& prev = t.snap[1];
  if (cur.counter != prev.counter + 1) {
    ++c.not_consecutive;
    return Pair::kNo;
  }
  if (std::memcmp(cur.lod, prev.lod, sizeof(cur.lod)) != 0 || cur.raw.size() != prev.raw.size()) {
    ++c.changed_shape;
    return Pair::kNo;
  }
  if (std::memcmp(cur.raw.data(), prev.raw.data(), cur.raw.size()) == 0) {
    ++c.still;
    return Pair::kNo;
  }
  if (t.have >= 3 && t.snap[2].raw.size() == cur.raw.size() &&
      std::memcmp(cur.raw.data(), t.snap[2].raw.data(), cur.raw.size()) == 0) {
    ++c.aba;
    return Pair::kNo;
  }
  float max2 = 0.0f;
  int moving = -1;
  for (uint32_t b = 0; b < t.n; ++b) {
    const uint8_t* rp = prev.raw.data() + b * kRecordSize;
    const uint8_t* rc = cur.raw.data() + b * kRecordSize;
    if (std::memcmp(rp, rc, kRecordSize) == 0) continue;
    const Mat mp = Load(rp), mc = Load(rc);
    if (!Finite(mp) || !Finite(mc)) {
      ++c.not_finite;
      return Pair::kNo;
    }
    if (TurnsFar(mp, mc)) {
      ++c.guard_turn;
      return Pair::kNo;
    }
    const float m2 = Move2(mp, mc);
    if (m2 > kMaxBoneMove * kMaxBoneMove) {
      ++c.guard_move;
      return Pair::kNo;
    }
    if (m2 > max2) {
      max2 = m2;
      moving = int(b);
    }
  }
  t.max_move = std::sqrt(max2);
  t.moving_bone = moving;
  c.max_move = std::max(c.max_move, t.max_move);
  ++c.pairs;
  return Pair::kYes;
}

// cod3_debug_pose_blend_trace: one line for the followed model's bone at its draw (after any blend).
void TraceDraw(uint8_t* base, uint32_t model, const Track& t, bool blended) {
  const int32_t asked = REXCVAR_GET(cod3_debug_pose_blend_trace);
  if (asked != g_trace.asked) {
    g_trace = TraceState{};
    g_trace.asked = g_trace.left = asked;
  }
  if (g_trace.left <= 0) return;
  if (g_trace.model && g_frame - g_trace.last_drawn > 120) g_trace.model = 0;  // gone from view: another
  if (!g_trace.model) {
    if (t.pair != Pair::kYes || t.moving_bone < 0 || t.max_move < 0.05f) return;
    g_trace.model = model;
    g_trace.bone = t.moving_bone;
    g_trace.number = t.number;
    REXLOG_INFO("cod3: pose blend trace: following entity {} (model {:08x}, {} bones), bone {} ({:.2f} units an update)",
                t.number, model, t.n, t.moving_bone, t.max_move);
  }
  if (model != g_trace.model || t.number != g_trace.number || g_trace.bone >= int(t.n)) return;
  g_trace.last_drawn = g_frame;
  --g_trace.left;
  const uint32_t rec = t.bones + kRecords + uint32_t(g_trace.bone) * kRecordSize;
  const Mat drawn = Load(base + rec);
  const Mat update = Load(t.snap[0].raw.data() + uint32_t(g_trace.bone) * kRecordSize);
  const auto us = std::chrono::duration_cast<std::chrono::microseconds>(Clock::now().time_since_epoch()).count();
  REXLOG_INFO("cod3: pose blend trace: at {} us frame {} update {} mode {} back {:.4f} blended {} drawn {:.4f} {:.4f} "
              "{:.4f} update {:.4f} {:.4f} {:.4f}",
              us, g_frame, g_pass, g_mode, g_back, blended ? 1 : 0, drawn.o[0], drawn.o[1], drawn.o[2], update.o[0],
              update.o[1], update.o[2]);
}

}  // namespace

void BlendTrack(uint8_t* base, uint32_t model, Track& t, bool vehicle);  // [vmalign] below

void AfterUpdate(uint8_t* base) {
  const int mode = REXCVAR_GET(cod3_blend_pose_bones);
  if (mode == 0 && REXCVAR_GET(cod3_debug_pose_blend_trace) <= 0) {
    if (!g_tracks.empty()) g_tracks.clear();
    return;
  }
  const auto t0 = Clock::now();
  ++g_pass;
  Counts& c = g_counts;
  ++c.passes;
  // cod3mp: no counter; this pass is one update (0x8255FFA8 runs once per G_RunFrame)
  const uint32_t counter = kHasUpdateCounter ? g::ReadU32(base, kAnimUpdateCounter) : static_cast<uint32_t>(g_pass);
  const uint32_t handles = g::ReadU32(base, kAnimatedList);
  const int32_t count = std::min<int32_t>(g::ReadS32(base, kAnimatedList + 8), kMaxListed);
  for (int32_t i = 0; ValidGuest(handles) && i < count; ++i) {
    // The entity a handle names (server_step.cpp's AnimatedEntity).
    const uint32_t h = g::ReadU32(base, handles + 4 * i);
    const uint32_t index = h & 0x3FFF;
    if (index >= 4096) continue;
    const uint32_t slot = kEntityHandles + 8 * index;
    if (g::ReadU32(base, slot + 4) != (h >> 14)) continue;
    const uint32_t ent = g::ReadU32(base, slot);
    if (!ValidGuest(ent)) continue;
    const uint32_t model = g::ReadU32(base, ent + kEntModel);
    if (!ValidGuest(model)) continue;
    const uint32_t bones = g::ReadU32(base, model + kModelBones);
    const uint32_t n = g::ReadU8(base, model + kModelBoneCount);
    if (!ValidGuest(bones) || n == 0 || n > kMaxBones) continue;
    const int32_t number = kHasEntNumber ? g::ReadS32(base, ent + kEntNumber) : static_cast<int32_t>(h);
    Track& t = g_tracks[model];
    if (t.ent != ent || t.bones != bones || t.n != n || t.number != number) {
      t = Track{};  // a new model here, or this one changed: start again
      t.ent = ent;
      t.bones = bones;
      t.n = n;
      t.number = number;
    }
    if (t.seen == g_pass) continue;  // listed twice
    // The snapshots move down one; the new one is this update's.
    std::swap(t.snap[2], t.snap[1]);
    std::swap(t.snap[1], t.snap[0]);
    Snap& cur = t.snap[0];
    cur.counter = counter;
    for (int k = 0; k < 3; ++k) cur.lod[k] = g::ReadS32(base, model + kModelLod + 4 * k);
    cur.raw.assign(base + bones + kRecords, base + bones + kRecords + n * kRecordSize);
    t.have = std::min(t.have + 1, 3);
    t.seen = g_pass;
    t.pair = Pair::kUnjudged;
    ++c.tracked;
  }
  // Models no longer listed (freed, or out of the animated list) go.
  for (auto it = g_tracks.begin(); it != g_tracks.end();) {
    if (it->second.seen != g_pass) {
      if (g_trace.model == it->first) g_trace.model = 0;
      it = g_tracks.erase(it);
    } else {
      ++it;
    }
  }
  c.snap_us += std::chrono::duration<double, std::micro>(Clock::now() - t0).count();
}

bool VehicleBlendOld() {
#if defined(COD3_MP)
  return REXCVAR_GET(cod3mp_debug_vehicle_blend_old);
#else
  return false;
#endif
}

void FrameStart(uint8_t* base, float back, uint32_t skip_model, uint64_t updates) {
  uint32_t skip[kMaxSkip] = {};
  skip[0] = skip_model;
  FrameStart(base, back, skip, updates);
}

void FrameStart(uint8_t* base, float back, const uint32_t (&skip_models)[kMaxSkip], uint64_t updates) {
  Restore(base);  // a blend nothing put back (only where the buffer still holds it)
  MaybeLog();
  g_mode = REXCVAR_GET(cod3_blend_pose_bones);
  ++g_frame;
  ++g_counts.frames;
  // [acct2-main] round K: a snapshot since the last frame is fresh; an update without one (paused: the clock went on,
  // G_RunFrame didn't run) makes the last two stale until the next.
  if (g_pass != g_start_pass) {
    g_stale = false;
  } else if (updates != g_start_updates) {
    g_stale = true;
  }
  g_start_pass = g_pass;
  g_start_updates = updates;
  if (g_stale) ++g_counts.stale_frames;
  g_back = g_stale ? 0.0f : std::clamp(back, 0.0f, 1.0f);
  for (int i = 0; i < kMaxSkip; ++i) g_skip[i] = skip_models[i];
  g_frame_thread.store(std::this_thread::get_id(), std::memory_order_relaxed);
  g_last_node_model = 0;
  g_window = !g_tracks.empty();
  // [vmalign] cod3_blend_pose_at_frame_start: every model listed at the last update, blended now, before the client
  // game reads a tag of it; AtDraw then finds it drawn this frame and leaves it. A model the update did not list
  // (t.seen behind) is left as it is, as AtDraw would find no pair for it.
  if (g_window && g_mode != 0 && g_back > 0.0f && REXCVAR_GET(cod3_blend_pose_at_frame_start)) {
    for (auto& [model, t] : g_tracks) {
      if (t.seen != g_pass || t.drawn_frame == g_frame) continue;
      t.drawn_frame = g_frame;
      ++g_counts.early;
      const bool vehicle = ValidGuest(t.ent) && g::ReadU32(base, t.ent + kEntVehicle) != 0;
      BlendTrack(base, model, t, vehicle);
    }
  }
}

uint64_t EarlyBlends() { return g_counts.early; }

void AtDraw(uint8_t* base, uint32_t node) {
  if (std::this_thread::get_id() != g_frame_thread.load(std::memory_order_relaxed)) {
    g_other_thread.fetch_add(1, std::memory_order_relaxed);
    return;
  }
  if (g_tracks.empty() || !ValidGuest(node)) return;
  const uint32_t model = g::ReadU32(base, node + kNodeModel);
  if (!ValidGuest(model) || model == g_last_node_model) return;
  g_last_node_model = model;
  const auto it = g_tracks.find(model);
  if (it == g_tracks.end()) return;
  Track& t = it->second;
  Counts& c = g_counts;
  if (!g_window) {
    ++c.outside;
    return;
  }
  if (t.drawn_frame == g_frame) return;  // drawn already this frame (or blended at its start): the same pose again
  t.drawn_frame = g_frame;
  ++c.drawn;
  // [rexglue-native thread2 helper] 2026-12-01 ridetest: is it a vehicle (counted for Vehicles(); nothing else uses it)
  const uint32_t drawn_ent = g::ReadU32(base, node + kNodeEntity);
  const bool vehicle = ValidGuest(drawn_ent) && g::ReadU32(base, drawn_ent + kEntVehicle) != 0;
  BlendTrack(base, model, t, vehicle);
}

// [vmalign] The blend of one tracked model by g_back (AtDraw's, and FrameStart's with cod3_blend_pose_at_frame_start).
void BlendTrack(uint8_t* base, uint32_t model, Track& t, bool vehicle) {
  Counts& c = g_counts;
  if (vehicle) g_veh_drawn.fetch_add(1, std::memory_order_relaxed);
  // [acct2-main] round K: cod3mp left the vehicles as the update left them; [rexglue-native thread2] V4: now only with
  // its proof switch
  if (VehicleBlendOld()) {
    if (vehicle) {
      ++c.vehicles;
      g_veh_old.fetch_add(1, std::memory_order_relaxed);  // [ridetest]
      return;
    }
  }
  if (t.pair == Pair::kUnjudged) t.pair = Judge(t);
  bool blended = false;
  if (g_mode != 0 && t.pair == Pair::kYes && g_back > 0.0f) {
    if (std::find(std::begin(g_skip), std::end(g_skip), model) != std::end(g_skip)) {
      ++c.skipped;
      if (vehicle) g_veh_ridden.fetch_add(1, std::memory_order_relaxed);  // [ridetest]
    } else if (g::ReadU32(base, model + kModelBones) != t.bones || g::ReadU8(base, model + kModelBoneCount) != t.n ||
               std::memcmp(base + t.bones + kRecords, t.snap[0].raw.data(), t.snap[0].raw.size()) != 0) {
      ++c.changed_since_update;  // a writer after the update: leave the frame as it is
      if (vehicle) g_veh_changed.fetch_add(1, std::memory_order_relaxed);  // [ridetest]
    } else if (g_mode == 2) {
      ++c.verified;
      if (vehicle) g_veh_verified.fetch_add(1, std::memory_order_relaxed);  // [ridetest]
    } else {
      const auto t0 = Clock::now();
      const Snap& cur = t.snap[0];
      const Snap& prev = t.snap[1];
      uint64_t bones_written = 0;
      for (uint32_t b = 0; b < t.n; ++b) {
        const uint8_t* rp = prev.raw.data() + b * kRecordSize;
        const uint8_t* rc = cur.raw.data() + b * kRecordSize;
        if (std::memcmp(rp, rc, kRecordSize) == 0) continue;  // not moved
        Mat out;
        if (!BlendRecord(Load(rp), Load(rc), g_back, out)) continue;
        Written w;
        w.at = t.bones + kRecords + b * kRecordSize;
        std::memcpy(w.update, rc, kRecordSize);
        std::memcpy(w.blend, rc, kRecordSize);  // the w lanes as the update left them
        Store(w.blend, out);
        std::memcpy(base + w.at, w.blend, kRecordSize);
        g_written.push_back(w);
        ++bones_written;
      }
      blended = bones_written > 0;
      if (blended) {
        ++c.blended;
        c.blended_bones += bones_written;
        if (vehicle) g_veh_blended.fetch_add(1, std::memory_order_relaxed);  // [ridetest]
      }
      c.blend_us += std::chrono::duration<double, std::micro>(Clock::now() - t0).count();
    }
  }
  TraceDraw(base, model, t, blended);
}

void Restore(uint8_t* base) {
  g_window = false;
  if (g_written.empty()) return;
  Counts& c = g_counts;
  for (const Written& w : g_written) {
    uint8_t* p = base + w.at;
    if (std::memcmp(p, w.blend, kRecordSize) == 0) {
      std::memcpy(p, w.update, kRecordSize);
      ++c.restored;
    } else {
      ++c.kept;  // written since: that writer's value stays
    }
  }
  g_written.clear();
}

void Forget() {
  g_tracks.clear();
  g_trace.model = 0;
}

// [rexglue-native thread2 helper] 2026-12-01 ridetest (cod3_debug_vehicle_counters).
VehicleTotals Vehicles() {
  VehicleTotals t;
  t.drawn = g_veh_drawn.load(std::memory_order_relaxed);
  t.blended = g_veh_blended.load(std::memory_order_relaxed);
  t.ridden = g_veh_ridden.load(std::memory_order_relaxed);
  t.old_path = g_veh_old.load(std::memory_order_relaxed);
  t.changed = g_veh_changed.load(std::memory_order_relaxed);
  t.verified = g_veh_verified.load(std::memory_order_relaxed);
  return t;
}

}  // namespace cod3::pose_blend
