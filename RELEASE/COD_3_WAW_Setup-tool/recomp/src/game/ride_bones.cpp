// cod3 - the turret and gun of the ridden vehicle between game updates (game/ride_bones.h).
//
// [claude-9b-think] 2026-10-27. Stage 1 of FINDINGS-ANIM-BLEND. FINDINGS-TANK-HULL: in a tank's turret view the
// camera turns smoothly between updates, but the turret and gun move only in updates, a 60 Hz sawtooth. Measured
// 2026-11-07 by acct2-ocr in Black Burn (docs/GAMEPLAY_PATCHES.md 1.7: runs acct2-ocr-ride1 mode 2, -ride2 mode 1:
// every update a pair, no guard tripped, every blend drawn inside the blend, none on another thread).
//
// The bones. An animated model (entity +0x1FC; cod3mp +0x1EC) keeps its bones in one buffer, [model +0x70] + 0x30,
// 0x40 bytes a bone (four vec4 rows: the X, Y and Z axes and the origin, in model space; w unused), byte model +0xAB
// of them. Only game updates write them: the animation queue (0x824F38E8 -> 0x8216E680, inline in G_RunFrame's tail
// 0x82563FC0, no jobs) and the vehicles' own passes in the physics update. 0x8253F438 is G_RunFrame's last call
// (cod3mp 0x8255FFA8). The renderer reads them only while the frame's lists are built: 0x8242E450 -> the vehicle draw
// 0x8242CB68 (each record times the node matrix, the result copied) or the skinned draw 0x8242D080 (a memcpy into the
// frame's allocator); cod3mp's node draw is 0x82446458. The render job (0x82130980 -> 0x8214F770) reads those copies,
// never the buffer. The turret view's camera reads tag_turret's matrix through the same bones (0x82446598 ->
// 0x8254EC98; cod3mp 0x82460B60 -> 0x8256FC98), inside each view's client game frame.
//
// Here, for each vehicle a local player rides:
//  - Snapshot at each update's end (after the game's code): all its records, raw, the last three.
//  - Which bones: (a) those the update changed that kept their place relative to an anchor: tag_turret, tag_barrel,
//    tag_gunner_turret or tag_gunner_barrel. The bone indices come from the game's own lookup (the name's token as
//    the turret camera gets it, then the model's bone of that token). That is the turret, the gun and whatever is
//    mounted on them. (b) [rexglue-native thread2] 2026-12-01 VEHICLES V4 ("the wheels"): with cod3_blend_ride_rest,
//    every other bone the update changed by at most 45 degrees and 16 units (pose_blend.cpp's per-model limits, here
//    per bone: a wheel spinning faster than 45 degrees an update stays as the update left it, the rest still blends).
//  - Blend before the frame's first camera reads tag_turret. Rows and origin are lerped `back` of the way from the
//    update's pose to the one before. The rows are then made orthogonal again, each keeping its lerped length: a turn
//    of a few degrees an update, where a row lerp is what FINDINGS-ANIM-BLEND allows. The w lanes are left as they are.
//  - Restore before any game code. Each bone's update bytes go back only where the buffer still holds what was
//    written (PutBackOne's rule), so a writer in between keeps its value.
//
// Guards (no blend for that update; for the turret group all bones or none, so the turret never tears):
//  - the two snapshots aren't of two updates in a row (the campaign: 0x82A2ABC0, the animation's update counter, +1;
//    cod3mp has none: the server step's tick, which a long frame's one big update jumps);
//  - a different model, bone buffer, bone count or level of detail;
//  - an anchor that turned more than 45 degrees or moved more than 8 units in one update;
//  - a turret bone that turned more than 45 degrees or moved more than 64 units;
//  - A-B-A: the pose went back to the one before last.
// And no blend that frame when a blended bone has changed since the update, or when the clock ran an update that
// took no snapshot (paused: [rexglue-native thread2] 2026-12-01 VEHICLES V3, without it the last update's motion was
// replayed every update's worth of frames while the game stood still).
//
// [rexglue-native thread2] 2026-12-01 VEHICLES V4: cod3mp, every split-screen player. Each local view (local client
// 0-3, the game's own view number) has its own state: its vehicle, snapshots, bones and the bytes it wrote. Before
// this every one of these was a single global (one player's vehicle only: the "last view wins" shape of
// helpers/flicker/HYPOTHESIS.md R3). The blend is done once per frame on the game thread, before any view is drawn,
// so it never depends on which view is being drawn (owner-video/VIDEO.md P16: views finish on several threads);
// two views riding one vehicle (driver and gunner) share the first one's state and blend it once.
//
// cod3_blend_ride_bones 2 does all of it but the writes, for the log. cod3_debug_ride_bones counts every step, and
// whether the renderer drew the model only between the blend and the restore, and on the frame's own thread.
#include "game/ride_bones.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <thread>
#include <vector>

#include <rex/cvar.h>
#include <rex/logging.h>

#include "game/pose_blend.h"  // [rexglue-native thread2] VehicleBlendOld (cod3mp's old path)

