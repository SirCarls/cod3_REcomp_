// cod3mp: [rexglue-native thread2] 2026-12-01 V20: leaving a tank resets the HUD mode of the player who left it,
// not that of whichever local player happens to be the game's active client. Plus the vehicle-exit trace
// (cod3mp_debug_vehicle_exits). helpers/vehicles/VEHICLES.md V20, fix-v12-14/README.md section 5.
//
// The bug. The game's vehicle exit 0x8257ABF0 (any rider: death, leave, eject, seat change; MP runs it from peer
// message handlers, so on every console of the match for every rider) ends its tank part with:
//   if the vehicle's type (its definition +0x20, r20) is 2 (a tank) and the in-game overlay's HUD mode for the ACTIVE
//   local client (IGOFrontEnd *0x82C6B210, word 0x80 + *0x82BCBE9C) is not 0: set it to 0 and reset the overlay
//   (0x824E5A18)
// (generated cod3mp_recomp.24.cpp, sub_8257ABF0 at 0x8257B180..0x8257B1B8). It is exactly what the game's own
// SetHudMode (0x824C5FC8, import +0x528: r3 the mode, r4 the local client; it stores the mode in word 0x80 + client,
// returns when unchanged, and on 0 tail-calls 0x824E5A18, on 3 0x824F3AF8) does for mode 0, but keyed by the active
// client and not gated on the rider being one of this console's players. With 2-4 local players the active client at
// a peer message is whichever player the game last worked for, so:
//   - a local rider leaving a tank leaves its own tank HUD mode set and can clear another local player's;
//   - a REMOTE rider leaving a tank (system link) clears the active local player's tank HUD mode.
// The block is not gated on the rider being local at all (the local-only part of the exit starts after it, at
// 0x8257B1BC: `bl 0x820B0D10`).
//
// The fix: a mid-asm hook at 0x8257B180 (mp/config/codmp.toml, Cod3MpExitTankHud) that replaces that block with the
// game's own SetHudMode(0, the rider's local client), only when the rider is one of this console's players (the
// game's own test 0x820B0D10: ps +0xAF4 is the local client and its record 0x82B3FDE8 + 0x1380 * client + 0x758 is 2,
// the same test the exit uses for its local part). The hook returns true, which jumps to 0x8257B1BC, the block's own
// end. Registers after the block: nothing it sets is read before being set again (checked in the generated code:
// r3/r11 are reloaded at 0x8257B1BC, r10 at 0x8257B2D4 onwards is set first).
// Why not set the active client to the rider around the exit: exits run from peer-message dispatch
// (bdNetImpl::receiveAndDispatchAll 0x821BD8C0 -> 0x821BF1B0 -> bdSession::accept -> MPPlayerManager__vfunc_1), and
// the active client is read by the client, menu and HUD code; the game's own per-player function takes the client as
// an argument, so nothing global changes and no thread question arises. The overlay is written at the same place,
// on the same thread, as the game's own block writes it today.
//
// cl_stance (the exit's other global, 0x8257B32C: Dvar_SetVariant 0x8254F0C8("cl_stance", "0")): nothing to change.
// In cod3mp nothing registers or reads a dvar of that name (strings.tsv: 0x82065680 is used only by 0x8257ABF0; the
// campaign's stance code 0x8250DF50..0x8250E300 reads its own copy, the MP stance code does not), and there is no
// _p2.._p4 copy. MP keeps each local player's stance in 0x82B57804[client] (0x82522E00, cl_stanceTemp /
// cl_stanceHoldTime), and the exit already resets that one keyed by the rider's own client (ps +0xAF4, the local
// part after 0x8257B32C). The write is a campaign leftover that changes nothing for players 1-4.
//
// Differs from the console (gameplay patch class, like V6-V8): the console keyed the reset by the active client.
// 1P with no remote riders: identical (the rider is the active client, client 0). [proof build only, removed at
// landing] cod3mp_debug_exit_hud_old (cod3/Debug, off): true lets the game's own block run.
//
// The trace: cod3mp_debug_vehicle_exits (cod3/Debug, off): one line per vehicle exit (before and after), per "died"
// (type 0x2E, 0x823FBF78), "seat exit" (type 0x48, 0x82403478) and "player leaves" (type 0x61, 0x823FB298) message
// handled, and per engine spawn (0x82593608), each with the level time (0x82C2826C, ms) and a host clock in
// microseconds, so a run shows whether the death, the exit and the respawn land in the same message pump or frames
// apart (README section 2), and the riding fields at each step. Off: one cvar read per call.

