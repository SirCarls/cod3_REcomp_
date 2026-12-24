// cod3 - [rexglue-native thread2 helper widescreen] 2026-12-07 DRAFT (debug, campaign): cod3_debug_state_hash, a
// per-server-frame hash of what the drawn bit decides in the game, so two runs (16:9 against 21:9, a switch off
// against on) can be compared frame by frame by the server's own clock instead of by wall time.
//
// What is hashed, per server frame (level.time, 0x82A4E790 +156 = 0x82A4E82C, which Actor_UpdateEyeInformation also
// stamps with):
//   drawn  every animated-list entity's drawn bit as the frame's AI reads it: the list 0x82A50E24 (+8 the count),
//          each handle resolved through 0x82A2DCD0 as G_RunFrame's tail 0x8253F438 resolves it, the entity's model
//          (+0x1FC) bit 0 of +0xC4 (set: not drawn since the last update). Sampled at the frame's first eye update,
//          before it runs, so it is the value that update and the rest of the frame read.
//   eye    every actor's eye result Actor_UpdateEyeInformation 0x823D14B8 writes when it runs for a new frame: the
//          eye position and direction (actor +0x1F4 .. +0x208), with the entity's number. The bit decides which of
//          its two ways it takes (the skeleton's eye bone, or the origin + 64).
//   player the player's origin (entity +336) and view angles (client +172), raw bits, so the comparison can keep only
//          the frames where both runs had the player in the same place looking the same way.
// Both hashes are order-free (a sum of mixed values) so the list's order does not matter. One log line a frame:
//   cod3: state hash: t=<level.time> drawn=<16 hex> n=<count> eye=<16 hex> m=<count> p=<6 x 8 hex>
// Off by default; reading only (the hook calls the game's function unchanged). The comparison: state_hash_compare.py.
//
// No fixed-step or demo mode exists to make two runs frame-identical (searched: timedemo, fixedtime, com_fixedtime,
// cod3_test_fixed in src/ and config/: none; cod3_test_input scripts inputs by wall time only). So the rule is: a
// server frame counts only when the player fields are equal in both runs; the drawn and eye hashes are compared on
// those frames only.

#include <climits>
#include <cstdint>
#include <cstring>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

#include "game/guest.h"