// [rexglue-native thread2] 2026-12-01 VEHICLES V3: on by default (measured 2026-11-07, docs/GAMEPLAY_PATCHES.md 1.7);
// 0 is the old path and the proof switch.
REXCVAR_DEFINE_INT32(cod3_blend_ride_bones, 1, "cod3/Game",
                     "The turret and gun of the vehicle you ride drawn between the game's updates, as its hull and "
                     "the camera are: 1 on, 0 off (the last update's pose until the next: 60 Hz steps above 60 fps), "
                     "2 verify only (everything but the writes; see cod3_debug_ride_bones). Multiplayer: on the "
                     "machine hosting the match, each split-screen player's vehicle")
    .range(0, 2)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

// [rexglue-native thread2] 2026-12-01 VEHICLES V4: the ridden vehicle's other moving bones (wheels, tracks). A debug
// proof switch, not a player setting (no F2 row, as cod3_blend_ride_bones has none).
REXCVAR_DEFINE_BOOL(cod3_blend_ride_rest, true, "cod3",
                    "Debug: with cod3_blend_ride_bones, ridden vehicles' other moving parts (wheels) between the "
                    "updates too, each that moved at most 45 degrees and 16 units in one update; false: the turret "
                    "and gun only (as measured 2026-11-07)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

// [rexglue-native thread2 clocksweep] 2026-12-08 VMALIGN 10.8 (CLOCKSWEEP.md 8.4). A turret that snaps in one update
// (an anchor, or a bone fixed to one, over the limits below: a scripted aim, a reset, a player gunner's flick) is a
// step the console draws at the update that made it. The frame draws everything at R, between the last two updates,
// which is before that update's end, so at R the step hasn't happened yet: the turret group is drawn exactly as the
// update before left it (its records copied back, no lerp across the step), and from the next update on it blends
// as usual. Before, the guard left the group at the new pose (u) on a hull drawn at R: the step showed up to one
// update early. Off: as before.
REXCVAR_DEFINE_BOOL(cod3_blend_ride_hold_snaps, true, "cod3",
                    "Debug: with cod3_blend_ride_bones, a turret that snaps in one update is drawn at its pose before "
                    "the snap until the frame's moment reaches that update (false: at the new pose at once, as "
                    "before)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_BOOL(cod3_debug_ride_bones, false, "cod3",
                    "Log once a second what cod3_blend_ride_bones found and did, per split-screen player: the ridden "
                    "vehicle's anchors and blended bones, the guards, A-B-A skips, the restores, and when and where "
                    "the renderer drew it")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

namespace cod3::ride_bones {
namespace {

namespace g = cod3::guest;

#if defined(COD3_MP)
// [rexglue-native thread2] 2026-12-01 cod3mp's, each read from the translated code's twin of the campaign's:
// 0x8256FC98 (the campaign's 0x8254EC98: the model at entity +0x1EC, then 0x82435668), 0x82460B60 (0x82446598:
// tag_turret's token from 0x820E10E0, the name at 0x8206544C), 0x8255FFA8 (0x8253F438: model +0xC0 |= 0xF, one bit a
// view), pose_blend.cpp's levels of detail at +0xB4. dev/waw-decomp/cod3/cod3_relatives.tsv lines 423 and 5686.
constexpr bool kHasEntNumber = false;  // the rider's handle names it (Ridden::handle)
constexpr uint32_t kEntNumber = 0;
constexpr uint32_t kEntModel = 0x1EC;
constexpr uint32_t kModelLod = 0xB4;       // +0xB4, +0xB8, +0xBC: the levels of detail
constexpr uint32_t kModelArmed = 0xC0;     // bits 0-3: to be drawn in view 0-3 (each view's draw clears its own)
constexpr uint32_t kArmedBits = 0xF;
constexpr bool kHasUpdateCounter = false;  // none: the server step's tick (AfterUpdate's update)
constexpr uint32_t kAnimUpdateCounter = 0;
constexpr uint32_t kNameToken = 0x820E10E0;   // (const char*) -> the name's token (as 0x82460B60 gets tag_turret's)
constexpr uint32_t kBoneOfName = 0x82435668;  // (model, token) -> the bone's index, or -1
#else
constexpr bool kHasEntNumber = true;
constexpr uint32_t kEntNumber = 500;       // the entity's own handle (index and generation)
constexpr uint32_t kEntModel = 0x1FC;
constexpr uint32_t kModelLod = 0xB8;       // +0xB8, +0xBC, +0xC0: the levels of detail
constexpr uint32_t kModelArmed = 0xC4;     // bit 0: to be drawn (the draw clears it)
constexpr uint32_t kArmedBits = 0x1;
constexpr bool kHasUpdateCounter = true;
constexpr uint32_t kAnimUpdateCounter = 0x82A2ABC0;
constexpr uint32_t kNameToken = 0x820CEBB8;   // (const char*) -> the name's token (as 0x82446598 gets tag_turret's)
constexpr uint32_t kBoneOfName = 0x8241D820;  // (model, token) -> the bone's index, or -1
#endif
constexpr uint32_t kModelBones = 0x70;
constexpr uint32_t kModelBoneCount = 0xAB;
constexpr uint32_t kNodeModel = 0x5C;      // the node draw's scene node: its model
constexpr uint32_t kRecords = 0x30;
constexpr uint32_t kRecordSize = 0x40;
constexpr uint32_t kMaxBones = 255;
constexpr int kAnchors = 4;
constexpr const char* kAnchorNames[kAnchors] = {"tag_turret", "tag_barrel", "tag_gunner_turret", "tag_gunner_barrel"};
constexpr float kMaxTurnDeg = 45.0f;
constexpr float kMaxAnchorMove = 8.0f;
constexpr float kMaxBoneMove = 64.0f;
constexpr float kMaxRestMove = 16.0f;  // the other bones (pose_blend.cpp's kMaxBoneMove)
constexpr float kRigidRow = 2e-3f;     // the rows relative to an anchor the same within this
constexpr float kRigidOrigin = 0.1f;   // the origin relative to an anchor the same within this (units)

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

// How far (degrees) a's axes turn to b's: the trace of b's rows times a's, the rows' lengths divided out.
float TurnDeg(const Mat& a, const Mat& b) {
  float tr = 0.0f;
  for (int i = 0; i < 3; ++i) {
    const float la = Len(a.r[i]), lb = Len(b.r[i]);
    if (la < 1e-6f || lb < 1e-6f) return 180.0f;
    tr += Dot(a.r[i], b.r[i]) / (la * lb);
  }
  return std::acos(std::clamp((tr - 1.0f) * 0.5f, -1.0f, 1.0f)) * 57.29578f;
}
float MoveUnits(const Mat& a, const Mat& b) {
  const float d[3] = {b.o[0] - a.o[0], b.o[1] - a.o[1], b.o[2] - a.o[2]};
  return Len(d);
}

// b relative to the anchor a (b = rel * a): b's rows in a's axes, b's origin from a's in a's axes.
Mat Relative(const Mat& a, const Mat& b) {
  Mat rel;
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j) rel.r[i][j] = Dot(b.r[i], a.r[j]);
  const float d[3] = {b.o[0] - a.o[0], b.o[1] - a.o[1], b.o[2] - a.o[2]};
  for (int j = 0; j < 3; ++j) rel.o[j] = Dot(d, a.r[j]);
  return rel;
}
bool SameRelative(const Mat& x, const Mat& y) {
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j)
      if (std::fabs(x.r[i][j] - y.r[i][j]) > kRigidRow) return false;
  for (int j = 0; j < 3; ++j)
    if (std::fabs(x.o[j] - y.o[j]) > kRigidOrigin) return false;
  return true;
}

// `back` of the way from cur to prev: the rows and the origin lerped, the rows made orthogonal again (with cur's
// handedness), each with its lerped length. False for a degenerate record (then nothing is written for it).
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
  uint64_t counter = 0;  // the update's number when it was taken
  int32_t lod[3] = {};
  uint32_t hash = 0;
  std::vector<uint8_t> raw;  // the records as the update left them, in guest byte order
};

