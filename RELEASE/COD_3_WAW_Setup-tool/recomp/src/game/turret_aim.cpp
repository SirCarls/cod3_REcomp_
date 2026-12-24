// cod3 - the mounted gun drawn at the frame's own aim, and the test mount (game/turret_aim.h has the why and what).
// [rexglue-native thread2 turretaim] 2026-12-07. Read from the decomp (dev/waw-decomp/cod3/decomp):
//   turret_clientaim 0x82559C50 (82550000.c:6198): per axis (pitch, yaw), want = AngleNormalize180(client +0xAC + 4i -
//     entity +0x160 + 4i), held to [info +0x2C + 4i, info +0x34 + 4i] (info = entity +0x220); then moved from entity
//     +0xA0 + 4i by at most *(float*)0x825F4E14 (the update's seconds) x *(float*)0x826A2508 (300); written to +0xA0,
//     +0xA4 (+0xA8 = 0); a held or limited aim puts the view back on the gun (SetClientViewAngle 0x82540168); then
//     0x8244B2B0(entity, 1) sets the aim tags (82440000.c: tag_aim and tag_aim_animated to (pitch, yaw, 0),
//     tag_aim_animatedY to (0, yaw, 0), tag_aim_animatedP to (pitch, 0, 0), through 0x8254D318 -> the bone's
//     controller), and starts or stops the turning sounds (0x82534A28, 0x8252D5B8): it is never called here.
//   turret_use 0x8255FEF0(turret, player) (82550000.c:10161): the use that mounts a gun; client +0x478 = 1,
//     client +0x47C = the gun's handle (entity +500), client +0xD0 |= 0x2000 / 0x4000 / 0x6000 by the gun's kind.
//   G_SpawnTurret 0x82556B78: entity +0x220 points into a pool of 120 turret infos of 0x84 bytes at 0x82A517F0, the
//     first byte 1 while in use.
// The bones: ride_bones.cpp's notes (an animated model at entity +0x1FC, [model +0x70] + 0x30, 0x40 bytes a bone, four
// rows: X, Y, Z axes and the origin, model +0xAB of them; only the updates write them; the renderer and the cameras
// read them while the frame is drawn).
#include "game/turret_aim.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/ppc/intrinsics.h>  // FusedMultiplyAddSingle: the codegen's own fmadds (SDK patch 0358)

REXCVAR_DECLARE(bool, cod3_server_smooth_turret);  // game/server_step.cpp: this module's switch

REXCVAR_DEFINE_INT32(cod3_debug_turret_aim, 0, "cod3/Debug",
                     "Log the mounted gun drawn at the frame's aim (cod3_server_smooth_turret): 1 a line a second and "
                     "a line for each update that turned the gun (its aim, for the top turn speed); 2 also each drawn "
                     "frame's aim")
    .range(0, 2)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_DOUBLE(cod3_test_use_turret, 0.0, "cod3/Debug",
                      "Test only: SECONDS after the program starts, once the player's own camera has been up for 3 s, "
                      "the player mounts the nearest mounted gun through the game's own use (turret_use 0x8255FEF0); "
                      "0: never")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

// [rexglue-native thread2 clocksweep v4] 2026-12-08 TURRETAIM V4 (helpers/clocksweep/v4/V4.md). On by default; off is
// exactly the behavior before (nothing read for it but with cod3_debug_turret_aim, nothing written).
REXCVAR_DEFINE_BOOL(cod3_draw_gunner_gun_at_frame, true, "cod3/Game",
                    "With cod3_server_smooth, the machine gun of a vehicle seat the player mans (a gunner seat) "
                    "follows the view in every drawn frame, posed by the game's own rule for that frame's view, "
                    "instead of in steps of the game's update rate (off: as before)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

namespace cod3::turret_aim {
namespace {

namespace g = cod3::guest;

constexpr uint32_t kEntModel = 0x1FC;
constexpr uint32_t kEntNumber = 500;           // the entity's own handle (index and generation)
constexpr uint32_t kEntServerOrigin = 0x150;
constexpr uint32_t kEntClient = 0x210;
constexpr uint32_t kEntTurretInfo = 0x220;
constexpr uint32_t kEntAim = 0xA0;             // the gun's aim: pitch, yaw (and 0), from its base
constexpr uint32_t kEntBaseAngles = 0x160;     // the gun's base angles
constexpr uint32_t kInfoArcMin = 0x2C;         // pitch, yaw
constexpr uint32_t kInfoArcMax = 0x34;         // pitch, yaw
constexpr uint32_t kTurretPool = 0x82A517F0;
constexpr uint32_t kTurretInfoSize = 0x84;
constexpr uint32_t kTurretInfos = 120;
constexpr uint32_t kTurretRate = 0x826A2508;   // degrees a second (300.0)
constexpr uint32_t kTurretUse = 0x8255FEF0;
constexpr uint32_t kClientViewAngles = 0xAC;
constexpr uint32_t kClientPsFlags = 0xD0;
constexpr uint32_t kPsOnAGun = 0x6000;
constexpr uint32_t kClientGunHandle = 0x47C;
constexpr uint32_t kEntityHandles = 0x82A2DCD0;  // index * 8: the entity, its generation
constexpr uint32_t kModelBones = 0x70;
constexpr uint32_t kModelBoneCount = 0xAB;
constexpr uint32_t kRecords = 0x30;
constexpr uint32_t kRecordSize = 0x40;
constexpr uint32_t kMaxBones = 255;
constexpr uint32_t kAnimUpdateCounter = 0x82A2ABC0;
constexpr uint32_t kNameToken = 0x820CEBB8;   // NameHash (as ride_bones.cpp's LookUpAnchors)
constexpr uint32_t kBoneOfName = 0x8241D820;  // (model, token) -> the bone, or -1

// The aim tags, outermost first (the order they are turned in): the yaw-only one, the two full ones, the pitch-only one.
constexpr int kTags = 4;
constexpr const char* kTagNames[kTags] = {"tag_aim_animatedY", "tag_aim", "tag_aim_animated", "tag_aim_animatedP"};
constexpr bool kTagPitch[kTags] = {false, true, true, true};
constexpr bool kTagYaw[kTags] = {true, true, true, false};

constexpr float kTurnedDeg = 0.3f;     // an aim change this big makes an update pair informative
constexpr float kRigidRow = 2e-3f;     // a bone's rows relative to a tag the same within this
constexpr float kRigidOrigin = 0.1f;   // and its origin (units)
constexpr float kCheckRow = 5e-3f;     // the rule's prediction of a tag's rows within this
constexpr float kCheckOrigin = 0.1f;   // and of its origin
constexpr int kGiveUpPairs = 40;       // informative pairs with no lag that holds: the rule is off for this gun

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
bool Finite(const Mat& m) {
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j)
      if (!std::isfinite(m.r[i][j])) return false;
  return std::isfinite(m.o[0]) && std::isfinite(m.o[1]) && std::isfinite(m.o[2]);
}
// b relative to a (a's rows taken as orthonormal, as the game's bones are): b's rows and origin in a's axes.
Mat Relative(const Mat& a, const Mat& b) {
  Mat rel;
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j) rel.r[i][j] = Dot(b.r[i], a.r[j]);
  const float d[3] = {b.o[0] - a.o[0], b.o[1] - a.o[1], b.o[2] - a.o[2]};
  for (int j = 0; j < 3; ++j) rel.o[j] = Dot(d, a.r[j]);
  return rel;
}
// Relative's inverse: rel put back out in a's frame.
Mat Compose(const Mat& rel, const Mat& a) {
  Mat out;
  for (int i = 0; i < 3; ++i)
    for (int k = 0; k < 3; ++k) out.r[i][k] = rel.r[i][0] * a.r[0][k] + rel.r[i][1] * a.r[1][k] + rel.r[i][2] * a.r[2][k];
  for (int k = 0; k < 3; ++k) out.o[k] = a.o[k] + rel.o[0] * a.r[0][k] + rel.o[1] * a.r[1][k] + rel.o[2] * a.r[2][k];
  return out;
}
bool Close(const Mat& x, const Mat& y, float row, float origin) {
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j)
      if (std::fabs(x.r[i][j] - y.r[i][j]) > row) return false;
  for (int j = 0; j < 3; ++j)
    if (std::fabs(x.o[j] - y.o[j]) > origin) return false;
  return true;
}
bool RowsMoved(const Mat& a, const Mat& b) { return !Close(a, b, 1e-4f, 1e30f); }

// Forward, left and up of angles (pitch, yaw, roll in degrees), as the game's AnglesToAxis (server_step.cpp's copy).
void AnglesToAxis(const float a[3], float axis[3][3]) {
  constexpr float kRad = 3.14159265358979f / 180.0f;
  const float sp = std::sin(a[0] * kRad), cp = std::cos(a[0] * kRad);
  const float sy = std::sin(a[1] * kRad), cy = std::cos(a[1] * kRad);
  const float sr = std::sin(a[2] * kRad), cr = std::cos(a[2] * kRad);
  axis[0][0] = cp * cy;                 axis[0][1] = cp * sy;                 axis[0][2] = -sp;
  axis[1][0] = sr * sp * cy - cr * sy;  axis[1][1] = sr * sp * sy + cr * cy;  axis[1][2] = sr * cp;
  axis[2][0] = cr * sp * cy + sr * sy;  axis[2][1] = cr * sp * sy - sr * cy;  axis[2][2] = cr * cp;
}

// AngleNormalize180 as 0x82559C50 does it (fmod by 360, then into [-180, 180]).
float Normalize180(float a) {
  double d = double(float(std::fmod(double(a), 360.0)));
  if (d > 180.0) d = double(float(d - 360.0));
  if (d < -180.0) d = double(float(d + 360.0));
  return float(d);
}

