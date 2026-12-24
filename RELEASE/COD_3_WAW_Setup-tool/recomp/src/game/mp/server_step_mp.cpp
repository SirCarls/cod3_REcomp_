// cod3mp: [claude-9b] 2026-10-27 the host's game in fixed updates, as the campaign's server step
// (game/server_step.cpp; owner 2026-10-27 04:26: "a lot of these changes will be ported to MP. Please make sure that's
// accounted for"). dev/agents/claude-9b-think/FINDINGS-MP-PORT.md row 1.
//
// A cod3mp host runs SV_Frame (0x82535810) once per drawn frame with that frame's milliseconds, exactly as the campaign
// did: its game update (G_RunFrame 0x82591708 through SV_RunGameFrame: players' moves, physics from the post-frame step
// 0x82534DB0, grenades, movers, vehicles, script waits, the animation queue) ran about 144 times a second at 144 fps, in
// 7 ms steps, and the snapshots went out every frame. Non-host clients draw interpolated snapshots and run no game
// update, so only a host (a local or split-screen match, or hosting system link) changes.
//
// With cod3mp_server_hz N the frame's milliseconds go into a game clock and SV_Frame runs once per 1/N s step that
// clock passed (none, one or several a frame, all that are due), each with the step's milliseconds. As in the campaign:
//  - The game systems Com_Frame (0x82557D60) runs before SV_Frame (0x8253AB98 three times, 0x824AFFA8, 0x82430278,
//    0x82537EA8, 0x8254D098, 0x8256FFC8) run once per update with the update's time, from the first one's hook, and
//    the frame's own calls are left out (by their return addresses in Com_Frame) (cod3mp_server_step_systems).
//  - Only the frame's last update sends the snapshots; a skipped send still clears "a game frame ran and isn't sent"
//    (0x82B3FE34), or the next update would run without its game frame (the campaign's 30 fps half speed).
//  - Between two updates of one frame the job group is waited for (0x82141E50).
//  - The frame time block (0x825FEBD8: +4 msec, +8 seconds, +12 a constant / msec) holds each update's time while its
//    systems run and the frame's own after; the server's frame msec the client reads (CL_AdjustAngles turning,
//    0x82C2EBE8) gets the frame's own milliseconds back.
// Only while this machine hosts: SV_Frame moves svs.time (0x82B3FE30) only then; until it has, and on a client, every
// frame runs as the game does. 60 by default since 2026-11-24 (rule 14); 0: as the game.

#include <algorithm>
#include <atomic>  // [acct2-bro] 2026-11-29 UpdatesTotal
#include <cstdint>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

#include "game/client_look.h"  // the client game's looks between updates
#include "game/game_time.h"  // the frame's time, from the game's one clock
#include "game/guest.h"
#include "game/keybinds/binds.h"  // [input-port] 2026-11-24 NoteGameUpdate
#include "game/server_step.h"
#include "game/turn_time.h"  // [acct2-main] 2026-11-28 the view's turn by the frame's real time (ClientTurnTime below)
#include "game/pose_blend.h"  // [acct2-main] 2026-11-28 round K: the soldiers' poses between updates (Back() below)
#include "game/ride_bones.h"  // [rexglue-native thread2] 2026-12-01 VEHICLES V4: each local player's ridden vehicle