// One local view's ridden vehicle.
struct State {
  uint32_t ent = 0, model = 0, bones = 0, n = 0;
  int32_t number = -1;  // its handle (index and generation)
  int anchor[kAnchors] = {-1, -1, -1, -1};
  bool anchors_looked_up = false;
  Snap snap[3];  // [0] the last update's, [1] the one before, [2] the one before that
  int have = 0;
  bool pair = false;            // snap[1] -> snap[0] is blended
  std::vector<uint16_t> group;  // the turret and gun bones blended
  std::vector<uint16_t> rest;   // [rexglue-native thread2] V4: the other moving bones blended (wheels)
  std::vector<uint16_t> hold;   // [clocksweep] 10.8: a snapped turret group, drawn as the update before left it
  float turn_deg = 0.0f;        // the pair's largest anchor turn
};

struct Written {
  uint32_t at;  // the record's guest address
  uint8_t before[kRecordSize];
  uint8_t after[kRecordSize];
};

// The log's counts, per view (game thread; the draw counts below are atomics).
struct Counts {
  uint64_t updates = 0, pairs = 0, still = 0, not_consecutive = 0, aba = 0, no_anchor = 0;
  uint64_t guard_anchor_turn = 0, guard_anchor_move = 0, guard_bone_turn = 0, guard_bone_move = 0;
  uint64_t held = 0;  // [clocksweep] 10.8: updates whose snapped turret group is held at the update before
  uint64_t group_bones = 0, rest_bones = 0, rest_guarded = 0, changed_not_group = 0;
  uint64_t frames = 0, blended = 0, verified = 0, no_pair = 0, back0 = 0, changed_since_update = 0, shared = 0,
           stale = 0;
  uint64_t no_slot = 0;  // [rexglue-native thread2] V4: an occupied vehicle with no free slot (slot 4's; never)
  uint64_t restored = 0, kept = 0, undrawn = 0;
  float max_turn = 0.0f;
};