REXCVAR_DEFINE_BOOL(cod3_debug_state_hash, false, "cod3/Debug",
                    "Testing: log a hash of the AI's view of what was drawn (drawn bits, eye results) and the "
                    "player's place for each server frame (state_hash_compare.py lines two runs up)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

#if !defined(COD3_MP)  // the campaign's AI; cod3mp has no actors
namespace {

namespace g = cod3::guest;

constexpr uint32_t kLevelTime = 0x82A4E82C;      // level.time (0x82A4E790 +156)
constexpr uint32_t kAnimatedList = 0x82A50E24;   // +0 the handles, +8 how many
constexpr uint32_t kScriptEntities = 0x82A2DCD0; // (entity, generation) by a handle's low 14 bits
constexpr uint32_t kGentityTable = 0x82A2AB40;   // *(it) + 4 * (client + 1): the player's entity
constexpr uint32_t kActiveLocalClient = 0x82A2A1C8;
constexpr uint32_t kEntModel = 0x1FC, kModelDrawnBit = 0xC4, kEntNumber = 500, kEntOrigin = 336, kEntClient = 528;
constexpr uint32_t kClientViewAngles = 172;
constexpr uint32_t kActorEyeStamp = 0x1F0, kActorEye = 0x1F4;  // +0x1F4 .. +0x208: position, direction

bool Pointer(uint32_t p) { return p >= 0x10000u && (p & 3u) == 0; }
uint64_t Mix(uint64_t x) {  // splitmix64's finalizer
  x += 0x9E3779B97F4A7C15ull;
  x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
  x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
  return x ^ (x >> 31);
}

struct Frame {
  int32_t time = INT32_MIN;
  uint64_t drawn = 0, eye = 0;
  int drawn_count = 0, eye_count = 0;
  uint32_t player[6] = {};
} g_frame;

void Flush() {
  if (g_frame.time == INT32_MIN) return;
  const uint32_t* p = g_frame.player;
  REXLOG_INFO("cod3: state hash: t={} drawn={:016x} n={} eye={:016x} m={} p={:08x} {:08x} {:08x} {:08x} {:08x} {:08x}",
              g_frame.time, g_frame.drawn, g_frame.drawn_count, g_frame.eye, g_frame.eye_count, p[0], p[1], p[2],
              p[3], p[4], p[5]);
}

void BeginFrame(uint8_t* base, int32_t time) {
  Flush();
  g_frame = Frame{};
  g_frame.time = time;
  const uint32_t handles = g::ReadU32(base, kAnimatedList);
  const int32_t count = static_cast<int32_t>(g::ReadU32(base, kAnimatedList + 8));
  for (int32_t i = 0; Pointer(handles) && i < count && i < 4096; ++i) {
    const uint32_t handle = g::ReadU32(base, handles + 4u * static_cast<uint32_t>(i));
    const uint32_t slot = handle & 0x3FFFu;
    if (slot >= 0x1000u || (handle >> 14) != g::ReadU32(base, kScriptEntities + 8u * slot + 4)) continue;
    const uint32_t ent = g::ReadU32(base, kScriptEntities + 8u * slot);
    if (!Pointer(ent)) continue;
    const uint32_t model = g::ReadU32(base, ent + kEntModel);
    if (!Pointer(model)) continue;
    const uint64_t number = g::ReadU32(base, ent + kEntNumber);
    g_frame.drawn += Mix((number << 1) | (g::ReadU32(base, model + kModelDrawnBit) & 1u));
    ++g_frame.drawn_count;
  }
  const uint32_t table = g::ReadU32(base, kGentityTable);
  const uint32_t client_index = g::ReadU32(base, kActiveLocalClient);
  const uint32_t player = Pointer(table) && client_index < 4 ? g::ReadU32(base, table + 4u * (client_index + 1)) : 0;
  if (Pointer(player)) {
    for (uint32_t k = 0; k < 3; ++k) g_frame.player[k] = g::ReadU32(base, player + kEntOrigin + 4 * k);
    const uint32_t client = g::ReadU32(base, player + kEntClient);
    if (Pointer(client))
      for (uint32_t k = 0; k < 3; ++k) g_frame.player[3 + k] = g::ReadU32(base, client + kClientViewAngles + 4 * k);
  }
}

}  // namespace

// Actor_UpdateEyeInformation(actor r3): the game's, unchanged; its result read after.
REX_EXTERN(__imp__Actor_UpdateEyeInformation);
REX_HOOK_RAW(Actor_UpdateEyeInformation) {
  if (!REXCVAR_GET(cod3_debug_state_hash)) {
    __imp__Actor_UpdateEyeInformation(ctx, base);
    return;
  }
  const uint32_t actor = ctx.r3.u32;
  const int32_t time = static_cast<int32_t>(g::ReadU32(base, kLevelTime));
  if (time != g_frame.time) BeginFrame(base, time);
  const bool fresh = Pointer(actor) && static_cast<int32_t>(g::ReadU32(base, actor + kActorEyeStamp)) != time;
  __imp__Actor_UpdateEyeInformation(ctx, base);
  if (!fresh || static_cast<int32_t>(g::ReadU32(base, actor + kActorEyeStamp)) != time) return;
  const uint32_t ent = g::ReadU32(base, actor);
  uint64_t h = Pointer(ent) ? g::ReadU32(base, ent + kEntNumber) : 0xFFFFFFFFu;
  for (uint32_t k = 0; k < 24; k += 4) h = Mix(h ^ g::ReadU32(base, actor + kActorEye + k));
  g_frame.eye += h;
  ++g_frame.eye_count;
}
#endif