// [rexglue-native thread2] 2026-11-24 60 by default (rule 14, FPS-RULE14.md M1/M2: the host's physics steps by the
// update's msec, so only fixed updates make it the same at every frame rate); 0 stays for comparison.
REXCVAR_DEFINE_INT32(cod3mp_server_hz, 60, "cod3/Game",
                     "Multiplayer host: the game (players' moves, physics, grenades, vehicles, scripts) in updates "
                     "of 1/N s whatever the frame rate, as the console's 60; 0: once per drawn frame with that "
                     "frame's time, as the game does. Clients draw from the host's snapshots either way")
    .range(0, 240)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3mp_server_step_systems, true, "cod3/Game",
                    "With cod3mp_server_hz, the game's systems that run before each game update (animation, "
                    "sound events ...) run with the updates, not in every drawn frame")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native thread2] 2026-12-01 (owner 11-30: "Objects are flickering super [badly] in cod3", seen in our MP
// runs): the campaign's marking pass on frames without an update, for cod3mp. 0x8255FFA8 (G_RunFrame's last call, SV_Frame only) marks the
// animated list's models ready to draw, one bit per local view at model +0xC0, and each view's draw clears its bit. The
// console ran SV_Frame on every drawn frame; our fixed-rate loop runs none on a frame with no update, so those models
// (trees, walls, the flag staff, vehicles) were left out of exactly that frame: ~8% fewer draws (3721 against 4052,
// flicker1130 tr2). Marking them again on such a frame puts the list back as the console had it. Only flag bits: no
// bone, clock or entity state moves, so nothing else changes.
// Always on, no setting (a correctness fix needs no switch).
REXCVAR_DEFINE_BOOL(cod3mp_debug_server_step, false, "cod3",
                    "Log once a second the host's game updates against the drawn frames (cod3mp_server_hz)");
// [acct2-main] 2026-11-28 (owner 14:26 "you should be able to run any of these at any framerate without problems";
// FRAMERATE-AUDIT-2026-11-28 item 5 in cod3mp): the campaign's setting by the same name (game/server_step.cpp): the
// stick (CL_MouseMove 0x8252B578) turns by the client frame's whole msec (0x82B40CBC) and the turn keys
// (CL_AdjustAngles 0x82525698) by the server frame's (kSvFrameMsec below), each x 0.001, so their hooks
// (game/aim_sensitivity.cpp, game/mouse_look.cpp) scale the game's own turn by the frame's real time over that msec
// (game/turn_time.h), and the client's part gets its seconds the same way (GameUpdates). Every local player of a split
// screen, host or client; the game's updates and clocks unchanged.
REXCVAR_DEFINE_BOOL(cod3_server_client_subms_dt, true, "cod3/Game",
                    "The view's turn (the stick and the turn keys) by the frame's real time to a fraction of a "
                    "millisecond instead of whole milliseconds; the game's updates and its clock are unchanged")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

namespace {

namespace g = cod3::guest;

constexpr uint32_t kFrameTime = 0x825FEBD8;        // Com_Frame's time block: +4 msec, +8 seconds, +12 K / msec
constexpr uint32_t kFrameTimeK = 0x82681E4C;       // K
constexpr uint32_t kSvTime = 0x82B3FE30;           // svs.time
constexpr uint32_t kGameFramePending = 0x82B3FE34;  // set by SV_Frame's game frame, cleared by the send
constexpr uint32_t kSvFrameMsec = 0x82C2EBE8;      // the server frame's msec the client reads (+4: 0)
constexpr uint32_t kSystemArgs[3] = {0x825FEC6C, 0x825FEC9C, 0x825FED2C};  // 0x8253AB98's r3, in order
constexpr uint32_t kArg824AFFA8 = 0x82BCC7E8;      // *(it): 0x824AFFA8's r3
constexpr uint32_t kArg82430278 = 0x82BCCA44;      // *(it): 0x82430278's r3
constexpr uint32_t kArg82537EA8 = 0x82BCBE78;      // *(it): 0x82537EA8's r3
// Com_Frame's calls, by their return address.
constexpr uint32_t kRetSystem1 = 0x82557FDC, kRetSystem2 = 0x82557FF0, kRetSystem3 = 0x82558004;
constexpr uint32_t kRet824AFFA8 = 0x82558030, kRet82430278 = 0x82558040, kRet82537EA8 = 0x82558060;
constexpr uint32_t kRet8254D098 = 0x825580B4, kRet8256FFC8 = 0x825580B8, kRetSvFrame = 0x82558160;
// The most updates one frame can be due: each runs with its own fixed length, so the host keeps real time at any frame
// rate (10 fps: 6 at 60 a second, 5 fps: 12).
constexpr int MaxTicksPerFrame(int hz) { return timing::GameClock::kLongestFrameMs * hz / 1000 + 1; }

int64_t TickEnd(int64_t k, int hz) { return k * 1000 / hz; }
int64_t TickAtOrBefore(int64_t t, int hz) { return ((t + 1) * hz - 1) / 1000; }

struct StepClock {
  int hz = -1;
  int64_t time = 0;
  int64_t tick = 0;
} g_clock;

bool g_hosting = false;    // the last SV_Frame moved svs.time
bool g_block_ran = false;  // this frame's systems and SV_Frame already ran (in the first system's hook)
bool g_empty_frame = false;  // this frame is worth 0 ms in slow motion (game/frame_step.cpp)
bool g_skip_send = false;  // an update that isn't the frame's last: no snapshots

struct Counts {
  uint64_t frames = 0, updates = 0, skipped_sends = 0, multi = 0, none = 0;
  uint64_t redraw_marks = 0;  // [rexglue-native thread2] 2026-12-01 frames with none, models marked again
  int64_t since_ns = 0;  // the game clock when the counting began
} g_counts;

// [acct2-bro] 2026-11-29 (coordinator 06:50, fk2 cod3_native_light_reach_updates in cod3mp): every game update this
// host has run since the start, for cod3::server_step::UpdatesTotal() below: each fixed update (GameUpdates), and
// SV_Frame run as the game (one update with the frame's msec, cod3mp_server_hz 0 or before stepping starts) when its
// msec > 0 and svs.time moved (a client's SV_Frame runs no game update). Never reset (a level change keeps counting).
std::atomic<uint64_t> g_updates_total{0};

int Hz() { return REXCVAR_GET(cod3mp_server_hz); }

void ClockChange(int hz) {
  if (hz == g_clock.hz) return;
  if (hz > 0)
    REXLOG_INFO("cod3mp: server step: the host's game in updates of 1/{} s, whatever the frame rate "
                "(cod3mp_server_hz)", hz);
  else if (g_clock.hz > 0)
    REXLOG_INFO("cod3mp: server step: one game update a frame with the frame's time, as the game does");
  g_clock = StepClock{};
  g_clock.hz = hz;
  cod3::pose_blend::Forget();  // [acct2-main] round K: the snapshots were another clock's
  cod3::ride_bones::Forget();  // [rexglue-native thread2] V4
}

void DebugLine() {
  if (!REXCVAR_GET(cod3mp_debug_server_step)) return;
  const int64_t now_ns = cod3::GameTime().NowNanoseconds();
  if (g_counts.since_ns == 0) g_counts.since_ns = now_ns;
  const double s = double(now_ns - g_counts.since_ns) * 1e-9;
  if (s < 1.0) return;
  REXLOG_INFO("cod3mp: server step: {} frames, {} game updates ({} frames with none, {} of them with the models marked "
              "ready to draw again; {} with several), {} sends skipped over {:.2f} s; hosting {}, {} Hz",
              g_counts.frames, g_counts.updates, g_counts.none, g_counts.redraw_marks, g_counts.multi,
              g_counts.skipped_sends, s,
              g_hosting ? "yes" : "no", g_clock.hz);
  g_counts = Counts{};
}

// [acct2-main] 2026-11-28 the frame's real time against its whole milliseconds (game/turn_time.h), as the campaign's
// SubMsFrame (game/server_step.cpp): the real time since the last frame less the frame's msec, added up and kept
// within one millisecond either way, so the frames' real times add up to their milliseconds within one. Every frame
// (TurnTimeFrame runs from Com_Frame's first system call, hosting or not).
struct TurnClock {
  bool have = false;
  int64_t frame_start_ns = 0;
  double acc = 0.0;       // milliseconds the game's clock hasn't counted (-1 to 1)
  double frame_ms = 0.0;  // this frame's msec plus the change in acc
  int msec = 0;
} g_turn;

void TurnTimeFrame(int msec) {
  const timing::FrameTime frame = cod3::GameTime().Frame();
  const double acc_before = g_turn.acc;
  g_turn.frame_ms = double(msec);
  g_turn.msec = msec;
  if (g_turn.have) {
    const double real_ms = double(frame.real_ns) / double(timing::kNanosecondsPerMs);
    if (real_ms > timing::GameClock::kLongestFrameMs || msec > timing::GameClock::kLongestFrameMs || msec < 0) {
      g_turn.acc = 0.0;  // a map load, a long hitch: start again
    } else {
      g_turn.acc = std::clamp(g_turn.acc + real_ms - double(msec), -0.999, 0.999);
      g_turn.frame_ms = double(msec) + (g_turn.acc - acc_before);
    }
  }
  g_turn.frame_start_ns = frame.start_ns;
  g_turn.have = true;
}

// [acct2-main] 2026-11-28 round K (FRAMERATE-AUDIT-2026-11-28 G5 in cod3mp): how much of the last update is not drawn
// yet, as the campaign's Back() (game/server_step.cpp): 1 right after it, 0 when the next is due; with the part of a
// millisecond the game's clock hasn't counted (the turn clock's, with cod3_server_client_subms_dt). The host's views
// draw the soldiers' poses this far back between the last two updates (game/pose_blend.cpp, cod3_blend_pose_bones).
float Back() {
  const int hz = g_clock.hz;
  if (hz <= 0) return 0.0f;
  const int64_t last = TickEnd(g_clock.tick, hz), next = TickEnd(g_clock.tick + 1, hz);
  if (next <= last) return 0.0f;
  const double sub = (REXCVAR_GET(cod3_server_client_subms_dt) && g_turn.have) ? g_turn.acc : 0.0;
  const double into = (double(g_clock.time - last) + sub) / double(next - last);
  return 1.0f - static_cast<float>(std::clamp(into, 0.0, 1.0));
}

}  // namespace

// [acct2-bro] 2026-11-29 the host's game updates so far (g_updates_total above), as the campaign's
// cod3::server_step::UpdatesTotal() (game/server_step.cpp): the difference between two reads is the updates between
// them. Written and read on the game thread; an atomic, so another thread may read it too.
namespace cod3::server_step {
uint64_t UpdatesTotal() { return g_updates_total.load(std::memory_order_relaxed); }
bool RunsFixedSteps() { return Hz() > 0 && g_hosting; }
void NoteEmptyFrame(bool empty) { g_empty_frame = empty; }
int UpdateRate() { return Hz(); }

// [thread2 clockalign] 2026-12-07 (game/server_step.h): as the campaign's, by this file's Back() (the host's views draw
// the poses at it, pose_blend.cpp). A machine not hosting draws its entities from snapshots: false (the game's own
// scene time stays).
bool DrawInstantMs(double* ms) {
  const int hz = g_clock.hz;
  if (hz <= 0 || !g_hosting) return false;
  const int64_t last = TickEnd(g_clock.tick, hz), before = TickEnd(g_clock.tick - 1, hz);
  *ms = double(last) - double(Back()) * double(last - before);
  return true;
}
}  // namespace cod3::server_step

namespace cod3 {
TurnTime ClientTurnTime() {
  TurnTime t;
  if (!g_turn.have || g_turn.msec <= 0) return t;
  if (cod3::GameTime().Frame().start_ns != g_turn.frame_start_ns) return t;  // not this frame's
  t.msec = g_turn.msec;
  t.real_ms = g_turn.frame_ms;
  if (REXCVAR_GET(cod3_server_client_subms_dt) && g_turn.frame_ms > 0.0)
    t.scale = g_turn.frame_ms / double(g_turn.msec);
  return t;
}
}  // namespace cod3

REX_EXTERN(__imp__sub_8253AB98);
REX_EXTERN(__imp__sub_824AFFA8);
REX_EXTERN(__imp__sub_82430278);
REX_EXTERN(__imp__sub_82537EA8);
REX_EXTERN(__imp__sub_8254D098);
REX_EXTERN(__imp__sub_8256FFC8);
REX_EXTERN(__imp__sub_82535810);  // SV_Frame(msec)
REX_EXTERN(__imp__sub_825334E8);  // SV_SendClientMessages
REX_EXTERN(sub_82141E50);         // the job group wait (-1: all)

namespace {

void WaitForJobs(PPCContext& ctx, uint8_t* base) {
  const uint64_t r3 = ctx.r3.u64;
  ctx.r3.s64 = -1;
  sub_82141E50(ctx, base);
  ctx.r3.u64 = r3;
}

// One game update's systems, as Com_Frame calls them, with the update's time (f1 = seconds).
void RunSystems(PPCContext& ctx, uint8_t* base, int tick_msec) {
  const float dt = float(tick_msec) * 0.001f;
  g::WriteU32(base, kFrameTime + 4, uint32_t(std::max(tick_msec, 1)));
  g::WriteF32(base, kFrameTime + 8, dt);
  g::WriteF32(base, kFrameTime + 12, g::ReadF32(base, kFrameTimeK) / float(std::max(tick_msec, 1)));
  for (uint32_t arg : kSystemArgs) {
    ctx.r3.u64 = arg;
    ctx.r5.u64 = 0;
    ctx.f1.f64 = dt;
    __imp__sub_8253AB98(ctx, base);
  }
  ctx.r3.u64 = g::ReadU32(base, kArg824AFFA8);
  ctx.f1.f64 = dt;
  __imp__sub_824AFFA8(ctx, base);
  ctx.r3.u64 = g::ReadU32(base, kArg82430278);
  ctx.f1.f64 = dt;
  __imp__sub_82430278(ctx, base);
  ctx.r3.u64 = g::ReadU32(base, kArg82537EA8);
  ctx.f1.f64 = dt;
  __imp__sub_82537EA8(ctx, base);
  __imp__sub_8254D098(ctx, base);
  __imp__sub_8256FFC8(ctx, base);
}

// [rexglue-native thread2] 2026-12-01 set by 0x8255FFA8's hook (a game is running here and has marked its models),
// cleared before each SV_Frame: so menus, a level's shutdown and a client that doesn't host never get the extra marks.
bool g_game_armed = false;
REX_EXTERN(__imp__sub_8255FFA8);

// [rexglue-native thread2] 2026-12-01 VEHICLES V4: the vehicle each local view's player rides, by local client number
// (the game's own view number, cg +0x1E0), and every other vehicle a player rides. The chain is the one cod3mp's
// turret camera 0x82460B60 follows for its view (dev/waw-decomp/cod3/mp/decomp/82460000.c FUN_82460b60): the entity
// list *0x82BCC7FC at [n + 1], its playerState at +0x200, the vehicle handle at ps +0x49C (the campaign's ps +0x47C,
// server_step.cpp kClientVehicle), checked against the handle table 0x82BD1FC0 (entity, generation), and a vehicle's
// own data at entity +0x20C (the campaign's +0x21C; MP's exit 0x8257ABF0 reads both).
// Which local clients play: each local client's state word 0x82C7A31C + 3208 * n + 0xC (0 none, 1 signed in, 2 in
// the match). 0x82BCC878 is only their count (its writers 0x823EB390, 0x8244EAE8 count the non-zero words;
// 0x8244CDE0 takes it as given), and the words need not be the first n: 0x823A3918 sets the active local client's to
// 1, whichever it is; only the split-screen lobby 0x823C5DA0 packs them from 0. So each word is read, not the count.
// Other riders: entity numbers below the match's most clients (ride_bones.h kMaxClients, 24: the game's own loops)
// whose gclient is connected (+1932 == 2, ClientThink_real
// 0x82592CD0; game/movement/program_mp.h) and riding (ps +0xF0 bit 0x100000, the flag 0x8257ABF0 tests).
// Read on the game thread, after an update or after the frame's updates; never from a draw.
constexpr uint32_t kLocalEntities = 0x82BCC7FC;  // game/movement/program_mp.h mp_fn::kLocalEntities
constexpr uint32_t kLocalClientState = 0x82C7A31C + 0xC;  // + n * 3208 (ultrawide.cpp kMpClientLayout's block)
constexpr uint32_t kLocalClientStride = 3208;
constexpr uint32_t kEntPs = 0x200;
constexpr uint32_t kPsFlags = 0xF0;
constexpr uint32_t kPsRiding = 0x100000;
constexpr uint32_t kPsConnected = 1932;  // 2: connected
constexpr uint32_t kPsVehicle = 0x49C;
constexpr uint32_t kEntityHandles = 0x82BD1FC0;  // a handle's low 14 bits * 8: entity, generation
constexpr uint32_t kEntVehicleInfo = 0x20C;

bool ValidGuest(uint32_t p) { return p >= 0x10000 && (p & 3) == 0; }

// The live vehicle a player entity's playerState names (0: none), and its handle.
uint32_t VehicleOf(uint8_t* base, uint32_t ent, uint32_t* handle) {
  if (!ValidGuest(ent)) return 0;
  const uint32_t ps = g::ReadU32(base, ent + kEntPs);
  if (!ValidGuest(ps)) return 0;
  const uint32_t h = g::ReadU32(base, ps + kPsVehicle);
  const uint32_t index = h & 0x3FFF;
  if (!h || index >= 4096) return 0;
  const uint32_t slot = kEntityHandles + 8 * index;
  if (g::ReadU32(base, slot + 4) != (h >> 14)) return 0;
  const uint32_t veh = g::ReadU32(base, slot);
  if (!ValidGuest(veh) || !ValidGuest(g::ReadU32(base, veh + kEntVehicleInfo))) return 0;
  *handle = h;
  return veh;
}

cod3::ride_bones::Ridden RiddenVehicles(uint8_t* base) {
  cod3::ride_bones::Ridden r;
  const uint32_t list = g::ReadU32(base, kLocalEntities);
  if (!ValidGuest(list)) return r;
  for (uint32_t v = 0; v < uint32_t(cod3::ride_bones::kViews); ++v) {
    if (g::ReadU32(base, kLocalClientState + kLocalClientStride * v) == 0) continue;  // no player in this slot
    uint32_t h = 0;
    const uint32_t veh = VehicleOf(base, g::ReadU32(base, list + 4 * (v + 1)), &h);
    if (veh) {
      r.ent[v] = veh;
      r.handle[v] = h;
    }
  }
  for (uint32_t n = 0; n < uint32_t(cod3::ride_bones::kMaxClients); ++n) {
    const uint32_t ent = g::ReadU32(base, list + 4 * (n + 1));
    if (!ValidGuest(ent)) continue;
    const uint32_t ps = g::ReadU32(base, ent + kEntPs);
    if (!ValidGuest(ps) || g::ReadU32(base, ps + kPsConnected) != 2 || !(g::ReadU32(base, ps + kPsFlags) & kPsRiding))
      continue;
    uint32_t h = 0;
    const uint32_t veh = VehicleOf(base, ent, &h);
    if (!veh) continue;
    bool listed = false;
    for (int v = 0; v < cod3::ride_bones::kViews && !listed; ++v) listed = r.ent[v] == veh;
    for (int i = 0; i < r.others && !listed; ++i) listed = r.other_ent[i] == veh;
    if (listed || r.others >= cod3::ride_bones::kOthers) continue;  // the second: never (one vehicle a rider at most)
    r.other_ent[r.others] = veh;
    r.other_handle[r.others] = h;
    ++r.others;
  }
  return r;
}

// The frame's place between the last two updates for the views' draws: every ridden vehicle blended now, before any
// view's camera reads its turret or the client game seats a rider by its tags (game/ride_bones.cpp), and every other
// animated model at its first draw (game/pose_blend.cpp), the ridden ones left to ride_bones.
void FrameBlend(uint8_t* base, float back) {
  const cod3::ride_bones::Ridden ridden = RiddenVehicles(base);
  cod3::ride_bones::Blend(base, ridden, back, static_cast<uint64_t>(g_clock.tick));
  static_assert(cod3::pose_blend::kMaxSkip == cod3::ride_bones::kSlots, "one skip model a ride_bones slot");
  uint32_t skip[cod3::pose_blend::kMaxSkip];
  cod3::ride_bones::Models(base, ridden, skip);
  cod3::pose_blend::FrameStart(base, back, skip, static_cast<uint64_t>(g_clock.tick));
}

// The frame's game updates (Stepping below).
void GameUpdates(PPCContext& ctx, uint8_t* base, int hz, int msec, bool systems) {
  const uint32_t frame_msec = g::ReadU32(base, kFrameTime + 4);
  const float frame_dt = g::ReadF32(base, kFrameTime + 8);
  const float frame_inv = g::ReadF32(base, kFrameTime + 12);
  const uint32_t sv_time_before = g::ReadU32(base, kSvTime);
  g_clock.time += msec;
  const int64_t due = TickAtOrBefore(g_clock.time, hz);
  int64_t n = due - g_clock.tick;
  const bool long_frame = n > MaxTicksPerFrame(hz);
  if (long_frame) n = 1;  // more than the clock ever gives a frame: one update with all of its time, as the game
  cod3::ClientLook& look = cod3::ClientLook::Get();
  for (int64_t i = 0; i < n; ++i) {
    if (i > 0) WaitForJobs(ctx, base);
    if (look.Planned()) {  // the client game looks here; a player's usercmd is one a frame, so there is none to predict
      look.ReceiveSnapshot(ctx, base);
      look.Take(ctx, base, false);
    }
    const int tick_msec = static_cast<int>(long_frame ? TickEnd(due, hz) - TickEnd(g_clock.tick, hz)
                                                      : TickEnd(g_clock.tick + 1, hz) - TickEnd(g_clock.tick, hz));
    const int next_msec = static_cast<int>(TickEnd(g_clock.tick + 2, hz) - TickEnd(g_clock.tick + 1, hz));
    // Only the frame's last update sends the snapshots, and one the client game looks at (client_look.h).
    g_skip_send = !long_frame && i + 1 < n && !look.PlanAfter(tick_msec, next_msec);
    if (systems) RunSystems(ctx, base, tick_msec);
    ctx.r3.s64 = tick_msec;
    g_game_armed = false;  // [rexglue-native thread2] 2026-12-01: set again by 0x8255FFA8 if this update ran a game
    __imp__sub_82535810(ctx, base);
    g_updates_total.fetch_add(1, std::memory_order_relaxed);  // [acct2-bro] 2026-11-29 UpdatesTotal
    cod3::binds::NoteGameUpdate();  // [input-port] 2026-11-24 a key tap waits for an update (FPS-RULE14 I4)
    g_skip_send = false;
    ++g_counts.updates;
    if (long_frame) {
      g_clock.tick = due;
      break;
    }
    ++g_clock.tick;
  }
  if (systems) {
    g::WriteU32(base, kFrameTime + 4, frame_msec);
    // [acct2-main] 2026-11-28 the client's part gets the frame's seconds by its real time, as the campaign's rn92b
    // (game/server_step.cpp ClientFrameDt, the block's +12 there): the effects' step (0x824481C0) and the rest of the
    // client's part (the weapon's sway) by the real time to a fraction of a millisecond; over time the same seconds.
    // FRAMERATE-AUDIT-2026-11-28 item 5 (C5) in cod3mp. The updates above ran with their own times.
    double scale = 1.0;
    if (REXCVAR_GET(cod3_server_client_subms_dt) && g_turn.have && g_turn.msec == int(frame_msec) && g_turn.msec > 0 &&
        g_turn.frame_ms > 0.0)
      scale = g_turn.frame_ms / double(g_turn.msec);
    g::WriteF32(base, kFrameTime + 8, float(double(frame_dt) * scale));
    g::WriteF32(base, kFrameTime + 12, frame_inv);
  }
  g::WriteU32(base, kSvFrameMsec, static_cast<uint32_t>(msec));
  g::WriteU32(base, kSvFrameMsec + 4, 0);
  if (n > 0) g_hosting = g::ReadU32(base, kSvTime) != sv_time_before;  // the server stopped: as the game again
  // [rexglue-native thread2] 2026-12-01 no update this frame: its animated models ready to draw, as after the last
  // update. The original function, not its hook: no update happened, so pose_blend takes no
  // snapshot (it counts updates by them); the hook's bones stay as the last update left them.
  if (n == 0 && g_game_armed) {
    const PPCContext saved = ctx;
    __imp__sub_8255FFA8(ctx, base);
    ctx = saved;
    ++g_counts.redraw_marks;
  }
  // [acct2-main] round K: the frame's place between the last two updates, for the views' draws (game/pose_blend.cpp);
  // [rexglue-native thread2] V4: and each local player's ridden vehicle (game/ride_bones.cpp)
  FrameBlend(base, Back());
  ++g_counts.frames;
  if (n == 0) ++g_counts.none;
  if (n > 1) ++g_counts.multi;
  DebugLine();
}

bool Stepping(int hz, int msec) { return hz > 0 && g_hosting && (msec > 0 || g_empty_frame); }

// One of the frame's other systems: already run in the updates when g_block_ran (Com_Frame's call only).
bool SkipSystem(const PPCContext& ctx, uint32_t ret) { return g_block_ran && static_cast<uint32_t>(ctx.lr) == ret; }

}  // namespace

// 0x8253AB98(block, seconds, 0): the first of Com_Frame's systems (its first call: the frame's updates run from here
// with cod3mp_server_hz); the second and third calls are left out when they ran in the updates.
REX_HOOK_RAW(sub_8253AB98) {
  const uint32_t ret = static_cast<uint32_t>(ctx.lr);
  if (ret == kRetSystem1) {
    // [acct2-main] 2026-11-28 round K: the last frame's blended poses back to the update's, before any of this frame's
    // game code (game/pose_blend.cpp, only where the buffer still holds the blend)
    cod3::ride_bones::Restore(base);  // [rexglue-native thread2] V4: the ridden vehicles' bones as the update left them
    cod3::pose_blend::Restore(base);
    g_block_ran = false;
    const int hz = Hz();
    ClockChange(hz);
    const int msec = ctx.r29.s32;  // Com_Frame's msec (it passes the same to SV_Frame)
    // Com_Frame divided by this frame's 0 ms: K / 1, as its millisecond count (at least 1) says.
    if (g_empty_frame) g::WriteF32(base, kFrameTime + 12, g::ReadF32(base, kFrameTimeK));
    TurnTimeFrame(msec);  // [acct2-main] 2026-11-28 game/turn_time.h, every frame
    if (Stepping(hz, msec) && REXCVAR_GET(cod3mp_server_step_systems)) {
      GameUpdates(ctx, base, hz, msec, true);
      g_block_ran = true;
      return;
    }
    // [acct2-main] round K: a frame as the game (one update, or a client's): the update's pose (GameUpdates says
    // otherwise when the SV_Frame hook steps)
    if (!Stepping(hz, msec)) FrameBlend(base, 0.0f);  // [rexglue-native thread2] V4: the ridden vehicles too
  } else if (g_block_ran && (ret == kRetSystem2 || ret == kRetSystem3)) {
    return;
  }
  __imp__sub_8253AB98(ctx, base);
}

REX_HOOK_RAW(sub_824AFFA8) {
  if (SkipSystem(ctx, kRet824AFFA8)) return;
  __imp__sub_824AFFA8(ctx, base);
}
REX_HOOK_RAW(sub_82430278) {
  if (SkipSystem(ctx, kRet82430278)) return;
  __imp__sub_82430278(ctx, base);
}
REX_HOOK_RAW(sub_82537EA8) {
  if (SkipSystem(ctx, kRet82537EA8)) return;
  __imp__sub_82537EA8(ctx, base);
}
REX_HOOK_RAW(sub_8254D098) {
  if (SkipSystem(ctx, kRet8254D098)) return;
  __imp__sub_8254D098(ctx, base);
}
REX_HOOK_RAW(sub_8256FFC8) {
  if (SkipSystem(ctx, kRet8256FFC8)) return;
  __imp__sub_8256FFC8(ctx, base);
}

// SV_Frame(msec): already run in the updates (Com_Frame's call), or stepped here (systems off), or as the game.
REX_HOOK_RAW(sub_82535810) {
  const bool from_frame = static_cast<uint32_t>(ctx.lr) == kRetSvFrame;
  if (from_frame && g_block_ran) {
    g_block_ran = false;
    return;
  }
  const int hz = Hz();
  const int msec = ctx.r3.s32;
  if (from_frame && Stepping(hz, msec)) {
    ClockChange(hz);
    GameUpdates(ctx, base, hz, msec, false);
    return;
  }
  const uint32_t sv_time_before = g::ReadU32(base, kSvTime);
  __imp__sub_82535810(ctx, base);
  // [input-port] 2026-11-24 a key tap waits for an update (FPS-RULE14 I4), only while this machine hosts: svs.time
  // moves only then (a client's SV_Frame runs no game update).
  if (g::ReadU32(base, kSvTime) != sv_time_before) cod3::binds::NoteGameUpdate();
  if (msec > 0 && g::ReadU32(base, kSvTime) != sv_time_before)
    g_updates_total.fetch_add(1, std::memory_order_relaxed);  // [acct2-bro] 2026-11-29 UpdatesTotal: as the game
  if (from_frame) {
    g_hosting = g::ReadU32(base, kSvTime) != sv_time_before;
    if (hz > 0) {
      ++g_counts.frames;
      ++g_counts.updates;
      DebugLine();
    }
  }
}

// [acct2-main] 2026-11-28 round K (FRAMERATE-AUDIT-2026-11-28 G5 in cod3mp): 0x8255FFA8, G_RunFrame's last call (the
// campaign's 0x8253F438, game/server_step.cpp): the animated list's models ready to draw, one bit per local view at
// model +0xC0. After it, each of those models as this update left its bones (game/pose_blend.cpp).
REX_HOOK_RAW(sub_8255FFA8) {
  __imp__sub_8255FFA8(ctx, base);
  g_game_armed = true;  // [rexglue-native thread2] 2026-12-01: a game ran; 0-update frames mark again
  // [rexglue-native thread2] 2026-12-01 VEHICLES V4: each local player's ridden vehicle as this update left it, the
  // update numbered by the clock's tick (GameUpdates moves it after SV_Frame returns; a long frame's one update jumps
  // it, so its pair isn't "in a row"; as the game, with cod3mp_server_hz 0, it stays and nothing pairs)
  cod3::ride_bones::AfterUpdate(ctx, base, RiddenVehicles(base), static_cast<uint64_t>(g_clock.tick));
  cod3::pose_blend::AfterUpdate(base);
}

// SV_SendClientMessages: with several updates in one frame the last one sends, and in a long frame one every 100 ms.
REX_HOOK_RAW(sub_825334E8) {
  if (g_skip_send) {
    ++g_counts.skipped_sends;
    g::WriteU32(base, kGameFramePending, 0);
    return;
  }
  __imp__sub_825334E8(ctx, base);
}

// [rexglue-native thread2] 2026-12-08 The server-time check (<work>/thread2/helpers/servertime/SERVERTIME.md;
// BRO's same bug: W/results/waw-decomp-bro1/proof/servertime/REVIEW.md). G_RunEntity skips an entity already run on
// level.framenum (level +152), so a game frame run twice on one framenum loses its second run for every entity
// (vehicles, movers, physics objects would think less often than the steps). In cod3mp the clock advance (vmMain
// 0x82594C88 case 11, from SV_RunGameFrame 0x82531B28; the game frame 0x82593D50 from the post-frame step 0x82534DB0)
// and the game frame pair up in each SV_Frame only while the skipped snapshot sends clear the "game frame ran, not
// sent" flag; this counts any break of that pairing. Expected: no "server time:" warning at any frame rate.
namespace {
constexpr uint32_t kLevelFramenum = 0x82C281D0 + 152;  // level.framenum
uint32_t g_last_run_framenum = 0;
bool g_framenum_seen = false;
uint64_t g_same_framenum_runs = 0;
}  // namespace
REX_EXTERN(__imp__sub_82593D50);
REX_HOOK_RAW(sub_82593D50) {
  const uint32_t framenum = g::ReadU32(base, kLevelFramenum);
  if (!g_framenum_seen) {
    g_framenum_seen = true;
    REXLOG_INFO("cod3: server time check on: one game frame per level.framenum (frame number {})", framenum);
  } else if (framenum == g_last_run_framenum) {
    const uint64_t n = ++g_same_framenum_runs;
    if ((n & (n - 1)) == 0 || n % 3600 == 0)
      REXLOG_WARN("cod3: server time: the game frame ran again on frame number {} ({} times so far): entities "
                  "skip that run", framenum, n);
  }
  g_last_run_framenum = framenum;
  __imp__sub_82593D50(ctx, base);
}