// [rexglue-native thread2] V4: each of these was one global; now one per local view. g_shared[v]: the earlier view
// whose state this view's vehicle uses (-1: its own).
// Slots 0-3: the local views; 4-15: other occupied vehicles, each keeping its slot while it stays occupied.
State g_state[kSlots];
int g_shared[kViews] = {-1, -1, -1, -1};
std::vector<Written> g_written[kSlots];
Counts g_counts[kSlots];
// [rexglue-native thread2 helper] 2026-12-01 ridetest: what MaybeLog's per-second resets took from g_counts, so
// Totals() never goes back (cod3_debug_ride_bones on or off).
Counts g_total[kSlots];
std::chrono::steady_clock::time_point g_log_next{};

std::atomic<uint32_t> g_track_model[kSlots] = {};  // each slot's vehicle's model (0: none)
std::atomic<bool> g_window[kSlots] = {};           // a blend (verify only: its stand-in) is in the buffer
std::atomic<uint64_t> g_frame{0};                  // Blend's calls
std::atomic<uint64_t> g_restored_frame{0};         // the frame whose blends the last Restore put back
std::atomic<std::thread::id> g_frame_thread{};
std::atomic<uint64_t> g_draws_in[kSlots] = {}, g_draws_late[kSlots] = {}, g_draws_window[kSlots] = {};
std::atomic<uint64_t> g_draws_other{0};

// [rexglue-native thread2] V3: AfterUpdate's calls, and at the last Blend those and the clock's updates (pose_blend.cpp
// FrameStart's rule: an update without a snapshot makes the pair stale until the next snapshot).
uint64_t g_pass = 0;
uint64_t g_start_pass = 0, g_start_updates = 0;
bool g_stale = false;

int Mode() {
  if (cod3::pose_blend::VehicleBlendOld()) return 0;  // cod3mp's proof switch: vehicles as the update left them
  return REXCVAR_GET(cod3_blend_ride_bones);
}

uint32_t Hash(const std::vector<uint8_t>& raw) {
  uint32_t h = 2166136261u;
  for (uint8_t b : raw) h = (h ^ b) * 16777619u;
  return h ? h : 1;
}

void Reset(int v) {
  g_state[v] = State{};
  g_track_model[v] = 0;
}

// The anchors' bone indices, by the game's own lookup (the turret camera's two calls). [rexglue-native thread2]
// 2026-12-01: neither call keeps anything. The name's token (0x820CEBB8 NameHash; cod3mp 0x820E10E0) is a pure hash:
// NameHash_Init (0x820A0118; cod3mp 0x820B00C0) fills a buffer on the caller's stack with the lower-case name and
// returns hash = hash * 33 + c; no string table, nothing to release. The bone of a token (0x8241D820; cod3mp
// 0x82435668) searches the model (0x82434E60 in cod3mp) and only caches tag_origin's token in a static. So no cache
// is needed; four pairs of calls per vehicle when its state starts.
void LookUpAnchors(PPCContext& ctx, uint8_t* base, int v, State& s) {
  s.anchors_looked_up = true;
  g::Call call(ctx, base);
  for (int a = 0; a < kAnchors; ++a) {
    const uint32_t name = call.PushString(kAnchorNames[a]);
    const uint32_t token = uint32_t(call.Invoke(kNameToken, {name}));
    if (!token) continue;
    const int32_t index = int32_t(uint32_t(call.Invoke(kBoneOfName, {s.model, token})));
    if (index >= 0 && uint32_t(index) < s.n) s.anchor[a] = index;
  }
  if (REXCVAR_GET(cod3_debug_ride_bones))
    REXLOG_INFO("cod3: ride bones: slot {}: vehicle {:08x} (model {:08x}, {} bones): tag_turret {}, tag_barrel {}, "
                "tag_gunner_turret {}, tag_gunner_barrel {} (-1: none)",
                v, uint32_t(s.number), s.model, s.n, s.anchor[0], s.anchor[1], s.anchor[2], s.anchor[3]);
}

// [ridetest] g_total's sum: the fields Totals() reports.
void AddTo(Counts& sum, const Counts& c) {
  sum.updates += c.updates;
  sum.pairs += c.pairs;
  sum.guard_anchor_turn += c.guard_anchor_turn;
  sum.guard_anchor_move += c.guard_anchor_move;
  sum.guard_bone_turn += c.guard_bone_turn;
  sum.guard_bone_move += c.guard_bone_move;
  sum.held += c.held;
  sum.frames += c.frames;
  sum.blended += c.blended;
  sum.verified += c.verified;
  sum.no_pair += c.no_pair;
  sum.back0 += c.back0;
  sum.stale += c.stale;
  sum.shared += c.shared;
  sum.changed_since_update += c.changed_since_update;
  sum.restored += c.restored;
  sum.kept += c.kept;
  sum.undrawn += c.undrawn;
}

