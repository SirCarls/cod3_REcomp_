// cod3 - [rexglue-native thread2 helper] 2026-12-01 The vehicle seat's yaw, one per local player (VEHICLES.md V5), and
// the seat turn's frame-rate check (VEHICLES.md V1, FRAME-AUDIT part 10 item 3). Campaign and multiplayer.
//
// V5, found (paper): the driver's steering wheel angle (the "seat yaw") is kept in ONE float for the whole program,
// campaign 0x82A2A1F4, multiplayer 0x82BCBEC8, next to four floats the turn copies on each call from the state's
// INTERACTSTATEFILE record (state +0x1C: steeringWheelAngleMax, steeringAngleKeepTurn, steeringWheelTurnRate,
// steeringWheelAngleFactor; campaign 0x825D19D8..E4, multiplayer 0x825DAB14..20). The interaction that turns it is one
// per local player (Interaction*[4], addresses.h interact::kPerClient), the float is not. Nine functions of the
// InteractStateVehicle family read or write it (the hooks at the bottom). With two or more local players driving
// (MP: forest, mp_fuel, mp_hosta, ederdam, mp_merv, poissons; VEHICLES.md, map data), each one's steering animation
// and turn-left/right state follow the others' stick, and one player's claim or release resets the others'. The
// vehicle's own steering is not affected (it reads the vehicle's stick). The console's design, so this fix DIFFERS
// FROM THE CONSOLE, for the split-screen rule (AGENTS: "Player 1 only isn't done"); cod3_debug_seat_yaw_old restores
// the console's shared angle.
//
// Fix (cod3_debug_seat_yaw_old false, the default): one copy of the five floats per local player. The game runs a
// player's interaction with the active local client (addresses.h kActiveLocalClient) set to that player, and the
// family reads that same global itself (Idle enter and Turn update claim the seat for the active client's entity:
// decomp/82500000.c, 0x82507C88 and 0x82507980), so the active client is the owner of every family call. On entry to
// a family function for client c, when the floats hold another client's values, they go to that client's copy and c's
// copy comes in. Nothing is written back on exit: the floats stay c's until another client's call. So:
//  - one local player: the owner never changes and nothing is ever written: the same bytes as before;
//  - a reader outside the family (none known) sees the last player's values, as on the console.
//
// Threads: the family runs in cgame on the game's main thread, one local client after another (fov.cpp:16-19; the
// family's own reads of the single active-client global would break if two clients' calls overlapped). The hooks
// check it anyway: a family call that starts while another thread is inside one is counted, logged once, and left on
// the shared floats (the console's behavior) instead of swapping under the other thread.
//
// V1, found (paper, both programs): InteractStateVehicleBase__vfunc_11 (campaign 0x824F5580, multiplayer 0x82510800)
// looks like "speed += 60 * dt, yaw += speed * dt" (the FRAME-AUDIT reading), but the speed is clamped to the range
// [limit, limit] with the same limit on both sides (the seat's +0x4B4, multiplayer +0x590; decomp/824F0000.c:3617-3661,
// generated cod3_recomp.81.cpp ~29730-29750 and cod3mp_recomp.52.cpp: both compares against the same register). So
// the speed is always the limit, the turn is a constant rate times the drawn frame's time, and a fixed rate times dt
// summed over frames is rate * t at any frame rate: nothing to correct. FRAME-AUDIT's acceleration never happens; its
// console-matching formula with a = 0 is the game's own step. This file adds only a probe (cod3_debug_seat_turn) that
// proves it in a run: the stored speed equals the limit on every call and the yaw never moves faster than limit * dt.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

#include "game/addresses.h"
#include "game/guest.h"