// A tag's angles for the gun's aim (pitch, yaw): what 0x8244B2B0 gives that tag.
void TagAngles(int tag, const float aim[2], float out[3]) {
  out[0] = kTagPitch[tag] ? aim[0] : 0.0f;
  out[1] = kTagYaw[tag] ? aim[1] : 0.0f;
  out[2] = 0.0f;
}

struct Snap {
  uint32_t counter = 0;  // the animation's update counter when it was taken
  float aim[2] = {};     // the gun's aim (+0xA0, +0xA4) after the update
  std::vector<uint8_t> raw;
};

// What a bone does when its tag turns: counts of pairs where it kept its place relative to each tag (yes) or not
// while that tag turned (no). Its tag: the innermost with yes > 0 and no == 0.
struct BoneLearn {
  uint16_t yes[kTags] = {};
  uint16_t no[kTags] = {};
};

struct Gun {
  uint32_t ent = 0, model = 0, bones = 0, n = 0;
  int32_t number = -1;
  int tag[kTags] = {-1, -1, -1, -1};  // the bone of each aim tag (-1: the model has none)
  Snap snap[3];                       // [0] the last update's
  int have = 0;
  uint64_t updates_at_snap = 0;       // the clock's update count when snap[0] was taken
  std::vector<BoneLearn> learn;
  BoneLearn tag_parent[kTags];        // the same for each tag's origin against the tags turned before it
  int ok[2] = {}, bad[2] = {};        // the rule's checks against the game, each lag (0: the bones follow the aim of
                                      // the same update; 1: of the update before)
  int informative = 0;
  bool off = false;                   // no lag held after kGiveUpPairs informative pairs
};
Gun g_gun;

struct Written {
  uint32_t at;
  uint8_t before[kRecordSize];
  uint8_t after[kRecordSize];
};
std::vector<Written> g_written;

struct Counts {
  uint64_t updates = 0, turned = 0, frames = 0, posed = 0, same = 0, not_ready = 0, stale = 0, changed = 0;
  uint64_t restored = 0, kept = 0;
  float max_lead = 0.0f;  // the largest drawn-vs-update aim difference (degrees)
};
Counts g_counts;
std::chrono::steady_clock::time_point g_log_next{};
const std::chrono::steady_clock::time_point g_program_start = std::chrono::steady_clock::now();

// The test mount's state.
struct TestMount {
  bool done = false;
  int tries = 0;
  double first_person_since = -1.0;
  double last_try = -1e9;
};
TestMount g_mount;

double Seconds() {
  return std::chrono::duration<double>(std::chrono::steady_clock::now() - g_program_start).count();
}

uint32_t EntityOfHandle(uint8_t* base, uint32_t h) {
  const uint32_t index = h & 0x3FFF;
  if (index >= 4096) return 0;
  const uint32_t slot = kEntityHandles + 8 * index;
  if (g::ReadU32(base, slot + 4) != (h >> 14)) return 0;
  const uint32_t ent = g::ReadU32(base, slot);
  return ValidGuest(ent) ? ent : 0;
}

bool IsTurret(uint8_t* base, uint32_t ent) {
  const uint32_t info = g::ReadU32(base, ent + kEntTurretInfo);
  return info >= kTurretPool && info < kTurretPool + kTurretInfos * kTurretInfoSize &&
         (info - kTurretPool) % kTurretInfoSize == 0 && g::ReadU8(base, info) == 1;
}

// The gun the player works (0: none).
uint32_t PlayersGun(uint8_t* base, uint32_t player) {
  if (!ValidGuest(player)) return 0;
  const uint32_t client = g::ReadU32(base, player + kEntClient);
  if (!ValidGuest(client) || !(g::ReadU32(base, client + kClientPsFlags) & kPsOnAGun)) return 0;
  const uint32_t ent = EntityOfHandle(base, g::ReadU32(base, client + kClientGunHandle));
  return ent && IsTurret(base, ent) ? ent : 0;
}

int TagOfBone(const Gun& s, uint32_t b) {
  for (int t = 0; t < kTags; ++t)
    if (s.tag[t] == int(b)) return t;
  return -1;
}

// The innermost tag a bone keeps its place to (-1: none known).
int OwnerOf(const BoneLearn& l) {
  for (int t = kTags - 1; t >= 0; --t)
    if (l.yes[t] > 0 && l.no[t] == 0) return t;
  return -1;
}
// A tag's parent: the innermost tag turned before it whose turn carries its origin (-1: none).
int ParentOf(const Gun& s, int tag) {
  for (int t = tag - 1; t >= 0; --t)
    if (s.tag[t] >= 0 && s.tag_parent[tag].yes[t] > 0 && s.tag_parent[tag].no[t] == 0) return t;
  return -1;
}

// The tags' records turned from the aim `from` to the aim `to`, outermost first, each carried by its parent's turn:
// a tag's rows are its angles' axis times its parent frame (rows = A(angles) P), so the new rows are
// A(to) A(from)^T rows; its origin stays (the turn is about it). out[t] for each tag the model has.
void TurnTags(const Gun& s, const Mat snap_tags[kTags], const float from[2], const float to[2], Mat out[kTags]) {
  for (int t = 0; t < kTags; ++t) {
    if (s.tag[t] < 0) continue;
    Mat m = snap_tags[t];
    const int parent = ParentOf(s, t);
    if (parent >= 0) m = Compose(Relative(snap_tags[parent], snap_tags[t]), out[parent]);
    float af[3], at[3], fa[3][3], ta[3][3];
    TagAngles(t, from, af);
    TagAngles(t, to, at);
    AnglesToAxis(af, fa);
    AnglesToAxis(at, ta);
    float turn[3][3];  // A(to) A(from)^T
    for (int i = 0; i < 3; ++i)
      for (int j = 0; j < 3; ++j) turn[i][j] = ta[i][0] * fa[j][0] + ta[i][1] * fa[j][1] + ta[i][2] * fa[j][2];
    Mat r = m;
    for (int i = 0; i < 3; ++i)
      for (int k = 0; k < 3; ++k) r.r[i][k] = turn[i][0] * m.r[0][k] + turn[i][1] * m.r[1][k] + turn[i][2] * m.r[2][k];
    out[t] = r;
  }
}

// The lag the bones follow the aim with (-1: not known yet or off).
int Lag(const Gun& s) {
  if (s.off) return -1;
  for (int l = 0; l < 2; ++l)
    if (s.ok[l] >= 2 && s.bad[l] * 4 <= s.ok[l]) return l;
  return -1;
}

void LookUpTags(PPCContext& ctx, uint8_t* base, Gun& s) {
  g::Call call(ctx, base);
  for (int t = 0; t < kTags; ++t) {
    const uint32_t name = call.PushString(kTagNames[t]);
    const uint32_t token = uint32_t(call.Invoke(kNameToken, {name}));
    if (!token) continue;
    const int32_t index = int32_t(uint32_t(call.Invoke(kBoneOfName, {s.model, token})));
    if (index >= 0 && uint32_t(index) < s.n) s.tag[t] = index;
  }
  if (REXCVAR_GET(cod3_debug_turret_aim) > 0)
    REXLOG_INFO("cod3: turret aim: gun {:08x} (model {:08x}, {} bones): tag_aim_animatedY {}, tag_aim {}, "
                "tag_aim_animated {}, tag_aim_animatedP {} (-1: none)",
                uint32_t(s.number), s.model, s.n, s.tag[0], s.tag[1], s.tag[2], s.tag[3]);
}

// One turned update pair: which bones each tag carries, and whether the rule predicts the game's own pose.
void Learn(Gun& s) {
  const Snap& cur = s.snap[0];
  const Snap& prev = s.snap[1];
  Mat tp[kTags], tc[kTags];
  bool turned[kTags] = {};
  bool any = false;
  for (int t = 0; t < kTags; ++t) {
    if (s.tag[t] < 0) continue;
    tp[t] = Load(prev.raw.data() + s.tag[t] * kRecordSize);
    tc[t] = Load(cur.raw.data() + s.tag[t] * kRecordSize);
    if (!Finite(tp[t]) || !Finite(tc[t])) return;
    turned[t] = RowsMoved(tp[t], tc[t]);
    any = any || turned[t];
  }
  if (!any) return;
  ++g_counts.turned;
  if (s.learn.size() != s.n) s.learn.assign(s.n, BoneLearn{});
  for (uint32_t b = 0; b < s.n; ++b) {
    if (TagOfBone(s, b) >= 0) continue;
    const uint8_t* rp = prev.raw.data() + b * kRecordSize;
    const uint8_t* rc = cur.raw.data() + b * kRecordSize;
    if (std::memcmp(rp, rc, kRecordSize) == 0) continue;  // not moved: not on the gun's turning part
    const Mat mp = Load(rp), mc = Load(rc);
    if (!Finite(mp) || !Finite(mc)) continue;
    for (int t = 0; t < kTags; ++t) {
      if (s.tag[t] < 0) continue;
      if (Close(Relative(tp[t], mp), Relative(tc[t], mc), kRigidRow, kRigidOrigin)) {
        if (s.learn[b].yes[t] < 60000) ++s.learn[b].yes[t];
      } else if (turned[t]) {
        if (s.learn[b].no[t] < 60000) ++s.learn[b].no[t];
      }
    }
  }
  for (int t = 1; t < kTags; ++t) {  // each tag's origin against the tags turned before it
    if (s.tag[t] < 0) continue;
    for (int u = 0; u < t; ++u) {
      if (s.tag[u] < 0 || !turned[u]) continue;
      const Mat rp = Relative(tp[u], tp[t]), rc = Relative(tc[u], tc[t]);
      bool same = true;
      for (int j = 0; j < 3; ++j) same = same && std::fabs(rp.o[j] - rc.o[j]) <= kRigidOrigin;
      if (same) {
        if (s.tag_parent[t].yes[u] < 60000) ++s.tag_parent[t].yes[u];
      } else if (s.tag_parent[t].no[u] < 60000) {
        ++s.tag_parent[t].no[u];
      }
    }
  }
  // The rule against the game: the tags of this update predicted from the update before by its aim change.
  for (int l = 0; l < 2; ++l) {
    if (s.have < 2 + l) continue;
    const float* from = s.snap[1 + l].aim;
    const float* to = s.snap[l].aim;
    if (std::fabs(Normalize180(to[0] - from[0])) < kTurnedDeg && std::fabs(Normalize180(to[1] - from[1])) < kTurnedDeg)
      continue;
    if (l == 0) ++s.informative;
    Mat predicted[kTags];
    TurnTags(s, tp, from, to, predicted);
    bool good = true;
    for (int t = 0; t < kTags; ++t)
      if (s.tag[t] >= 0 && !Close(predicted[t], tc[t], kCheckRow, kCheckOrigin)) good = false;
    if (good) {
      ++s.ok[l];
    } else {
      ++s.bad[l];
    }
  }
  if (Lag(s) < 0 && s.informative >= kGiveUpPairs && !s.off) {
    s.off = true;
    REXLOG_WARN("cod3: turret aim: gun {:08x}: the aim rule did not match the game's pose in {} turned updates "
                "(lag 0: {} ok {} not, lag 1: {} ok {} not); this gun's camera stays as the updates leave it",
                uint32_t(s.number), s.informative, s.ok[0], s.bad[0], s.ok[1], s.bad[1]);
  }
}