void MaybeLog() {
  if (!REXCVAR_GET(cod3_debug_ride_bones)) return;
  const auto now = std::chrono::steady_clock::now();
  if (now < g_log_next) return;
  const bool first = g_log_next == std::chrono::steady_clock::time_point{};
  g_log_next = now + std::chrono::seconds(1);
  const uint64_t other = g_draws_other.exchange(0);
  for (int v = 0; v < kSlots; ++v) {
    const uint64_t in = g_draws_in[v].exchange(0), late = g_draws_late[v].exchange(0);
    const Counts& c = g_counts[v];
    if (!first && (c.updates || c.frames || c.shared || c.no_slot)) {
      const State& s = g_state[v];
      REXLOG_INFO("cod3: ride bones: {} {}: mode {} vehicle {:08x} (model {:08x}, {} bones; anchors {} {} {} {}; "
                  "shares view {}'s): updates {} (pairs {}, still {}, not in a row {}, A-B-A {}, no anchor {}); "
                  "guards: anchor turn {} move {}, bone turn {} move {} (held before the snap {}); {:.1f} turret bones and {:.1f} others a "
                  "pair (others over the limits {}, changed but left {}), largest turn {:.2f} deg an update; frames "
                  "{}: blended {}, verify only {}, no pair {}, back 0 {}, stale (an update without the game) {}, "
                  "changed since the update {}, blended by the view it shares {}; restored {} bones, kept {}; the "
                  "model drawn inside the blend {}, after its restore {}; blends not drawn {}; any view's draws on "
                  "another thread {}; occupied vehicles with no slot {}",
                  v < kViews ? "view" : "occupied slot", v, Mode(), uint32_t(s.number), s.model, s.n, s.anchor[0], s.anchor[1], s.anchor[2], s.anchor[3],
                  v < kViews ? g_shared[v] : -1, c.updates, c.pairs, c.still, c.not_consecutive, c.aba, c.no_anchor,
                  c.guard_anchor_turn, c.guard_anchor_move, c.guard_bone_turn, c.guard_bone_move, c.held,
                  c.pairs ? double(c.group_bones) / double(c.pairs) : 0.0,
                  c.pairs ? double(c.rest_bones) / double(c.pairs) : 0.0, c.rest_guarded, c.changed_not_group,
                  c.max_turn, c.frames, c.blended, c.verified, c.no_pair, c.back0, c.stale, c.changed_since_update,
                  c.shared, c.restored, c.kept, in, late, c.undrawn, other, c.no_slot);
    }
    AddTo(g_total[v], c);  // [ridetest]
    g_counts[v] = Counts{};
  }
}