REXCVAR_DEFINE_BOOL(cod3_debug_seat_yaw_old, false, "cod3",
                    "Proof switch (VEHICLES V5): one vehicle seat turn for every local player, as the console had it "
                    "(split screen riders turn each other's seats); off, the default: one per local player "
                    "(game/seat_yaw.cpp)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_debug_seat_yaw, false, "cod3",
                    "Log every 2 s the vehicle seat family's calls per local player, the turn swaps between players and "
                    "any call on a second thread or for another player's state (game/seat_yaw.cpp; split-screen test)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_debug_seat_turn, false, "cod3",
                    "Log every 2 s per local player the seat turn's speed against its limit and the fastest turn per "
                    "second (game/seat_yaw.cpp; a test of the frame-rate rule: the turn must be the same at any fps)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

namespace {
namespace g = cod3::guest;
namespace a = cod3::addr;

#if defined(COD3_MP)
constexpr uint32_t kSeatYaw = 0x82BCBEC8;     // the seat's turn (float); 0x2C after the active local client
constexpr uint32_t kSeatLimits = 0x825DAB14;  // four floats copied from the seat's settings each call
constexpr uint32_t kSettingsSpeed = 0x590;    // the settings record's turn speed (its +0x588..+0x594 are the four)
constexpr uint32_t kEntityHandles = 0x82BD1FC0;  // 8 bytes an entity: +0 the entity, +4 its generation
constexpr uint32_t kEntVehicleInfo = 0x20C;      // the entity's vehicle record (the turn returns when it is 0)
#else
constexpr uint32_t kSeatYaw = 0x82A2A1F4;
constexpr uint32_t kSeatLimits = 0x825D19D8;
constexpr uint32_t kSettingsSpeed = 0x4B4;  // +0x4AC..+0x4B8
constexpr uint32_t kEntityHandles = 0x82A2DCD0;
constexpr uint32_t kEntVehicleInfo = 0x21C;
#endif
constexpr uint32_t kStateLink = 400;  // InteractState: the interaction's target record, +0xC the vehicle's handle
constexpr uint32_t kLimitCount = 4;
constexpr uint32_t kStateSettings = 0x1C;  // InteractState: the seat's settings record
constexpr uint32_t kStateSpeed = 0x1A0;    // InteractStateVehicleBase: the turn speed it stored
constexpr uint32_t kPlayers = 4;           // local clients: Interaction*[4]
constexpr int kMostLines = 400;

bool Valid(uint32_t p) { return p >= 0x10000 && (p & 3) == 0; }
uint64_t NowMs() {
  return uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(
                      std::chrono::steady_clock::now().time_since_epoch())
                      .count());
}

// --- V5: one copy of the seat's five floats per local player ------------------------------------------------------
struct SeatCopy {
  uint32_t yaw = 0;                   // the float's bits, as the guest holds them
  uint32_t limits[kLimitCount] = {};  //
  bool valid = false;                 // false: the player has none yet; it takes the floats as they are
};
SeatCopy g_copy[kPlayers];
int g_owner = -1;  // whose values the floats hold now; -1 nobody's (start, or the switch just changed)
bool g_old_mode = false;
std::atomic<int> g_threads_inside{0};  // threads inside a family call (1 at most, by the paper)
thread_local int t_depth = 0;          // family calls nested on this thread (Turn's update calls the turn)

struct Counts {
  uint64_t calls[kPlayers] = {}, swaps = 0, second_thread = 0, other_state = 0, no_client = 0, last_ms = 0;
};
Counts g_counts;
std::atomic<int> g_lines{0};
std::atomic<bool> g_said_thread{false};

void Save(int client, uint8_t* base) {
  SeatCopy& c = g_copy[client];
  c.yaw = g::ReadU32(base, kSeatYaw);
  for (uint32_t i = 0; i < kLimitCount; ++i) c.limits[i] = g::ReadU32(base, kSeatLimits + 4 * i);
  c.valid = true;
}
void Load(int client, uint8_t* base) {
  const SeatCopy& c = g_copy[client];
  g::WriteU32(base, kSeatYaw, c.yaw);
  for (uint32_t i = 0; i < kLimitCount; ++i) g::WriteU32(base, kSeatLimits + 4 * i, c.limits[i]);
}

// Is `state` another local player's running state (a call for player k made while the active client is c)? Debug.
bool OtherPlayersState(uint8_t* base, uint32_t state, uint32_t client) {
  for (uint32_t k = 0; k < kPlayers; ++k) {
    if (k == client) continue;
    const uint32_t it = g::ReadU32(base, a::interact::kPerClient + 4 * k);
    if (Valid(it) && g::ReadU32(base, it + a::interact::kState) == state) return true;
  }
  return false;
}

void LogCounts() {
  Counts& c = g_counts;
  const uint64_t now = NowMs();
  if (c.last_ms == 0) c.last_ms = now;
  if (now - c.last_ms < 2000) return;
  REXLOG_INFO("cod3: seat yaw: calls per player {}/{}/{}/{} in {} ms, {} swaps between players, {} on a second thread, "
              "{} for another player's state, {} with no local client; {}",
              c.calls[0], c.calls[1], c.calls[2], c.calls[3], now - c.last_ms, c.swaps, c.second_thread, c.other_state,
              c.no_client,
              REXCVAR_GET(cod3_debug_seat_yaw_old) ? "cod3_debug_seat_yaw_old: one turn for every player (console)"
                                                    : "one turn per player");
  c = Counts{};
  c.last_ms = now;
}

// The outermost family call on this thread: make the floats the active client's.
void Enter(uint8_t* base, uint32_t state) {
  const bool debug = REXCVAR_GET(cod3_debug_seat_yaw);
  const bool alone = g_threads_inside.fetch_add(1, std::memory_order_acq_rel) == 0;
  if (!alone) {
    if (debug) ++g_counts.second_thread;
    if (!g_said_thread.exchange(true, std::memory_order_relaxed))
      REXLOG_WARN("cod3: seat yaw: a vehicle seat call started while another thread was inside one; that call keeps "
                  "the shared turn (game/seat_yaw.cpp)");
    return;
  }
  const bool old_mode = REXCVAR_GET(cod3_debug_seat_yaw_old);
  if (old_mode != g_old_mode) {  // the switch changed: everyone starts again from the floats as they are
    g_old_mode = old_mode;
    for (SeatCopy& c : g_copy) c = SeatCopy{};
    g_owner = -1;
  }
  const uint32_t client = g::ReadU32(base, a::kActiveLocalClient);
  if (debug) {
    if (client < kPlayers) {
      ++g_counts.calls[client];
      if (state && OtherPlayersState(base, state, client)) ++g_counts.other_state;
    } else {
      ++g_counts.no_client;
    }
    LogCounts();
  }
  if (old_mode || client >= kPlayers || int(client) == g_owner) return;
  const int was = g_owner;
  const float was_yaw = g::ReadF32(base, kSeatYaw);
  if (was >= 0) Save(was, base);
  if (g_copy[client].valid) Load(int(client), base);  // else: the player's first call takes the floats as they are
  g_owner = int(client);
  if (debug) {
    ++g_counts.swaps;
    if (g_lines.fetch_add(1, std::memory_order_relaxed) < kMostLines)
      REXLOG_INFO("cod3: seat yaw: player {} in (turn {:.4f}), player {} out (turn {:.4f})", client + 1,
                  g::ReadF32(base, kSeatYaw), was + 1, was_yaw);
  }
}
void Leave() { g_threads_inside.fetch_sub(1, std::memory_order_acq_rel); }

// One family function: the floats are the active client's while it runs. `state` is r3 (the InteractState) for the
// debug check, 0 where r3 isn't one.
template <typename Original>
void Family(PPCContext& ctx, uint8_t* base, Original original, uint32_t state) {
  if (t_depth++ == 0) Enter(base, state);
  original(ctx, base);
  if (--t_depth == 0) Leave();
}

// --- V1: the seat turn's probe ---------------------------------------------------------------------------------------
struct TurnCounts {
  uint64_t calls = 0, pinned = 0, unpinned = 0, too_fast = 0;
  double seconds = 0, turned = 0, fastest = 0, speed = 0;
};
TurnCounts g_turn[kPlayers];
uint64_t g_turn_last_ms = 0;

// The turn's own first test (it returns before storing anything when it fails): the target's vehicle handle is live
// and the entity has a vehicle record.
bool TurnRuns(uint8_t* base, uint32_t state) {
  const uint32_t link = g::ReadU32(base, state + kStateLink);
  if (!Valid(link)) return false;
  const uint32_t handle = g::ReadU32(base, link + 0xC);
  const uint32_t index = handle & 0x3FFF;
  if (index >= 0x1000) return false;
  const uint32_t slot = kEntityHandles + 8 * index;
  if ((handle >> 14) != g::ReadU32(base, slot + 4)) return false;
  const uint32_t ent = g::ReadU32(base, slot);
  return Valid(ent) && g::ReadU32(base, ent + kEntVehicleInfo) != 0;
}

void ProbeTurn(uint8_t* base, uint32_t state, double dt, float yaw_before, bool ran) {
  const uint32_t client = g::ReadU32(base, a::kActiveLocalClient);
  if (!ran || client >= kPlayers || !Valid(state)) return;
  const uint32_t settings = g::ReadU32(base, state + kStateSettings);
  if (!Valid(settings)) return;
  TurnCounts& t = g_turn[client];
  const uint32_t speed_bits = g::ReadU32(base, state + kStateSpeed);
  const uint32_t limit_bits = g::ReadU32(base, settings + kSettingsSpeed);
  const float limit = g::ReadF32(base, settings + kSettingsSpeed);
  const float yaw_after = g::ReadF32(base, kSeatYaw);
  const double turned = std::fabs(double(yaw_after) - double(yaw_before));
  ++t.calls;
  (speed_bits == limit_bits ? t.pinned : t.unpinned) += 1;
  if (dt > 0) {
    t.seconds += dt;
    t.turned += turned;
    t.fastest = std::max(t.fastest, turned / dt);
    // one float step's rounding on top of limit * dt
    if (turned > double(std::fabs(limit)) * dt * (1.0 + 1e-5) + 1e-6) ++t.too_fast;
  }
  t.speed = limit;
  const uint64_t now = NowMs();
  if (g_turn_last_ms == 0) g_turn_last_ms = now;
  if (now - g_turn_last_ms < 2000) return;
  for (uint32_t k = 0; k < kPlayers; ++k) {
    TurnCounts& c = g_turn[k];
    if (c.calls == 0) continue;
    REXLOG_INFO("cod3: seat turn: player {}: {} calls over {:.3f} s, speed = its limit in {} (else {}), turned {:.4f}, "
                "fastest {:.4f} a second against the limit {:.4f}, {} faster than the limit (want 0 and 0)",
                k + 1, c.calls, c.seconds, c.pinned, c.unpinned, c.turned, c.fastest, c.speed, c.too_fast);
    c = TurnCounts{};
  }
  g_turn_last_ms = now;
}
}  // namespace