void MaybeLog() {
  const int debug = REXCVAR_GET(cod3_debug_turret_aim);
  if (debug <= 0) return;
  const auto now = std::chrono::steady_clock::now();
  if (now < g_log_next) return;
  const bool first = g_log_next == std::chrono::steady_clock::time_point{};
  g_log_next = now + std::chrono::seconds(1);
  const Counts& c = g_counts;
  if (!first && (c.updates || c.frames)) {
    const Gun& s = g_gun;
    int owned = 0;
    for (const BoneLearn& l : s.learn) owned += OwnerOf(l) >= 0;
    int parents[kTags];
    for (int t = 0; t < kTags; ++t) parents[t] = ParentOf(s, t);
    REXLOG_INFO("cod3: turret aim: gun {:08x} on {}: updates {} (turned {}), lag {} (lag 0 ok {} not {}, lag 1 ok {} "
                "not {}, off {}), bones carried {} (tag parents {} {} {} {}); frames {}: posed {}, at the update's aim "
                "{}, not ready {}, stale {}, changed since the update {}; restored {} kept {}; largest lead {:.2f} deg",
                uint32_t(s.number), s.ent != 0, c.updates, c.turned, Lag(s), s.ok[0], s.bad[0], s.ok[1], s.bad[1],
                s.off, owned, parents[0], parents[1], parents[2], parents[3], c.frames, c.posed, c.same, c.not_ready,
                c.stale, c.changed, c.restored, c.kept, c.max_lead);
  }
  g_counts = Counts{};
}

void ResetGun() {
  g_gun = Gun{};
}

// cod3_test_use_turret: the nearest gun mounted through the game's own use, once the player's camera is up.
void TestMount(PPCContext& ctx, uint8_t* base, uint32_t player, bool first_person) {
  const double at = REXCVAR_GET(cod3_test_use_turret);
  if (at <= 0.0 || g_mount.done || !ValidGuest(player)) return;
  const double now = Seconds();
  if (!first_person) {
    g_mount.first_person_since = -1.0;
    return;
  }
  if (g_mount.first_person_since < 0.0) g_mount.first_person_since = now;
  if (now < at || now - g_mount.first_person_since < 3.0 || now - g_mount.last_try < 2.0) return;
  if (PlayersGun(base, player)) {
    g_mount.done = true;
    return;
  }
  g_mount.last_try = now;
  if (++g_mount.tries > 20) {
    g_mount.done = true;
    REXLOG_WARN("cod3: test use turret: gave up after 20 tries");
    return;
  }
  float me[3];
  for (int i = 0; i < 3; ++i) me[i] = g::ReadF32(base, player + kEntServerOrigin + 4 * i);
  uint32_t best = 0;
  float best_d2 = 0.0f;
  int guns = 0;
  for (uint32_t index = 0; index < 4096; ++index) {
    const uint32_t ent = g::ReadU32(base, kEntityHandles + 8 * index);
    if (!ValidGuest(ent) || !IsTurret(base, ent)) continue;
    ++guns;
    float d2 = 0.0f;
    for (int i = 0; i < 3; ++i) {
      const float d = g::ReadF32(base, ent + kEntServerOrigin + 4 * i) - me[i];
      d2 += d * d;
    }
    if (!best || d2 < best_d2) best = ent, best_d2 = d2;
  }
  if (!best) {
    REXLOG_INFO("cod3: test use turret: try {} at {:.1f} s: no mounted gun in the level", g_mount.tries, now);
    return;
  }
  g::Call call(ctx, base);
  call.Invoke(kTurretUse, {best, player});
  const uint32_t client = g::ReadU32(base, player + kEntClient);
  const uint32_t flags = ValidGuest(client) ? g::ReadU32(base, client + kClientPsFlags) : 0;
  const bool on = PlayersGun(base, player) == best;
  REXLOG_INFO("cod3: test use turret: try {} at {:.1f} s: {} guns, the nearest {:08x} at {:.0f} units: turret_use -> "
              "flags {:08x}, {}",
              g_mount.tries, now, guns, g::ReadU32(base, best + kEntNumber), std::sqrt(best_d2), flags,
              on ? "on the gun" : "not on it");
  if (on) g_mount.done = true;
}

}  // namespace

void AfterUpdate(PPCContext& ctx, uint8_t* base, uint32_t player, bool first_person, uint64_t updates) {
  TestMount(ctx, base, player, first_person);
  // With the switch off the gun is still read (never posed) while cod3_debug_turret_aim is on: the per-update aim
  // lines are the old behavior's top turn speed, for the before/after rows.
  const bool smooth = REXCVAR_GET(cod3_server_smooth_turret);
  if (!smooth && REXCVAR_GET(cod3_debug_turret_aim) == 0) {
    if (g_gun.ent) ResetGun();
    return;
  }
  const uint32_t gun = PlayersGun(base, player);
  if (!gun) {
    if (g_gun.ent) ResetGun();
    return;
  }
  const uint32_t model = g::ReadU32(base, gun + kEntModel);
  const uint32_t bones = ValidGuest(model) ? g::ReadU32(base, model + kModelBones) : 0;
  const uint32_t n = ValidGuest(model) ? g::ReadU8(base, model + kModelBoneCount) : 0;
  const int32_t number = g::ReadS32(base, gun + kEntNumber);
  if (!ValidGuest(bones) || n == 0 || n > kMaxBones) {
    if (g_gun.ent) ResetGun();
    return;
  }
  Gun& s = g_gun;
  if (s.ent != gun || s.model != model || s.bones != bones || s.n != n || s.number != number) {
    ResetGun();
    s.ent = gun;
    s.model = model;
    s.bones = bones;
    s.n = n;
    s.number = number;
    LookUpTags(ctx, base, s);
  }
  ++g_counts.updates;
  std::swap(s.snap[2], s.snap[1]);
  std::swap(s.snap[1], s.snap[0]);
  Snap& cur = s.snap[0];
  cur.counter = g::ReadU32(base, kAnimUpdateCounter);
  cur.aim[0] = g::ReadF32(base, gun + kEntAim);
  cur.aim[1] = g::ReadF32(base, gun + kEntAim + 4);
  cur.raw.assign(base + bones + kRecords, base + bones + kRecords + n * kRecordSize);
  s.have = std::min(s.have + 1, 3);
  s.updates_at_snap = updates;
  if (REXCVAR_GET(cod3_debug_turret_aim) > 0 && s.have >= 2 &&
      (cur.aim[0] != s.snap[1].aim[0] || cur.aim[1] != s.snap[1].aim[1])) {
    const int64_t us =
        std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - g_program_start)
            .count();
    REXLOG_INFO("cod3: turret aim update: at {} us counter {} aim {:.4f} {:.4f} moved {:.4f} {:.4f}", us, cur.counter,
                cur.aim[0], cur.aim[1], Normalize180(cur.aim[0] - s.snap[1].aim[0]),
                Normalize180(cur.aim[1] - s.snap[1].aim[1]));
  }
  if (smooth && s.have >= 2 && cur.counter == s.snap[1].counter + 1u) Learn(s);
}