// One view's vehicle after an update (ride_bones' AfterUpdate before 12-01, with the view's own state and counts).
void AfterUpdateView(PPCContext& ctx, uint8_t* base, int v, uint32_t vehicle, uint32_t handle, uint64_t update) {
  Counts& counts = g_counts[v];
  const uint32_t model = g::ReadU32(base, vehicle + kEntModel);
  const uint32_t bones = ValidGuest(model) ? g::ReadU32(base, model + kModelBones) : 0;
  const uint32_t n = ValidGuest(model) ? g::ReadU8(base, model + kModelBoneCount) : 0;
  const int32_t number = (kHasEntNumber && !handle) ? g::ReadS32(base, vehicle + kEntNumber) : int32_t(handle);
  if (!ValidGuest(bones) || n == 0 || n > kMaxBones) {
    if (g_state[v].ent) Reset(v);
    return;
  }
  State& s = g_state[v];
  if (s.ent != vehicle || s.model != model || s.bones != bones || s.n != n || s.number != number) {
    Reset(v);
    s.ent = vehicle;
    s.model = model;
    s.bones = bones;
    s.n = n;
    s.number = number;
  }
  if (!s.anchors_looked_up) LookUpAnchors(ctx, base, v, s);
  g_track_model[v] = model;
  ++counts.updates;
  // The snapshots move down one; the new one is this update's.
  std::swap(s.snap[2], s.snap[1]);
  std::swap(s.snap[1], s.snap[0]);
  Snap& cur = s.snap[0];
  cur.counter = kHasUpdateCounter ? uint64_t(g::ReadU32(base, kAnimUpdateCounter)) : update;
  for (int i = 0; i < 3; ++i) cur.lod[i] = g::ReadS32(base, model + kModelLod + 4 * i);
  cur.raw.assign(base + bones + kRecords, base + bones + kRecords + n * kRecordSize);
  cur.hash = Hash(cur.raw);
  s.have = std::min(s.have + 1, 3);
  s.pair = false;
  s.group.clear();
  s.rest.clear();
  s.hold.clear();
  s.turn_deg = 0.0f;
  if (s.have < 2) return;
  const Snap& prev = s.snap[1];
  // The campaign's counter is 32 bits: compared as such, as before.
  const bool in_a_row = kHasUpdateCounter ? uint32_t(cur.counter) == uint32_t(prev.counter) + 1u
                                          : cur.counter == prev.counter + 1;
  if (!in_a_row || std::memcmp(cur.lod, prev.lod, sizeof(cur.lod)) != 0) {
    ++counts.not_consecutive;
    return;
  }
  if (cur.hash == prev.hash) {
    ++counts.still;  // nothing moved in this update
    return;
  }
  if (s.have >= 3 && cur.hash == s.snap[2].hash) {
    ++counts.aba;  // back to the pose before last: two writers, not a motion (NPCPOSE candidate 1)
    return;
  }
  Mat a_prev[kAnchors], a_cur[kAnchors];
  bool any_anchor = false;
  const bool hold_snaps = REXCVAR_GET(cod3_blend_ride_hold_snaps);
  bool snapped = false;
  for (int a = 0; a < kAnchors; ++a) {
    if (s.anchor[a] < 0) continue;
    any_anchor = true;
    a_prev[a] = Load(prev.raw.data() + s.anchor[a] * kRecordSize);
    a_cur[a] = Load(cur.raw.data() + s.anchor[a] * kRecordSize);
    const float turn = TurnDeg(a_prev[a], a_cur[a]);
    if (turn > kMaxTurnDeg) {
      ++counts.guard_anchor_turn;
      if (!hold_snaps) return;
      snapped = true;  // [clocksweep] 10.8: the group is found as usual, then held
    } else if (MoveUnits(a_prev[a], a_cur[a]) > kMaxAnchorMove) {
      ++counts.guard_anchor_move;
      if (!hold_snaps) return;
      snapped = true;
    } else {
      s.turn_deg = std::max(s.turn_deg, turn);
    }
  }
  const bool rest_on = REXCVAR_GET(cod3_blend_ride_rest);
  if (!any_anchor) {
    ++counts.no_anchor;  // a vehicle with no turret: only its other parts, with cod3_blend_ride_rest
    if (!rest_on) return;
  }
  for (uint32_t b = 0; b < s.n; ++b) {
    const uint8_t* rp = prev.raw.data() + b * kRecordSize;
    const uint8_t* rc = cur.raw.data() + b * kRecordSize;
    if (std::memcmp(rp, rc, kRecordSize) == 0) continue;  // not moved
    const Mat mp = Load(rp), mc = Load(rc);
    bool rigid = false;
    for (int a = 0; a < kAnchors && !rigid; ++a)
      rigid = s.anchor[a] >= 0 && SameRelative(Relative(a_prev[a], mp), Relative(a_cur[a], mc));
    if (!rigid) {
      // [rexglue-native thread2] V4: a wheel or another part off the turret, each on its own
      if (!rest_on) {
        ++counts.changed_not_group;
      } else if (!Finite(mp) || !Finite(mc) || TurnDeg(mp, mc) > kMaxTurnDeg || MoveUnits(mp, mc) > kMaxRestMove) {
        ++counts.rest_guarded;  // left as the update left it
      } else {
        s.rest.push_back(uint16_t(b));
      }
      continue;
    }
    if (TurnDeg(mp, mc) > kMaxTurnDeg) {
      ++counts.guard_bone_turn;
      if (!hold_snaps) {
        s.group.clear();
        s.rest.clear();
        return;
      }
      snapped = true;
    } else if (MoveUnits(mp, mc) > kMaxBoneMove) {
      ++counts.guard_bone_move;
      if (!hold_snaps) {
        s.group.clear();
        s.rest.clear();
        return;
      }
      snapped = true;
    }
    s.group.push_back(uint16_t(b));
  }
  if (snapped) {  // [clocksweep] 10.8: the whole turret group at the update before (it never tears)
    s.hold.swap(s.group);
    s.group.clear();
    ++counts.held;
  }
  s.pair = !s.group.empty() || !s.rest.empty() || !s.hold.empty();
  ++counts.pairs;
  counts.group_bones += s.group.size();
  counts.rest_bones += s.rest.size();
  counts.max_turn = std::max(counts.max_turn, s.turn_deg);
}

// The view whose state view v's vehicle uses: an earlier view riding the same entity, else v.
int OwnerView(const Ridden& ridden, int v) {
  for (int w = 0; w < v; ++w)
    if (ridden.ent[w] == ridden.ent[v]) return w;
  return v;
}

// Whether `ent` is one of the others to blend (not a view's: a view's state has it).
bool InOthers(const Ridden& ridden, uint32_t ent) {
  if (!ValidGuest(ent)) return false;
  for (int v = 0; v < kViews; ++v)
    if (ridden.ent[v] == ent) return false;
  const int n = std::min(ridden.others, kOthers);
  for (int i = 0; i < n; ++i)
    if (ridden.other_ent[i] == ent) return true;
  return false;
}

bool Unchanged(uint8_t* base, const State& s, const std::vector<uint16_t>& bones) {
  for (uint16_t b : bones)
    if (std::memcmp(base + s.bones + kRecords + b * kRecordSize, s.snap[0].raw.data() + b * kRecordSize,
                    kRecordSize) != 0)
      return false;
  return true;
}

// [clocksweep] 10.8: the records exactly as the update before left them (its raw bytes, the w lanes included).
void WriteHold(uint8_t* base, int v, const State& s, const std::vector<uint16_t>& bones) {
  const Snap& prev = s.snap[1];
  for (uint16_t b : bones) {
    Written w;
    w.at = s.bones + kRecords + b * kRecordSize;
    std::memcpy(w.before, base + w.at, kRecordSize);
    std::memcpy(w.after, prev.raw.data() + b * kRecordSize, kRecordSize);
    std::memcpy(base + w.at, w.after, kRecordSize);
    g_written[v].push_back(w);
  }
}