// --- The nine functions that use the seat's turn (VEHICLES.md V5, each found by its loads/stores of the float) -----
// Names are the generated ones; the campaign's address first, the multiplayer's second.
#define COD3_SEAT_FAMILY(name)                                                         \
  REX_EXTERN(__imp__##name);                                                           \
  REX_HOOK_RAW(name) { Family(ctx, base, __imp__##name, ctx.r3.u32); }

COD3_SEAT_FAMILY(InteractStateVehicleRelease__vfunc_0)   // 0x82505450 / 0x8251E9C0: release enter, keeps the turn
COD3_SEAT_FAMILY(InteractStateVehicleRelease__vfunc_11)  // 0x824F5380 / 0x82510600: release, turns back to 0
COD3_SEAT_FAMILY(InteractStateVehicleIdle__vfunc_0)      // 0x82507C88 / 0x8251FDC8: idle enter, claim sets 0
COD3_SEAT_FAMILY(InteractStateVehicleIdle__vfunc_2)      // 0x82505538 / 0x82516748: idle update
COD3_SEAT_FAMILY(InteractStateVehicleTurn__vfunc_2)      // 0x82507980 / 0x8251FAB8: turn update
COD3_SEAT_FAMILY(InteractStateVehicleBase__vfunc_7)      // 0x824F1448 / 0x8250D240: returns the turn (the camera's)
#if defined(COD3_MP)
COD3_SEAT_FAMILY(sub_825106F0)  // campaign 0x824F5470's twin: the turn as a blend weight
COD3_SEAT_FAMILY(sub_8251F8A8)  // campaign 0x82507770's twin: claim the seat, set 0
#else
COD3_SEAT_FAMILY(sub_824F5470)  // the turn as a blend weight
COD3_SEAT_FAMILY(sub_82507770)  // claim the seat, set 0
#endif
#undef COD3_SEAT_FAMILY

// The turn itself (0x824F5580 / 0x82510800): V5's swap, plus V1's probe.
REX_EXTERN(__imp__InteractStateVehicleBase__vfunc_11);
REX_HOOK_RAW(InteractStateVehicleBase__vfunc_11) {
  const uint32_t state = ctx.r3.u32;
  const double dt = ctx.f1.f64;  // the drawn frame's seconds
  if (!REXCVAR_GET(cod3_debug_seat_turn)) {
    Family(ctx, base, __imp__InteractStateVehicleBase__vfunc_11, state);
    return;
  }
  // The yaw before the call is the one the call starts from: read it after this player's copy came in.
  if (t_depth++ == 0) Enter(base, state);
  const float yaw_before = g::ReadF32(base, kSeatYaw);
  const bool ran = Valid(state) && TurnRuns(base, state);
  __imp__InteractStateVehicleBase__vfunc_11(ctx, base);
  ProbeTurn(base, state, dt, yaw_before, ran);
  if (--t_depth == 0) Leave();
}