uint32_t Pose(uint8_t* base, uint32_t player, float seconds, uint64_t updates) {
  Restore(base);  // a pose nothing put back
  MaybeLog();
  if (!REXCVAR_GET(cod3_server_smooth_turret)) return 0;
  Gun& s = g_gun;
  const uint32_t gun = PlayersGun(base, player);
  if (!gun || gun != s.ent) return 0;
  ++g_counts.frames;
  const int lag = Lag(s);
  if (lag < 0 || s.have < 1 + lag) {
    ++g_counts.not_ready;
    return 0;  // the camera and the gun as the update left them (pose_blend's blend for the drawn gun)
  }
  if (updates != s.updates_at_snap) {
    ++g_counts.stale;  // an update with no snapshot (paused): leave it
    return 0;
  }
  if (g::ReadU32(base, gun + kEntModel) != s.model || g::ReadU32(base, s.model + kModelBones) != s.bones) {
    ResetGun();
    return 0;
  }
  const Snap& cur = s.snap[0];
  // The bones as the update left them, or something wrote them since: leave the frame.
  auto unchanged = [&](uint32_t b) {
    return std::memcmp(base + s.bones + kRecords + b * kRecordSize, cur.raw.data() + b * kRecordSize, kRecordSize) ==
           0;
  };
  // This frame's aim, by 0x82559C50's rule at this instant.
  const uint32_t client = g::ReadU32(base, player + kEntClient);
  const uint32_t info = g::ReadU32(base, gun + kEntTurretInfo);
  const float rate = g::ReadF32(base, kTurretRate);
  const float step = rate * std::max(seconds, 0.0f);
  float aim[2];
  for (int i = 0; i < 2; ++i) {
    float want = Normalize180(g::ReadF32(base, client + kClientViewAngles + 4 * i) -
                              g::ReadF32(base, gun + kEntBaseAngles + 4 * i));
    const float hi = g::ReadF32(base, info + kInfoArcMax + 4 * i), lo = g::ReadF32(base, info + kInfoArcMin + 4 * i);
    if (hi < want) {
      want = hi;
    } else if (want < lo) {
      want = lo;
    }
    const float d = Normalize180(want - cur.aim[i]);
    if (step < std::fabs(d)) want = d <= 0.0f ? cur.aim[i] - step : cur.aim[i] + step;
    aim[i] = want;
  }
  const float* bones_aim = s.snap[lag].aim;  // the aim the bones in the buffer were posed for
  const float lead = std::max(std::fabs(Normalize180(aim[0] - cur.aim[0])), std::fabs(Normalize180(aim[1] - cur.aim[1])));
  g_counts.max_lead = std::max(g_counts.max_lead, lead);
  if (REXCVAR_GET(cod3_debug_turret_aim) >= 2)
    REXLOG_INFO("cod3: turret aim frame: {:.5f} s after the update: aim {:.4f} {:.4f} (update's {:.4f} {:.4f})",
                seconds, aim[0], aim[1], cur.aim[0], cur.aim[1]);
  if (std::fabs(Normalize180(aim[0] - bones_aim[0])) < 1e-4f && std::fabs(Normalize180(aim[1] - bones_aim[1])) < 1e-4f) {
    ++g_counts.same;
    return s.model;
  }
  Mat snap_tags[kTags], posed_tags[kTags];
  for (int t = 0; t < kTags; ++t) {
    if (s.tag[t] < 0) continue;
    if (!unchanged(uint32_t(s.tag[t]))) {
      ++g_counts.changed;
      return 0;
    }
    snap_tags[t] = Load(cur.raw.data() + s.tag[t] * kRecordSize);
  }
  TurnTags(s, snap_tags, bones_aim, aim, posed_tags);
  struct Out {
    uint32_t bone;
    Mat m;
  };
  std::vector<Out> outs;  // at most the model's bones (255); a frame on a gun only
  outs.reserve(s.n);
  for (int t = 0; t < kTags; ++t)
    if (s.tag[t] >= 0) outs.push_back({uint32_t(s.tag[t]), posed_tags[t]});
  for (uint32_t b = 0; b < s.learn.size(); ++b) {
    const int owner = OwnerOf(s.learn[b]);
    if (owner < 0 || s.tag[owner] < 0) continue;
    if (!unchanged(b)) {
      ++g_counts.changed;
      return 0;
    }
    outs.push_back({b, Compose(Relative(snap_tags[owner], Load(cur.raw.data() + b * kRecordSize)), posed_tags[owner])});
  }
  for (const Out& o : outs)
    if (!Finite(o.m)) return 0;
  g_written.reserve(outs.size());
  for (const Out& o : outs) {
    Written w;
    w.at = s.bones + kRecords + o.bone * kRecordSize;
    std::memcpy(w.before, base + w.at, kRecordSize);
    std::memcpy(w.after, w.before, kRecordSize);  // the w lanes stay
    for (int i = 0; i < 3; ++i)
      for (int j = 0; j < 3; ++j) StoreF(w.after + 16 * i + 4 * j, o.m.r[i][j]);
    for (int j = 0; j < 3; ++j) StoreF(w.after + 48 + 4 * j, o.m.o[j]);
    std::memcpy(base + w.at, w.after, kRecordSize);
    g_written.push_back(w);
  }
  ++g_counts.posed;
  return s.model;
}

void Restore(uint8_t* base) {
  for (auto it = g_written.rbegin(); it != g_written.rend(); ++it) {
    if (std::memcmp(base + it->at, it->after, kRecordSize) == 0) {
      std::memcpy(base + it->at, it->before, kRecordSize);
      ++g_counts.restored;
    } else {
      ++g_counts.kept;  // written since the pose: that writer's value stays
    }
  }
  g_written.clear();
}

void Forget() { ResetGun(); }