#include <chrono>
#include <cstdint>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

#include "game/guest.h"

REXCVAR_DEFINE_BOOL(cod3mp_debug_vehicle_exits, false, "cod3/Debug",
                    "Log every vehicle exit, the died / seat-exit / player-leaves peer messages and every spawn, "
                    "with the riding fields and timings (VEHICLES V12-V14, V20)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [proof build only, removed at landing]
REXCVAR_DEFINE_BOOL(cod3mp_debug_exit_hud_old, false, "cod3/Debug",
                    "Proof runs: leaving a tank resets the HUD mode of the active local client, as the console did "
                    "(off: that of the player who left, only when it is one of this console's players)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [end proof build only]

REX_EXTERN(__imp__sub_8257ABF0);  // the vehicle exit (r3 the rider, r4 place it outside)
REX_EXTERN(__imp__sub_823FBF78);  // peer message 0x2E "died"
REX_EXTERN(__imp__sub_82403478);  // peer message 0x48 "seat exit"
REX_EXTERN(__imp__sub_823FB298);  // peer message 0x61 "player leaves"
REX_EXTERN(__imp__sub_82593608);  // the engine spawn (every spawn, join type 3 included)

namespace {

namespace g = cod3::guest;

constexpr uint32_t kIsThisConsolesPlayer = 0x820B0D10;  // (entity) -> byte; the exit's own local test
constexpr uint32_t kSetHudMode = 0x824C5FC8;            // import +0x528: (mode, local client)
constexpr uint32_t kOverlayPtr = 0x82C6B210;            // IGOFrontEnd*, made at each level load (DM decomp/82500000.c:2150)
constexpr uint32_t kOverlayHudMode = 0x80 * 4;          // + 4 * client: the HUD mode, 0 normal
constexpr uint32_t kActiveClient = 0x82BCBE9C;          // the game's active local client
constexpr uint32_t kLevelTime = 0x82C2826C;             // level time, ms
constexpr uint32_t kVehicleDefType = 0x20;              // u16 in the vehicle's definition (r20): 2 = tank
constexpr uint16_t kTank = 2;
constexpr int32_t kLocalPlayers = 4;

// Entity and playerState fields (MP; README section 1).
constexpr uint32_t kEntClient = 0x200;       // the gclient / playerState
constexpr uint32_t kEntVehicle = 0x1B0;      // the vehicle handle the rider is in
constexpr uint32_t kPsPmType = 0x24;
constexpr uint32_t kPsFlags = 0xF0;          // bit 0x100000 riding (with 0x200000, 0x400000)
constexpr uint32_t kPsSeat = 0x514;
constexpr uint32_t kPsVehicleType = 0x518;
constexpr uint32_t kPsLocalClient = 0xAF4;
constexpr uint32_t kRidingBits = 0x700000;
constexpr uint32_t kEntityList = 0x82BCC7FC;  // *: entity per server client, + 4 * (client + 1)

bool Valid(uint32_t p) { return p >= 0x10000 && p < 0xC0000000u && (p & 3) == 0; }

int64_t HostMicros() {
  using namespace std::chrono;
  return duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count();
}

bool Tracing() { return REXCVAR_GET(cod3mp_debug_vehicle_exits); }

struct Riding {
  uint32_t flags = 0, vehicle_handle = 0;
  int32_t seat = -1, type = 0, pm_type = -1, local = -1;
};

Riding ReadRiding(uint8_t* base, uint32_t ent) {
  Riding r;
  if (!Valid(ent)) return r;
  r.vehicle_handle = g::ReadU32(base, ent + kEntVehicle);
  const uint32_t ps = g::ReadU32(base, ent + kEntClient);
  if (!Valid(ps)) return r;
  r.flags = g::ReadU32(base, ps + kPsFlags) & kRidingBits;
  r.seat = g::ReadS32(base, ps + kPsSeat);
  r.type = g::ReadS32(base, ps + kPsVehicleType);
  r.pm_type = g::ReadS32(base, ps + kPsPmType);
  r.local = g::ReadS32(base, ps + kPsLocalClient);
  return r;
}

void LogRiding(uint8_t* base, const char* when, uint32_t ent) {
  const Riding r = ReadRiding(base, ent);
  REXLOG_INFO("cod3mp: vehicle exits: {}: entity {:08X} (local client {}): riding bits {:06X}, seat {}, vehicle "
              "type {}, vehicle handle {:08X}, pm_type {}; active client {}, level time {}, host us {}",
              when, ent, r.local, r.flags, r.seat, r.type, r.vehicle_handle, r.pm_type,
              g::ReadS32(base, kActiveClient), g::ReadS32(base, kLevelTime), HostMicros());
}

// Every local player's riding fields (after a peer message), found through the server's entity list.
void LogLocalPlayers(uint8_t* base, const char* when) {
  const uint32_t list = g::ReadU32(base, kEntityList);
  if (!Valid(list)) return;
  for (int32_t client = 0; client < 24; ++client) {
    const uint32_t ent = g::ReadU32(base, list + 4 * uint32_t(client + 1));
    if (!Valid(ent)) continue;
    const Riding r = ReadRiding(base, ent);
    if (r.local < 0 || r.local >= kLocalPlayers) continue;
    REXLOG_INFO("cod3mp: vehicle exits: {}: player {} (server client {}): riding bits {:06X}, seat {}, vehicle "
                "type {}, pm_type {}; level time {}, host us {}",
                when, r.local + 1, client, r.flags, r.seat, r.type, r.pm_type, g::ReadS32(base, kLevelTime),
                HostMicros());
  }
}

}  // namespace

// Mid-asm hook at 0x8257B180 (mp/config/codmp.toml), registers ["ctx", "base"], jump 0x8257B1BC on true.
// r20: the vehicle's definition; r24: the rider.
bool Cod3MpExitTankHud(PPCContext& ctx, uint8_t* base) {
  // [proof build only, removed at landing]
  if (REXCVAR_GET(cod3mp_debug_exit_hud_old)) return false;  // the game's own block (active client)
  // [end proof build only]
  const uint32_t def = ctx.r20.u32, rider = ctx.r24.u32;
  if (!Valid(def) || g::ReadU16(base, def + kVehicleDefType) != kTank) return true;  // the block does nothing then
  const uint32_t overlay = g::ReadU32(base, kOverlayPtr);
  if (!Valid(overlay)) return true;  // no in-game overlay (the game's block would read through it)
  int32_t client = -1;
  {
    g::Call call(ctx, base);
    if ((call.Invoke(kIsThisConsolesPlayer, {rider}) & 0xFF) == 0) return true;  // a remote rider: no local HUD
  }
  const uint32_t ps = g::ReadU32(base, rider + kEntClient);
  client = Valid(ps) ? g::ReadS32(base, ps + kPsLocalClient) : -1;
  if (client < 0 || client >= kLocalPlayers) return true;
  const uint32_t mode = g::ReadU32(base, overlay + kOverlayHudMode + 4 * uint32_t(client));
  if (mode == 0) return true;  // as the game's block: only a mode that is set is reset
  {
    g::Call call(ctx, base);
    call.Invoke(kSetHudMode, {0, uint64_t(uint32_t(client))});
  }
  const int32_t active = g::ReadS32(base, kActiveClient);
  REXLOG_INFO("cod3mp: vehicle exit: player {} left a tank: its HUD mode {} -> 0 (the console reset the active "
              "client's, {})",
              client + 1, mode, active);
  return true;
}

REX_HOOK_RAW(sub_8257ABF0) {
  const bool trace = Tracing();
  const uint32_t rider = ctx.r3.u32;
  if (trace) LogRiding(base, ctx.r4.u32 & 0xFF ? "exit (place outside) before" : "exit before", rider);
  __imp__sub_8257ABF0(ctx, base);
  if (trace) LogRiding(base, "exit after", rider);
}

REX_HOOK_RAW(sub_823FBF78) {
  const bool trace = Tracing();
  if (trace) LogLocalPlayers(base, "died message (0x2E) before");
  __imp__sub_823FBF78(ctx, base);
  if (trace) LogLocalPlayers(base, "died message (0x2E) after");
}

REX_HOOK_RAW(sub_82403478) {
  const bool trace = Tracing();
  if (trace) LogLocalPlayers(base, "seat exit message (0x48) before");
  __imp__sub_82403478(ctx, base);
  if (trace) LogLocalPlayers(base, "seat exit message (0x48) after");
}

REX_HOOK_RAW(sub_823FB298) {
  const bool trace = Tracing();
  if (trace) LogLocalPlayers(base, "player leaves message (0x61) before");
  __imp__sub_823FB298(ctx, base);
  if (trace) LogLocalPlayers(base, "player leaves message (0x61) after");
}

REX_HOOK_RAW(sub_82593608) {
  const bool trace = Tracing();
  const uint32_t ent = ctx.r3.u32;
  if (trace) LogRiding(base, "spawn before", ent);
  __imp__sub_82593608(ctx, base);
  if (trace) LogRiding(base, "spawn after", ent);
}