void WriteBlend(uint8_t* base, int v, const State& s, const std::vector<uint16_t>& bones, float back) {
  const Snap& cur = s.snap[0];
  const Snap& prev = s.snap[1];
  for (uint16_t b : bones) {
    Written w;
    w.at = s.bones + kRecords + b * kRecordSize;
    std::memcpy(w.before, base + w.at, kRecordSize);
    Mat out;
    if (!BlendRecord(Load(prev.raw.data() + b * kRecordSize), Load(cur.raw.data() + b * kRecordSize), back, out))
      continue;
    std::memcpy(w.after, w.before, kRecordSize);  // the w lanes stay
    for (int i = 0; i < 3; ++i)
      for (int j = 0; j < 3; ++j) StoreF(w.after + 16 * i + 4 * j, out.r[i][j]);
    for (int j = 0; j < 3; ++j) StoreF(w.after + 48 + 4 * j, out.o[j]);
    std::memcpy(base + w.at, w.after, kRecordSize);
    g_written[v].push_back(w);
  }
}

// One slot's blend for this frame (Blend below).
void BlendSlot(uint8_t* base, int v, uint32_t vehicle, float back, int mode) {
  Counts& counts = g_counts[v];
  State& s = g_state[v];
  if (vehicle != s.ent) return;  // no update has seen it yet
  if (!s.pair) {
    ++counts.no_pair;
    return;
  }
  if (g_stale) {
    ++counts.stale;
    return;
  }
  if (back <= 0.0f) {
    ++counts.back0;
    return;
  }
  const float b = std::min(back, 1.0f);
  if (g::ReadU32(base, vehicle + kEntModel) != s.model || g::ReadU32(base, s.model + kModelBones) != s.bones) {
    Reset(v);
    return;
  }
  if (!Unchanged(base, s, s.group) || !Unchanged(base, s, s.rest) || !Unchanged(base, s, s.hold)) {
    ++counts.changed_since_update;  // a writer after the update: leave the frame as it is
    return;
  }
  g_draws_window[v] = 0;
  g_window[v] = true;
  if (mode == 2) {
    ++counts.verified;
    return;
  }
  g_written[v].reserve(s.group.size() + s.rest.size() + s.hold.size());
  WriteBlend(base, v, s, s.group, b);
  WriteBlend(base, v, s, s.rest, b);
  WriteHold(base, v, s, s.hold);
  ++counts.blended;
}

}  // namespace

void AfterUpdate(PPCContext& ctx, uint8_t* base, const Ridden& ridden, uint64_t update) {
  if (Mode() == 0) {
    for (int v = 0; v < kSlots; ++v)
      if (g_state[v].ent) Reset(v);
    for (int v = 0; v < kViews; ++v) g_shared[v] = -1;
    return;
  }
  ++g_pass;
  for (int v = 0; v < kViews; ++v) {
    const uint32_t vehicle = ridden.ent[v];
    if (!ValidGuest(vehicle)) {
      if (g_state[v].ent) Reset(v);
      g_shared[v] = -1;
      continue;
    }
    const int owner = OwnerView(ridden, v);
    if (owner != v) {  // driver and gunner of one vehicle: the first view's state is the vehicle's
      if (g_state[v].ent) Reset(v);
      g_shared[v] = owner;
      continue;
    }
    g_shared[v] = -1;
    AfterUpdateView(ctx, base, v, vehicle, ridden.handle[v], update);
  }
  // [rexglue-native thread2] V4: the others. A slot keeps its vehicle while it stays occupied (its snapshots go on);
  // a vehicle no longer listed frees its slot first; a new one takes a free slot. There is always one: the slots
  // still held are a subset of this list, which has at most kMaxClients (one rider each). "no slot" on slot 4's line
  // proves it stays 0.
  bool used[kSlots] = {};
  for (int v = kViews; v < kSlots; ++v) {
    if (!g_state[v].ent) continue;
    if (InOthers(ridden, g_state[v].ent)) {
      used[v] = true;
    } else {
      Reset(v);
    }
  }
  const int n = std::min(ridden.others, kOthers);
  for (int i = 0; i < n; ++i) {
    const uint32_t vehicle = ridden.other_ent[i];
    if (!InOthers(ridden, vehicle)) continue;
    bool seen = false;  // listed twice
    for (int j = 0; j < i && !seen; ++j) seen = ridden.other_ent[j] == vehicle;
    if (seen) continue;
    int slot = -1;
    for (int v = kViews; v < kSlots && slot < 0; ++v)
      if (g_state[v].ent == vehicle) slot = v;
    for (int v = kViews; v < kSlots && slot < 0; ++v)
      if (!used[v] && !g_state[v].ent) slot = v;
    if (slot < 0) {
      ++g_counts[kViews].no_slot;
      continue;
    }
    used[slot] = true;
    AfterUpdateView(ctx, base, slot, vehicle, ridden.other_handle[i], update);
  }
}