// =====================================================================================================================
// [rexglue-native thread2 clocksweep v4] 2026-12-08 TURRETAIM V4: a vehicle's gunner-seat gun drawn at the frame's view
// (cod3_draw_gunner_gun_at_frame). helpers/clocksweep/v4/V4.md has the whole reading; D = dev/waw-decomp/cod3/decomp.
//
// The game's aim, 0x8255BF00 (D 82550000.c:7614), once per vehicle think (0x8256B460, per update), after the turret
// think 0x8255C508 and before the bone pass 0x8254F4E8 (calls.tsv 8256B740, 8256B74C). With info = vehicle +0x21C:
// when info +0x49C (the gun's tag) is >= 0, info +0x1C8 is the handle of a live entity, the vehicle's +0x308 is >= 1 and
// that entity has a client (+0x210), the aim is that player's view: angles (client +0xAC, +0xB0, 0) -> axis
// (0x82530EA8: forward, left, up) times the transposed axis of the vehicle's own angles (+0x160; 0x825248B0 is a plain
// 3x3 product) -> angles of that (0x825329D8: vectoangles 0x82531240 of the forward row, in [0, 360)), each through
// AngleNormalize180 0x82526BF8 (to 1/65536 of a turn), pitch held to [-def +0x168, def +0x16C] and yaw to
// [-def +0x164, def +0x160] (def = *(0x829B1950 + 4 x the short at info +0x178)), written to +0x460/+0x464 and to
// +0x420/+0x424. No turn rate: the gun takes the view at once. (The tag matrix 0x8254D2A8 fills is overwritten by the
// view's axis before it is read: the frame is the hull's, not the tag's; the tag's origin is read only for the AI's
// target and a trace.) Otherwise (no player) the AI turns it toward a target at def +0x170 an update; never drawn here.
//
// The game's bones, 0x8254F4E8 (D 82540000.c:10355), with info +0x1A0 != 0: tag_gunner_turret gets the angles
// (0, +0x424, 0), tag_gunner_barrel (+0x420, 0, 0) with an offset (x: a random -0.5..0.5 while info +0x188 > 0, the
// firing shake; it uses the game's random seed 0x825F2E94, so it can't be redone here: the update's is kept), each
// through 0x8254ED00 -> 0x8254A6F0 -> 0x825463A8 (D 82540000.c), which writes the bone's record itself (at
// [model +0x70] + 0x30 + (byte model +0x68 + bone) x 0x40): rows = AnglesToAxis(angles) x the skeleton's base rows x
// the parent bone's rows, origin = (base origin + offset x base rows) x the parent's rows + the parent's origin. So a
// tag's rows are A(its own angles) times a mount frame its own aim never changes, and its origin doesn't depend on its
// own aim at all: the drawn pose of the gun is the mount frame turned by A(the frame's aim).
//
// What this does: after each update, the ridden vehicle's records and the gun's aim (snapshots, as turret_aim does for a
// mounted gun). Before the frame's camera, when the player is that vehicle's gunner: the aim by the rule above for the
// view this frame's camera takes and the hull as this frame draws it (server_step.cpp passes both), and the two tags
// and the bones carried by them written at that aim, on the mount as ride_bones draws it (Back() of the way to the
// update before when ride_bones blended the vehicle this frame, else the update's). Before any game code the bytes
// before go back (GunnerRestore, first in PutBackDrawn: this pose sits on ride_bones' blend), only where the buffer still
// holds what was written. The game's aim (+0x420..+0x464), its bullets (the update's own bones: never posed in an
// update) and its random seed are never touched.
//
// Self-checks, both counted in the log (cod3_debug_turret_aim): the rule against the game's own aim at each update (the
// view and hull of that moment, which may have moved since the think: informative only), and the bone model against the
// game's own poses (a tag's mount frame, its rows with its own aim turned out, the same across a turned update pair); a
// pose is drawn only once that holds (lag 0 or 1, turret_aim's rule) and both a yaw and a pitch turn were seen, so the
// bones each tag carries are known. Until then, or when it stops holding, the gun is drawn as before.
namespace {

constexpr uint32_t kVehInfo = 0x21C;
constexpr uint32_t kVehHealth = 0x308;          // < 1: 0x8255BF00 takes the AI's branch
constexpr uint32_t kVehAngles = 0x160;          // the server's angles (the hull of the update)
constexpr uint32_t kInfoGunnerHandle = 0x1C8;   // the gunner's entity handle
constexpr uint32_t kInfoDefIndex = 0x178;       // short: the vehicle's def in 0x829B1950
constexpr uint32_t kInfoGunnerTagsOn = 0x1A0;   // != 0: 0x8254F4E8 poses the gunner tags
constexpr uint32_t kInfoGunTag = 0x49C;         // < 0: 0x8255BF00 returns at once
constexpr uint32_t kInfoGunnerAim = 0x420;      // pitch, yaw (and the copy +0x460, +0x464)
constexpr uint32_t kVehicleDefs = 0x829B1950;
constexpr uint32_t kDefYawMax = 0x160;          // yaw held to [-def +0x164, def +0x160]
constexpr uint32_t kDefYawMinNeg = 0x164;
constexpr uint32_t kDefPitchMinNeg = 0x168;     // pitch held to [-def +0x168, def +0x16C]
constexpr uint32_t kDefPitchMax = 0x16C;
constexpr uint32_t kModelFirstRecord = 0x68;    // byte: the game's records start this many records in (0x8254A648)

constexpr int kGunTags = 2;  // outermost first, as 0x8254F4E8 poses them
constexpr const char* kGunTagNames[kGunTags] = {"tag_gunner_turret", "tag_gunner_barrel"};
constexpr int kYawTag = 0, kPitchTag = 1;
constexpr float kShakeOrigin = 0.6f;    // the barrel's origin moves by the firing shake (x within +-0.5) per update
constexpr float kMountOrigin = 1e-3f;   // a tag's origin the same: nothing under it moved (its own turn never moves it)
constexpr float kRuleDeg = 0.006f;      // the rule against the game's aim: within one 1/65536 turn (0.0055 deg)

// AngleNormalize180 0x82526BF8, instruction for instruction, on every input (5c, rexmatch: the earlier version gave 0
// for |a x 65536/360| >= 2e9 where the game saturates): fmuls by the float 65536/360 (0x8207C754), fctiwz as the
// recompiled code does it (NaN: 0x80000000; >= INT_MAX: INT_MAX; else cvttsd2si, which gives 0x80000000 below the
// range), the low 16 bits, fcfid and frsp, fmuls by 360/65536 (0x8207C758), and 360 off above 180. The argument is
// the double the game's f1 holds (a float widens to it exactly).
float GameAngleNormalize180(double a) {
  const double scaled = double(float(a * double(182.044448852539f)));
  int32_t whole;
  if (std::isnan(scaled)) {
    whole = INT32_MIN;
  } else if (scaled >= double(INT32_MAX)) {
    whole = INT32_MAX;
  } else if (scaled <= -2147483649.0) {
    whole = INT32_MIN;  // cvttsd2si's out-of-range answer
  } else {
    whole = static_cast<int32_t>(scaled);  // toward zero
  }
  const double quantized = double(float(double(int64_t(uint32_t(whole) & 0xFFFFu))));
  const float r = float(quantized * double(0.0054931640625f));
  if (!(double(r) > double(180.0f))) return r;
  return float(double(r) - double(360.0f));
}

// [clocksweep 5c] vectoangles 0x82531240 ported step for step from its recompiled code (cod3_recomp.62.cpp; the
// coordinator's ruling: no std::atan2), its arctangent included: it is inline there (no callee), an arcsine series
// on the smaller of |y| and |x| over the length (CLOCKSWEEP.md 8.9). Each step rounds to single where the recompiled
// code does (double(float(...))), and each fmadds / fmsubs / fnmsubs is the recompiled code's own call,
// rex::ppc::ScalarSingle (one rounding to single and the console's NaN). The constants are read
// from the game's image where it reads them.
constexpr uint32_t kVaZero = 0x82062C54;        // 0.0
constexpr uint32_t kVaOne = 0x82064200;         // 1.0
constexpr uint32_t kVaHalf = 0x82062720;        // 0.5
constexpr uint32_t kVaPi = 0x82063530;          // pi
constexpr uint32_t kVaHalfPi = 0x8207C948;      // pi / 2 (taken off for the steep case)
constexpr uint32_t kVaHalfPiLow = 0x8207C9A8;   // 1.5707960 (added after the far branch's series)
constexpr uint32_t kVaTwo = 0x825CE628;         // 2.0
constexpr uint32_t kVaThird = 0x8207C9A0;       // 0.33333331
constexpr uint32_t kVaFarC5 = 0x826A13D0;       // 0.15
constexpr uint32_t kVaFarC7 = 0x8207C9BC;       // -0.1079625
constexpr uint32_t kVaNearC3 = 0x8207C9AC;      // 0.1666667
constexpr uint32_t kVaNearC5 = 0x8207C9B0;      // 0.075
constexpr uint32_t kVaNearC7 = 0x8207C9C0;      // 0.05398124
constexpr uint32_t kVaYawScale = 0x8207CA04;    // 57.295776 (radians to degrees)
constexpr uint32_t kVaPitchScale = 0x8207CBB4;  // -57.295776
constexpr uint32_t kVaFull = 0x82062BF0;        // 360.0
constexpr uint32_t kVaPitchUp = 0x8207CB3C;     // 270.0 (straight up or down: z > 0)
constexpr uint32_t kVaPitchDown = 0x82062C58;   // 90.0

struct VecToAnglesConstants {
  float zero, one, half, pi, half_pi, half_pi_low, two, third, far_c5, far_c7, near_c3, near_c5, near_c7;
};
// 5c (rexmatch: a NaN's sign differed): written in the recompiled code's own form, so a NaN keeps the sign the game
// gives it: every value a double holding a single, each step the codegen's own call with the operands in the listing's
// order, fabs and fneg as bit operations on the double (never folded into the step before).
using Console = rex::ppc::ScalarSingle;
double FAbs(double d) {
  uint64_t bits;
  std::memcpy(&bits, &d, 8);
  bits &= ~0x8000000000000000ull;
  std::memcpy(&d, &bits, 8);
  return d;
}
double FNeg(double d) {
  uint64_t bits;
  std::memcpy(&bits, &d, 8);
  bits ^= 0x8000000000000000ull;
  std::memcpy(&d, &bits, 8);
  return d;
}

// The inline arctangent: the angle of (x, y) in radians, as 0x82531298..0x82531410 (yaw) and 0x82531460..0x82531564
// (pitch) work it: both are the same steps (f-register names of the listing in the comments).
double GameArctangent(double y, double x, const VecToAnglesConstants& c) {
  const double ay = FAbs(y), ax = FAbs(x);  // f0, f13
  if (Console::Add(ay, ax) == double(c.zero)) return double(c.zero);
  double r2 = Console::Multiply(x, x);  // fmuls f12,f3,f3
  r2 = Console::MultiplyAdd(y, y, r2);  // fmadds f12,f2,f2,f12
  r2 = Console::SquareRoot(r2);  // fsqrts
  const double inverse = Console::Divide(double(c.one), r2);  // fdivs f12,f9,f12
  const bool steep = ax < ay;                       // fcmpu f13,f0; blt
  double t = steep ? Console::Multiply(inverse, ax) : Console::Multiply(inverse, ay);  // fmuls f0,f12,f13 / f0,f12,f0
  double a;
  if (t < double(c.half)) {
    const double t2 = Console::Multiply(t, t), t3 = Console::Multiply(t2, t);
    const double t5 = Console::Multiply(t3, t2), t7 = Console::Multiply(t5, t2);
    double s = Console::Multiply(t5, double(c.near_c5));  // fmuls f11,f11,f31
    s = Console::MultiplyAdd(t7, double(c.near_c7), s);  // fmadds f13,f13,f1,f11
    s = Console::MultiplyAdd(t3, double(c.near_c3), s);  // fmadds f13,f12,f30,f13
    a = Console::Add(s, t);  // fadds f0,f13,f0
  } else {
    double u = Console::Subtract(double(c.one), t);  // fsubs f0,f9,f0
    u = Console::Multiply(u, double(c.half));  // fmuls f0,f0,f10
    u = FAbs(u);                                                    // fabs
    u = Console::SquareRoot(u);  // fsqrts
    const double u2 = Console::Multiply(u, u), u3 = Console::Multiply(u2, u);
    const double u5 = Console::Multiply(u3, u2), u7 = Console::Multiply(u5, u2);
    double s = Console::Multiply(u5, double(c.far_c5));  // fmuls f11,f11,f7
    s = Console::MultiplySubtract(u7, double(c.far_c7), s);  // fmsubs f13,f13,f8,f11
    s = Console::NegativeMultiplySubtract(u3, double(c.third), s);  // fnmsubs f13,f12,f6,f13
    a = Console::NegativeMultiplySubtract(u, double(c.two), s);  // fnmsubs f0,f0,f5,f13
    a = Console::Add(a, double(c.half_pi_low));  // fadds f0,f0,f4
  }
  if (steep) a = Console::Subtract(double(c.half_pi), a);  // fsubs f0,f26,f0
  if (x < double(c.zero)) a = Console::Subtract(double(c.pi), a);  // fsubs f0,f25,f0
  if (y < double(c.zero)) a = FNeg(a);                              // fneg
  return a;
}

void GameVecToAngles(uint8_t* base, const float f[3], float* pitch, float* yaw) {
  const VecToAnglesConstants c{g::ReadF32(base, kVaZero),     g::ReadF32(base, kVaOne),      g::ReadF32(base, kVaHalf),
                               g::ReadF32(base, kVaPi),       g::ReadF32(base, kVaHalfPi),   g::ReadF32(base, kVaHalfPiLow),
                               g::ReadF32(base, kVaTwo),      g::ReadF32(base, kVaThird),    g::ReadF32(base, kVaFarC5),
                               g::ReadF32(base, kVaFarC7),    g::ReadF32(base, kVaNearC3),   g::ReadF32(base, kVaNearC5),
                               g::ReadF32(base, kVaNearC7)};
  const double full = g::ReadF32(base, kVaFull), zero = c.zero;
  const double x = f[0], y = f[1], z = f[2];
  if (y == zero && x == zero) {
    *yaw = c.zero;
    *pitch = z > zero ? g::ReadF32(base, kVaPitchUp) : g::ReadF32(base, kVaPitchDown);
    return;
  }
  double yw = Console::Multiply(GameArctangent(y, x, c), double(g::ReadF32(base, kVaYawScale)));  // fmuls f29,f13,f0
  if (yw < zero) yw = Console::Add(yw, full);
  double forward = Console::Multiply(x, x);  // fmuls f13,f3,f3
  forward = Console::MultiplyAdd(y, y, forward);  // fmadds f13,f0,f0,f13
  forward = Console::SquareRoot(forward);  // fsqrts f3,f13
  double p = Console::Multiply(GameArctangent(z, forward, c), double(g::ReadF32(base, kVaPitchScale)));  // fmuls f0,f0,f13
  if (p < zero) p = Console::Add(p, full);
  *yaw = float(yw);
  *pitch = float(p);
}

// The gun's aim for a view and a hull, by 0x8255BF00's player rule (the header above). out: pitch, yaw.
bool GunnerAimRule(uint8_t* base, uint32_t def, const float view[3], const float hull[3], float out[2]) {
  const float view_angles[3] = {view[0], view[1], 0.0f};  // the game's roll is 0
  float v[3][3], h[3][3];
  AnglesToAxis(view_angles, v);
  AnglesToAxis(hull, h);
  float f[3];  // the forward row of view x hull^T: the view's forward in the hull's axes
  for (int j = 0; j < 3; ++j) f[j] = v[0][0] * h[j][0] + v[0][1] * h[j][1] + v[0][2] * h[j][2];
  if (!std::isfinite(f[0]) || !std::isfinite(f[1]) || !std::isfinite(f[2])) return false;
  float pitch, yaw;
  GameVecToAngles(base, f, &pitch, &yaw);
  pitch = GameAngleNormalize180(pitch);
  yaw = GameAngleNormalize180(yaw);
  const float pitch_lo = -g::ReadF32(base, def + kDefPitchMinNeg), pitch_hi = g::ReadF32(base, def + kDefPitchMax);
  if (pitch < pitch_lo) {
    pitch = pitch_lo;
  } else if (pitch_hi < pitch) {
    pitch = pitch_hi;
  }
  const float yaw_lo = -g::ReadF32(base, def + kDefYawMinNeg), yaw_hi = g::ReadF32(base, def + kDefYawMax);
  if (yaw < yaw_lo) {
    yaw = yaw_lo;
  } else if (yaw_hi < yaw) {
    yaw = yaw_hi;
  }
  out[0] = pitch;
  out[1] = yaw;
  return true;
}

// The player mans this vehicle's gun by 0x8255BF00's test (and 0x8254F4E8 poses its tags). def: the vehicle's def.
bool PlayerIsGunner(uint8_t* base, uint32_t veh, uint32_t player, uint32_t* def_out) {
  if (!ValidGuest(veh) || !ValidGuest(player)) return false;
  const uint32_t info = g::ReadU32(base, veh + kVehInfo);
  if (!ValidGuest(info)) return false;
  if (g::ReadS32(base, info + kInfoGunTag) < 0 || g::ReadU32(base, info + kInfoGunnerTagsOn) == 0) return false;
  if (g::ReadS32(base, veh + kVehHealth) < 1) return false;
  if (EntityOfHandle(base, g::ReadU32(base, info + kInfoGunnerHandle)) != player) return false;
  if (!ValidGuest(g::ReadU32(base, player + kEntClient))) return false;
  const int16_t index = int16_t(g::ReadU16(base, info + kInfoDefIndex));
  if (index < 0) return false;
  const uint32_t def = g::ReadU32(base, kVehicleDefs + 4u * uint32_t(index));
  if (!ValidGuest(def)) return false;
  *def_out = def;
  return true;
}

float Len3(const float a[3]) { return std::sqrt(Dot(a, a)); }
void Cross3(const float a[3], const float b[3], float out[3]) {
  out[0] = a[1] * b[2] - a[2] * b[1];
  out[1] = a[2] * b[0] - a[0] * b[2];
  out[2] = a[0] * b[1] - a[1] * b[0];
}

// A(angles) x m's rows (the tag turned to `angles` in its mount frame) and A(angles)^T x m's rows (its own turn taken
// out: the mount frame). The origin stays: a tag's own turn is about it.
Mat TurnBy(const float angles[3], const Mat& m) {
  float a[3][3];
  AnglesToAxis(angles, a);
  Mat out = m;
  for (int i = 0; i < 3; ++i)
    for (int k = 0; k < 3; ++k) out.r[i][k] = a[i][0] * m.r[0][k] + a[i][1] * m.r[1][k] + a[i][2] * m.r[2][k];
  return out;
}
Mat UnturnBy(const float angles[3], const Mat& m) {
  float a[3][3];
  AnglesToAxis(angles, a);
  Mat out = m;
  for (int i = 0; i < 3; ++i)
    for (int k = 0; k < 3; ++k) out.r[i][k] = a[0][i] * m.r[0][k] + a[1][i] * m.r[1][k] + a[2][i] * m.r[2][k];
  return out;
}
// The angles 0x8254F4E8 gives each tag for an aim (pitch, yaw).
void GunTagAngles(int tag, const float aim[2], float out[3]) {
  out[0] = tag == kPitchTag ? aim[0] : 0.0f;
  out[1] = tag == kYawTag ? aim[1] : 0.0f;
  out[2] = 0.0f;
}

// ride_bones.cpp's BlendRecord (the same rule, so the mount is drawn where ride_bones draws the bones under it): `back`
// of the way from cur to prev, rows and origin lerped, the rows made orthogonal again with cur's handedness, each with
// its lerped length.
bool BlendMount(const Mat& prev, const Mat& cur, float back, Mat& out) {
  float v[3][3], len[3];
  for (int i = 0; i < 3; ++i) {
    for (int j = 0; j < 3; ++j) v[i][j] = cur.r[i][j] + (prev.r[i][j] - cur.r[i][j]) * back;
    len[i] = Len3(cur.r[i]) + (Len3(prev.r[i]) - Len3(cur.r[i])) * back;
  }
  float x[3], y[3], z[3], c[3];
  const float lx = Len3(v[0]);
  if (lx < 1e-6f) return false;
  for (int j = 0; j < 3; ++j) x[j] = v[0][j] / lx;
  const float d = Dot(v[1], x);
  for (int j = 0; j < 3; ++j) y[j] = v[1][j] - d * x[j];
  const float ly = Len3(y);
  if (ly < 1e-6f) return false;
  for (int j = 0; j < 3; ++j) y[j] /= ly;
  Cross3(x, y, z);
  Cross3(cur.r[0], cur.r[1], c);
  const float hand = Dot(c, cur.r[2]) < 0.0f ? -1.0f : 1.0f;
  for (int j = 0; j < 3; ++j) {
    out.r[0][j] = x[j] * len[0];
    out.r[1][j] = y[j] * len[1];
    out.r[2][j] = z[j] * hand * len[2];
    out.o[j] = cur.o[j] + (prev.o[j] - cur.o[j]) * back;
  }
  return true;
}
bool SameOrigin(const Mat& a, const Mat& b, float within) {
  for (int j = 0; j < 3; ++j)
    if (std::fabs(a.o[j] - b.o[j]) > within) return false;
  return true;
}

struct GunSnap {
  uint32_t counter = 0;  // the animation's update counter (0x82A2ABC0) when taken
  float aim[2] = {};     // info +0x420 (pitch), +0x424 (yaw) after the update
  bool gunner = false;   // the player manned it (0x8255BF00's player branch ran)
  std::vector<uint8_t> raw;
};
struct GunBoneLearn {
  uint16_t yes[kGunTags] = {};
  uint16_t no[kGunTags] = {};
};
struct GunnerGun {
  uint32_t veh = 0, model = 0, bones = 0, n = 0, first = 0;
  int32_t number = -1;
  int tag[kGunTags] = {-1, -1};
  GunSnap snap[3];  // [0] the last update's
  int have = 0;
  uint64_t updates_at_snap = 0;
  std::vector<GunBoneLearn> learn;
  uint16_t barrel_on_turret_yes = 0, barrel_on_turret_no = 0;
  int yaw_pairs = 0, pitch_pairs = 0;  // turned update pairs seen: the turret's turn, the barrel's own
  int ok[2] = {}, bad[2] = {};         // the bone model against the game's poses, each lag
  int informative = 0;
  bool off = false;
};
GunnerGun g_gg;

struct GunWritten {
  uint32_t at;
  uint8_t before[kRecordSize];
  uint8_t after[kRecordSize];
};
struct GunOut {
  uint32_t record;
  Mat m;
};
// Reserved once (kMaxBones each), cleared each frame: no allocation per frame.
std::vector<GunWritten> g_gg_written;
std::vector<GunOut> g_gg_outs;
bool g_gg_frame_ok = false;  // GunnerBeforeBlend: the records are the update's (nothing wrote them since)

struct GunCounts {
  uint64_t updates = 0, gunner_updates = 0, turned = 0, rule_ok = 0, rule_off = 0;
  float rule_most = 0.0f;
  uint64_t frames = 0, posed = 0, mount_blended = 0, same = 0, not_ready = 0, stale = 0, changed = 0, mount = 0;
  uint64_t first_record = 0, restored = 0, kept = 0;
  float max_lead = 0.0f;
};
GunCounts g_gg_counts;
std::chrono::steady_clock::time_point g_gg_log_next{};

void ResetGunner() { g_gg = GunnerGun{}; }

int GunLag(const GunnerGun& s) {
  if (s.off) return -1;
  for (int l = 0; l < 2; ++l)
    if (s.ok[l] >= 2 && s.bad[l] * 4 <= s.ok[l]) return l;
  return -1;
}
bool BarrelOnTurret(const GunnerGun& s) { return s.barrel_on_turret_yes > 0 && s.barrel_on_turret_no == 0; }
int GunOwnerOf(const GunBoneLearn& l) {
  for (int t = kGunTags - 1; t >= 0; --t)
    if (l.yes[t] > 0 && l.no[t] == 0) return t;
  return -1;
}
const uint8_t* SnapRecord(const GunSnap& snap, uint32_t record) { return snap.raw.data() + record * kRecordSize; }

void LookUpGunTags(PPCContext& ctx, uint8_t* base, GunnerGun& s) {
  g::Call call(ctx, base);
  for (int t = 0; t < kGunTags; ++t) {
    const uint32_t name = call.PushString(kGunTagNames[t]);
    const uint32_t token = uint32_t(call.Invoke(kNameToken, {name}));
    if (!token) continue;
    const int32_t index = int32_t(uint32_t(call.Invoke(kBoneOfName, {s.model, token})));
    if (index >= 0 && uint32_t(index) < s.n) s.tag[t] = index;
  }
  if (REXCVAR_GET(cod3_debug_turret_aim) > 0)
    REXLOG_INFO("cod3: gunner gun: vehicle {:08x} (model {:08x}, {} bones, first record {}): tag_gunner_turret {}, "
                "tag_gunner_barrel {} (-1: none)",
                uint32_t(s.number), s.model, s.n, s.first, s.tag[0], s.tag[1]);
}

// One update pair (snap[1] -> snap[0], in a row): which bones each tag carries, whether the barrel hangs on the turret,
// and whether the bone model holds (each tag's mount frame the same across the pair once its own turn is taken out).
void GunnerLearn(GunnerGun& s) {
  const GunSnap& cur = s.snap[0];
  const GunSnap& prev = s.snap[1];
  Mat tp[kGunTags], tc[kGunTags];
  for (int t = 0; t < kGunTags; ++t) {
    tp[t] = Load(SnapRecord(prev, uint32_t(s.tag[t])));
    tc[t] = Load(SnapRecord(cur, uint32_t(s.tag[t])));
    if (!Finite(tp[t]) || !Finite(tc[t])) return;
  }
  const Mat rel_p = Relative(tp[kYawTag], tp[kPitchTag]), rel_c = Relative(tc[kYawTag], tc[kPitchTag]);
  const bool turned[kGunTags] = {RowsMoved(tp[kYawTag], tc[kYawTag]), RowsMoved(tp[kPitchTag], tc[kPitchTag])};
  if (!turned[kYawTag] && !turned[kPitchTag]) return;
  ++g_gg_counts.turned;
  if (turned[kYawTag]) ++s.yaw_pairs;
  if (RowsMoved(rel_p, rel_c)) ++s.pitch_pairs;  // the barrel turned on the turret (its own pitch)
  if (turned[kYawTag]) {
    if (SameOrigin(rel_p, rel_c, kShakeOrigin)) {
      if (s.barrel_on_turret_yes < 60000) ++s.barrel_on_turret_yes;
    } else if (s.barrel_on_turret_no < 60000) {
      ++s.barrel_on_turret_no;
    }
  }
  if (s.learn.size() != s.n) s.learn.assign(s.n, GunBoneLearn{});
  for (uint32_t b = 0; b < s.n; ++b) {
    if (int(b) == s.tag[kYawTag] || int(b) == s.tag[kPitchTag]) continue;
    const uint8_t* rp = SnapRecord(prev, b);
    const uint8_t* rc = SnapRecord(cur, b);
    if (std::memcmp(rp, rc, kRecordSize) == 0) continue;  // not moved: not on the gun's turning part
    const Mat mp = Load(rp), mc = Load(rc);
    if (!Finite(mp) || !Finite(mc)) continue;
    for (int t = 0; t < kGunTags; ++t) {
      if (Close(Relative(tp[t], mp), Relative(tc[t], mc), kRigidRow, kRigidOrigin)) {
        if (s.learn[b].yes[t] < 60000) ++s.learn[b].yes[t];
      } else if (turned[t]) {
        if (s.learn[b].no[t] < 60000) ++s.learn[b].no[t];
      }
    }
  }
  // The bone model against the game: the bones of snap k show the aim of snap k + lag.
  for (int l = 0; l < 2; ++l) {
    if (s.have < 2 + l) continue;
    if (l == 1 && s.snap[1].counter != s.snap[2].counter + 1u) continue;
    const float* from = s.snap[1 + l].aim;
    const float* to = s.snap[l].aim;
    const bool yaw_changed = std::fabs(Normalize180(to[1] - from[1])) >= kTurnedDeg;
    const bool pitch_changed = std::fabs(Normalize180(to[0] - from[0])) >= kTurnedDeg;
    int checks = 0;
    bool good = true;
    float af[3], at[3];
    // The turret where its mount can be seen alone: its origin kept (nothing under it moved).
    if (yaw_changed && SameOrigin(tp[kYawTag], tc[kYawTag], kMountOrigin)) {
      GunTagAngles(kYawTag, from, af);
      GunTagAngles(kYawTag, to, at);
      ++checks;
      good = good && Close(UnturnBy(af, tp[kYawTag]), UnturnBy(at, tc[kYawTag]), kCheckRow, 1e30f);
    }
    if (pitch_changed) {
      GunTagAngles(kPitchTag, from, af);
      GunTagAngles(kPitchTag, to, at);
      if (BarrelOnTurret(s)) {  // on the turret: in the turret's axes, whatever the turret did
        ++checks;
        good = good && Close(UnturnBy(af, rel_p), UnturnBy(at, rel_c), kCheckRow, 1e30f);
      } else if (!turned[kYawTag] && SameOrigin(tp[kPitchTag], tc[kPitchTag], kShakeOrigin)) {
        ++checks;
        good = good && Close(UnturnBy(af, tp[kPitchTag]), UnturnBy(at, tc[kPitchTag]), kCheckRow, 1e30f);
      }
    }
    if (checks == 0) continue;
    if (l == 0) ++s.informative;
    if (good) {
      ++s.ok[l];
    } else {
      ++s.bad[l];
    }
  }
  if (GunLag(s) < 0 && s.informative >= kGiveUpPairs && !s.off) {
    s.off = true;
    REXLOG_WARN("cod3: gunner gun: vehicle {:08x}: the bone model did not match the game's pose in {} turned updates "
                "(lag 0: {} ok {} not, lag 1: {} ok {} not); its gun stays as the updates leave it",
                uint32_t(s.number), s.informative, s.ok[0], s.bad[0], s.ok[1], s.bad[1]);
  }
}

void GunnerMaybeLog() {
  const int debug = REXCVAR_GET(cod3_debug_turret_aim);
  if (debug <= 0) return;
  const auto now = std::chrono::steady_clock::now();
  if (now < g_gg_log_next) return;
  const bool first = g_gg_log_next == std::chrono::steady_clock::time_point{};
  g_gg_log_next = now + std::chrono::seconds(1);
  const GunCounts& c = g_gg_counts;
  if (!first && (c.updates || c.frames)) {
    const GunnerGun& s = g_gg;
    int carried = 0;
    for (const GunBoneLearn& l : s.learn) carried += GunOwnerOf(l) >= 0;
    const uint64_t left = c.same + c.not_ready + c.stale + c.changed + c.mount + c.first_record;
    REXLOG_INFO("cod3: gunner gun: vehicle {:08x} on {}: updates {} (as gunner {}, turned {}; rule ok {} off {}, "
                "largest {:.4f} deg), pairs yaw {} pitch {}, lag {} (lag 0 ok {} not {}, lag 1 ok {} not {}, off {}), "
                "barrel on turret {}, bones carried {}; frames {}: posed at frame {} (mount blended {}), left at "
                "update {} (same aim {}, not ready {}, stale {}, changed since the update {}, mount not ready {}, "
                "first record not 0 {}); restored {} kept {}; largest lead {:.2f} deg",
                uint32_t(s.number), s.veh != 0, c.updates, c.gunner_updates, c.turned, c.rule_ok, c.rule_off,
                c.rule_most, s.yaw_pairs, s.pitch_pairs, GunLag(s), s.ok[0], s.bad[0], s.ok[1], s.bad[1], s.off,
                BarrelOnTurret(s), carried, c.frames, c.posed, c.mount_blended, left, c.same, c.not_ready, c.stale,
                c.changed, c.mount, c.first_record, c.restored, c.kept, c.max_lead);
  }
  g_gg_counts = GunCounts{};
}

}  // namespace

void GunnerAfterUpdate(PPCContext& ctx, uint8_t* base, uint32_t player, uint32_t vehicle, uint64_t updates) {
  // Off: nothing kept, unless cod3_debug_turret_aim asks for the reads (the before rows' rule and learning counts).
  if (!REXCVAR_GET(cod3_draw_gunner_gun_at_frame) && REXCVAR_GET(cod3_debug_turret_aim) == 0) {
    if (g_gg.veh) ResetGunner();
    return;
  }
  if (!ValidGuest(vehicle) || !ValidGuest(player) || !ValidGuest(g::ReadU32(base, vehicle + kVehInfo))) {
    if (g_gg.veh) ResetGunner();
    return;
  }
  const uint32_t model = g::ReadU32(base, vehicle + kEntModel);
  const uint32_t bones = ValidGuest(model) ? g::ReadU32(base, model + kModelBones) : 0;
  const uint32_t n = ValidGuest(model) ? g::ReadU8(base, model + kModelBoneCount) : 0;
  const uint32_t first = ValidGuest(model) ? g::ReadU8(base, model + kModelFirstRecord) : 0;
  const int32_t number = g::ReadS32(base, vehicle + kEntNumber);
  if (!ValidGuest(bones) || n == 0 || n > kMaxBones) {
    if (g_gg.veh) ResetGunner();
    return;
  }
  GunnerGun& s = g_gg;
  if (s.veh != vehicle || s.model != model || s.bones != bones || s.n != n || s.first != first ||
      s.number != number) {
    ResetGunner();
    s.veh = vehicle;
    s.model = model;
    s.bones = bones;
    s.n = n;
    s.first = first;
    s.number = number;
    LookUpGunTags(ctx, base, s);
    g_gg_written.reserve(kMaxBones);  // once per vehicle: Pose and Restore never allocate
    g_gg_outs.reserve(kMaxBones);
  }
  ++g_gg_counts.updates;
  std::swap(s.snap[2], s.snap[1]);
  std::swap(s.snap[1], s.snap[0]);
  GunSnap& cur = s.snap[0];
  const uint32_t info = g::ReadU32(base, vehicle + kVehInfo);
  cur.counter = g::ReadU32(base, kAnimUpdateCounter);
  cur.aim[0] = g::ReadF32(base, info + kInfoGunnerAim);
  cur.aim[1] = g::ReadF32(base, info + kInfoGunnerAim + 4);
  uint32_t def = 0;
  cur.gunner = PlayerIsGunner(base, vehicle, player, &def);
  cur.raw.assign(base + bones + kRecords, base + bones + kRecords + n * kRecordSize);
  s.have = std::min(s.have + 1, 3);
  s.updates_at_snap = updates;
  if (cur.gunner) {
    ++g_gg_counts.gunner_updates;
    // The rule against the game's own aim of this update, with the view and the hull as they are now.
    const uint32_t client = g::ReadU32(base, player + kEntClient);
    float view[3], hull[3], aim[2];
    for (int i = 0; i < 3; ++i) {
      view[i] = g::ReadF32(base, client + kClientViewAngles + 4 * i);
      hull[i] = g::ReadF32(base, vehicle + kVehAngles + 4 * i);
    }
    if (GunnerAimRule(base, def, view, hull, aim)) {
      const float err = std::max(std::fabs(Normalize180(aim[0] - cur.aim[0])), std::fabs(Normalize180(aim[1] - cur.aim[1])));
      g_gg_counts.rule_most = std::max(g_gg_counts.rule_most, err);
      if (err <= kRuleDeg) {
        ++g_gg_counts.rule_ok;
      } else {
        ++g_gg_counts.rule_off;
      }
    }
  }
  // The game's records start `first` records into the buffer (0x8254A648); with 0 they are the snapshot's records as
  // ride_bones and turret_aim read them. Another value has not been seen: such a model is only counted, never posed.
  if (s.first == 0 && s.tag[kYawTag] >= 0 && s.tag[kPitchTag] >= 0 && s.have >= 2 &&
      cur.counter == s.snap[1].counter + 1u)
    GunnerLearn(s);
}