void Blend(uint8_t* base, const Ridden& ridden, float back, uint64_t updates) {
  Restore(base);  // a blend nothing put back (it would fail the check below and stay)
  ++g_frame;
  g_frame_thread = std::this_thread::get_id();
  MaybeLog();
  // [rexglue-native thread2] V3: a snapshot since the last frame is fresh; an update without one (paused: the clock
  // went on, G_RunFrame didn't run) makes the pair stale until the next.
  if (g_pass != g_start_pass) {
    g_stale = false;
  } else if (updates != g_start_updates) {
    g_stale = true;
  }
  g_start_pass = g_pass;
  g_start_updates = updates;
  const int mode = Mode();
  if (mode == 0) return;
  for (int v = 0; v < kViews; ++v) {
    const uint32_t vehicle = ridden.ent[v];
    if (!ValidGuest(vehicle)) continue;
    ++g_counts[v].frames;
    if (OwnerView(ridden, v) != v) {
      ++g_counts[v].shared;  // blended (or not) once, by the first view riding it
      continue;
    }
    BlendSlot(base, v, vehicle, back, mode);
  }
  for (int v = kViews; v < kSlots; ++v) {
    const uint32_t vehicle = g_state[v].ent;
    if (!vehicle || !InOthers(ridden, vehicle)) continue;
    ++g_counts[v].frames;
    BlendSlot(base, v, vehicle, back, mode);
  }
}

void Models(uint8_t* base, const Ridden& ridden, uint32_t out[kSlots]) {
  for (int v = 0; v < kSlots; ++v) out[v] = 0;
  for (int v = 0; v < kViews; ++v)
    out[v] = ValidGuest(ridden.ent[v]) ? g::ReadU32(base, ridden.ent[v] + kEntModel) : 0;
  const int n = std::min(ridden.others, kOthers);
  for (int i = 0; i < n; ++i)
    if (InOthers(ridden, ridden.other_ent[i])) out[kViews + i] = g::ReadU32(base, ridden.other_ent[i] + kEntModel);
}

void Restore(uint8_t* base) {
  bool any = false;
  for (int v = kSlots - 1; v >= 0; --v) {  // the reverse of the writes
    if (!g_window[v].load()) continue;
    any = true;
    Counts& counts = g_counts[v];
    for (auto it = g_written[v].rbegin(); it != g_written[v].rend(); ++it) {
      const Written& w = *it;
      if (std::memcmp(base + w.at, w.after, kRecordSize) == 0) {
        std::memcpy(base + w.at, w.before, kRecordSize);
        ++counts.restored;
      } else {
        ++counts.kept;  // written since the blend: that writer's value stays
      }
    }
    g_written[v].clear();
    if (g_draws_window[v].load() == 0) ++counts.undrawn;
    g_window[v] = false;
  }
  if (any) g_restored_frame = g_frame.load();
}

void AtDraw(uint8_t* base, uint32_t node) {
  if (!ValidGuest(node)) return;
  uint32_t model = 0;
  for (int v = 0; v < kSlots; ++v) {
    const uint32_t track = g_track_model[v].load(std::memory_order_relaxed);
    if (!track) continue;
    if (!model) model = g::ReadU32(base, node + kNodeModel);
    if (model != track || !(g::ReadU32(base, model + kModelArmed) & kArmedBits)) continue;  // not drawn now
    if (g_window[v].load()) {
      ++g_draws_in[v];
      ++g_draws_window[v];
    } else if (g_restored_frame.load() == g_frame.load()) {
      ++g_draws_late[v];  // after this frame's blend was put back: a reader outside the window
    }
    if (std::this_thread::get_id() != g_frame_thread.load()) ++g_draws_other;
    return;  // one vehicle per model
  }
}

void Forget() {
  for (int v = 0; v < kSlots; ++v) Reset(v);
  for (int v = 0; v < kViews; ++v) g_shared[v] = -1;
}

// [rexglue-native thread2 helper] 2026-12-01 ridetest (cod3_debug_vehicle_counters): game thread, as the counts.
ViewTotals Totals(int slot) {
  ViewTotals t;
  if (slot < 0 || slot >= kSlots) return t;
  Counts s = g_total[slot];
  AddTo(s, g_counts[slot]);
  t.ent = g_state[slot].ent;
  t.number = g_state[slot].number;
  t.updates = s.updates;
  t.pairs = s.pairs;
  t.guards = s.guard_anchor_turn + s.guard_anchor_move + s.guard_bone_turn + s.guard_bone_move;
  t.frames = s.frames;
  t.blended = s.blended;
  t.verified = s.verified;
  t.no_pair = s.no_pair;
  t.back0 = s.back0;
  t.stale = s.stale;
  t.shared = s.shared;
  t.changed = s.changed_since_update;
  t.restored = s.restored;
  t.kept = s.kept;
  t.undrawn = s.undrawn;
  return t;
}

}  // namespace cod3::ride_bones