void GunnerBeforeBlend(uint8_t* base) {
  GunnerRestore(base);
  GunnerMaybeLog();
  g_gg_frame_ok = false;
  const GunnerGun& s = g_gg;
  if (!s.veh || s.have < 1 || !REXCVAR_GET(cod3_draw_gunner_gun_at_frame)) return;
  if (g::ReadU32(base, s.veh + kEntModel) != s.model || g::ReadU32(base, s.model + kModelBones) != s.bones) return;
  const std::vector<uint8_t>& raw = s.snap[0].raw;
  g_gg_frame_ok = std::memcmp(base + s.bones + kRecords, raw.data(), raw.size()) == 0;
}

bool GunnerWanted(uint8_t* base, uint32_t player, uint32_t vehicle) {
  uint32_t def = 0;
  return REXCVAR_GET(cod3_draw_gunner_gun_at_frame) && vehicle && vehicle == g_gg.veh &&
         PlayerIsGunner(base, vehicle, player, &def);
}

void GunnerPose(uint8_t* base, uint32_t player, uint32_t vehicle, const float view[3], const float hull[3],
                float mount_back, uint64_t updates) {
  if (!g_gg_written.empty()) GunnerRestore(base);  // GunnerBeforeBlend put it back already (a second call: never)
  if (!REXCVAR_GET(cod3_draw_gunner_gun_at_frame)) return;
  GunnerGun& s = g_gg;
  uint32_t def = 0;
  if (!vehicle || vehicle != s.veh || !PlayerIsGunner(base, vehicle, player, &def)) return;
  GunCounts& c = g_gg_counts;
  ++c.frames;
  if (s.first != 0) {
    ++c.first_record;
    return;
  }
  const int lag = GunLag(s);
  if (lag < 0 || s.have < 1 + lag || s.tag[kYawTag] < 0 || s.tag[kPitchTag] < 0 || s.yaw_pairs < 1 ||
      s.pitch_pairs < 1) {
    ++c.not_ready;
    return;  // the gun as the update left it (and ride_bones' blend)
  }
  if (updates != s.updates_at_snap) {
    ++c.stale;  // an update with no snapshot (paused): leave it
    return;
  }
  if (!g_gg_frame_ok) {
    ++c.changed;  // something wrote the records since the update: leave the frame
    return;
  }
  const bool blend_mount = mount_back > 0.0f;
  if (blend_mount && (s.have < 2 + lag || s.snap[0].counter != s.snap[1].counter + 1u ||
                      (lag == 1 && s.snap[1].counter != s.snap[2].counter + 1u))) {
    ++c.mount;  // ride_bones drew the vehicle between two updates this gun can't pose between: leave it
    return;
  }
  float aim[2];
  if (!GunnerAimRule(base, def, view, hull, aim)) return;
  const GunSnap& cur = s.snap[0];
  const float* shown = s.snap[lag].aim;  // the aim the update's bones show
  const float lead = std::max(std::fabs(Normalize180(aim[0] - cur.aim[0])), std::fabs(Normalize180(aim[1] - cur.aim[1])));
  c.max_lead = std::max(c.max_lead, lead);
  if (REXCVAR_GET(cod3_debug_turret_aim) >= 2)
    REXLOG_INFO("cod3: gunner gun frame: mount back {:.4f} view {:.4f} {:.4f} hull {:.4f} {:.4f} {:.4f} aim {:.4f} "
                "{:.4f} (update's {:.4f} {:.4f})",
                mount_back, view[0], view[1], hull[0], hull[1], hull[2], aim[0], aim[1], cur.aim[0], cur.aim[1]);
  if (!blend_mount && std::fabs(Normalize180(aim[0] - shown[0])) < 1e-4f &&
      std::fabs(Normalize180(aim[1] - shown[1])) < 1e-4f) {
    ++c.same;  // the buffer holds this pose already
    return;
  }
  const uint32_t tag_y = uint32_t(s.tag[kYawTag]), tag_p = uint32_t(s.tag[kPitchTag]);
  const Mat yc = Load(SnapRecord(cur, tag_y)), pc = Load(SnapRecord(cur, tag_p));
  float a_shown[3], a_prev[3], a_now[3];
  // The turret: its mount at the bones' instant, turned to the frame's yaw.
  GunTagAngles(kYawTag, shown, a_shown);
  Mat mount = UnturnBy(a_shown, yc);
  if (blend_mount) {
    GunTagAngles(kYawTag, s.snap[1 + lag].aim, a_prev);
    if (!BlendMount(UnturnBy(a_prev, Load(SnapRecord(s.snap[1], tag_y))), UnturnBy(a_shown, yc),
                    std::min(mount_back, 1.0f), mount))
      return;
  }
  GunTagAngles(kYawTag, aim, a_now);
  Mat posed[kGunTags];
  posed[kYawTag] = TurnBy(a_now, mount);
  // The barrel: on the turret, in the turret's axes turned to the frame's pitch (its shake offset the update's), then
  // put on the posed turret; otherwise like the turret.
  GunTagAngles(kPitchTag, shown, a_shown);
  GunTagAngles(kPitchTag, aim, a_now);
  if (BarrelOnTurret(s)) {
    posed[kPitchTag] = Compose(TurnBy(a_now, UnturnBy(a_shown, Relative(yc, pc))), posed[kYawTag]);
  } else {
    Mat barrel_mount = UnturnBy(a_shown, pc);
    if (blend_mount) {
      GunTagAngles(kPitchTag, s.snap[1 + lag].aim, a_prev);
      if (!BlendMount(UnturnBy(a_prev, Load(SnapRecord(s.snap[1], tag_p))), UnturnBy(a_shown, pc),
                      std::min(mount_back, 1.0f), barrel_mount))
        return;
    }
    posed[kPitchTag] = TurnBy(a_now, barrel_mount);
  }
  // The bones each tag carries keep their place on it (as the update left them on it).
  const Mat tag_cur[kGunTags] = {yc, pc};
  g_gg_outs.clear();
  g_gg_outs.push_back({tag_y, posed[kYawTag]});
  g_gg_outs.push_back({tag_p, posed[kPitchTag]});
  for (uint32_t b = 0; b < s.learn.size() && b < s.n; ++b) {
    const int owner = GunOwnerOf(s.learn[b]);
    if (owner < 0) continue;
    g_gg_outs.push_back({b, Compose(Relative(tag_cur[owner], Load(SnapRecord(cur, b))), posed[owner])});
  }
  for (const GunOut& o : g_gg_outs)
    if (!Finite(o.m)) return;
  for (const GunOut& o : g_gg_outs) {
    GunWritten w;
    w.at = s.bones + kRecords + o.record * kRecordSize;
    std::memcpy(w.before, base + w.at, kRecordSize);  // the update's, or ride_bones' blend of it
    std::memcpy(w.after, SnapRecord(cur, o.record), kRecordSize);  // the w lanes as the update left them
    for (int i = 0; i < 3; ++i)
      for (int j = 0; j < 3; ++j) StoreF(w.after + 16 * i + 4 * j, o.m.r[i][j]);
    for (int j = 0; j < 3; ++j) StoreF(w.after + 48 + 4 * j, o.m.o[j]);
    std::memcpy(base + w.at, w.after, kRecordSize);
    g_gg_written.push_back(w);
  }
  ++c.posed;
  if (blend_mount) ++c.mount_blended;
}

void GunnerRestore(uint8_t* base) {
  for (auto it = g_gg_written.rbegin(); it != g_gg_written.rend(); ++it) {
    if (std::memcmp(base + it->at, it->after, kRecordSize) == 0) {
      std::memcpy(base + it->at, it->before, kRecordSize);
      ++g_gg_counts.restored;
    } else {
      ++g_gg_counts.kept;  // written since the pose: that writer's value stays
    }
  }
  g_gg_written.clear();  // keeps its capacity
}

void GunnerForget() { ResetGunner(); }

}  // namespace cod3::turret_aim
