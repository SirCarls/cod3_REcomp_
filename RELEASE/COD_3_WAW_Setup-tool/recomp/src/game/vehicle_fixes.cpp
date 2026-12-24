// Vehicles and entity handles: three fixes that differ from the console, both programs (VEHICLES.md V6, V7, V8;
// docs/GAMEPLAY_PATCHES.md 10.1-10.3). Each is on by default and has its own proof switch that keeps the console's
// behavior (cod3_debug_..._old). The switches are for the proof runs and go at landing.
//
// [rexglue-native thread2] 2026-12-01 draft (helper vehicles/fix-v678), second version: V6 moved from the exit to the
// free path (the exit is never reached once a vehicle is freed; the README has the trace). Read from the decomp
// (P/dev/waw-decomp/cod3, SP decomp/*.c and mp/decomp/*.c) and the generated code; nothing here was run yet.
//
// Entity handles. A handle is gen << 14 | index (index < 0x1000). The table (SP 0x82A2DAD0, MP 0x82BD1DC0) has a
// free bitmap at +0 and (entity, generation) pairs from +0x200 (SP 0x82A2DCD0, MP 0x82BD1FC0), 8 bytes a slot. The
// game tests a handle as live when the index is below 0x1000, the handle's gen (handle >> 14, 18 bits) equals the
// slot's generation word (32 bits) and the slot's entity is not 0. That test is inlined at every use; we never
// change it.
//
// V6, a ridden vehicle freed without dying (G_FreeEntity's body: SP 0x82494118, MP 0x824B14F0).
//   When a vehicle dies, its die handler hands every rider to the console's exit while the vehicle still exists
//   (SP 0x82561F70 -> exit 0x8255A820 for the driver link; MP 0x825883F8 -> 0x8257E118 for each live seat). When a
//   vehicle is freed without dying (a level's delete: level interface slot 0x5DC -> 0x824B5088; a group free:
//   EntityManager__vfunc_1 0x824720F8; any G_FreeEntity), nothing calls the exit: every caller of the exit starts
//   from a live vehicle, the free's vehicle teardown (SP 0x82560DE8, MP 0x82585620) ejects nobody, the interaction's
//   Idle/Turn states just leave when the handle dies, and no player code checks a riding flag against a dead handle.
//   The rider keeps the riding flag, seat and vehicle type for the rest of the level (the STUCK0 shape) and can't
//   mount anything again (0x82541910 refuses a rider). Now each player riding a vehicle about to be freed goes
//   through the console's own leave routine, the one a normal dismount ends in (no death part: no damage, obituary,
//   score or "death" notify), while the vehicle is still whole. Skipped during the level's free-all (SP 0x82472030,
//   MP 0x824B1B28), where the console's shutdown owns everything and an exit's traces have no business running.
//
// V7, SP seat claims (0x8255ABB8, 0x82508110).
//   Both refuse a seat whose occupant word (vehicle info +0x1AC + 0x1C * seat) is non-zero (decomp/82550000.c:6900-6904,
//   decomp/82500000.c:4701-4705), dead handle or not. MP's twins (0x825816E0, 0x825215C8) and SP's own AI seat picker
//   (0x82541430, decomp/82540000.c) test the word as a handle: a dead occupant is no occupant. SP now does the same:
//   before the claim runs, a seat whose word is a dead handle is cleared (word and its flags word +0x1A8, the pair the
//   exit clears, decomp/82550000.c:6776-6777), and the claim goes on as the console's would with a free seat.
//
// V8, handle generations (SP release 0x82540878, MP 0x82561038).
//   The release adds 1 to the slot's 32-bit generation (decomp/82540000.c:311-339); the allocation (0x82540910 /
//   0x825610D0) puts only its low 18 bits in the handle. After 262,144 frees of one index the slot's generation is
//   0x40000, no handle of that slot can match it again (every lookup fails), and the release no longer matches, so
//   the slot never comes back. The generation now wraps at 18 bits (0x3FFFF + 1 -> 1, never 0: index 0 at gen 0 would
//   be handle 0, which the game reads as "none"). Every 32-bit compare in the game is then an 18-bit compare. Nothing
//   changes before the wrap. Generations are not reset at a level change, as on the console: that is what keeps an
//   old map's handle from matching a new map's entity (VEHICLES.md V13).
//
// Split screen: V6 handles every rider of the vehicle, each through the console's own exit for that rider (in
// cod3mp up to 11 seats, any mix of local and remote players), exactly as a vehicle's death does. The seat rule (V7)
// is MP's own, and V8 is one table for all players. The switches are one for the whole game (debug only).
//
// Proof build only (-DCOD3_VEHICLE_PROOF=1): cod3_test_vehicle_free, cod3_test_seat_dead_occupant and
// cod3_test_handle_gen_wrap make each case happen on demand (README.md in the helper folder has the recipes).

#include <atomic>
#include <cstdint>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

#include "game/guest.h"

REXCVAR_DEFINE_BOOL(cod3_debug_vehicle_free_old, false, "cod3",
                    "Proof switch: freeing a vehicle with a player in it leaves him riding nothing, as on the "
                    "console (riding flag, seat and vehicle type stay)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_debug_seat_claim_old, false, "cod3",
                    "Proof switch (campaign): a seat whose rider no longer exists stays taken, as on the console")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_debug_handle_gen_old, false, "cod3",
                    "Proof switch: entity handle generations count past 18 bits, as on the console (a slot freed "
                    "262,144 times can no longer be used)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_debug_vehicles, false, "cod3",
                    "Log the vehicle fixes' events: riders let out of a freed vehicle, a seat with a dead rider, a "
                    "generation that wrapped")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

#if defined(COD3_VEHICLE_PROOF)
REXCVAR_DEFINE_BOOL(cod3_test_vehicle_free, false, "cod3",
                    "Proof build: pressing Use in a vehicle frees the vehicle (campaign: the level interface's "
                    "delete; cod3mp: G_FreeEntity) instead of leaving it")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_test_seat_dead_occupant, false, "cod3",
                    "Proof build (campaign): an empty seat the player claims gets a dead rider's handle first")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_test_handle_gen_wrap, false, "cod3",
                    "Proof build: the next entity freed gets generation 0x3FFFE, and that slot's next frees are "
                    "logged (the wrap two frees later)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
#endif

namespace {
namespace g = cod3::guest;

// ---------------------------------------------------------------------------------------------------------------
// Program layouts, read from each program's exit, die handler, claim and release (decomp lines in the README).
// ---------------------------------------------------------------------------------------------------------------
struct Layout {
  uint32_t ent_table;      // (entity, generation) pairs, 8 bytes a slot
  uint32_t ent_handle;     // entity: its own handle
  uint32_t ent_client;     // entity: its gclient / playerState (0 for anything but a player)
  uint32_t ent_vehicle;    // entity: the vehicle info (0 for anything but a vehicle)
  uint32_t ps_flags;       // ps: flags; 0x100000 riding
  uint32_t seat_words;     // vehicle info: occupant handle of seat 0; +0x1C a seat
  int32_t seats;           // seats the console's own loops walk
};

#if defined(COD3_MP)
constexpr Layout kL{0x82BD1FC0, 0x1E4, 0x200, 0x20C, 0xF0, 0x1E4, 11};  // 0x825883F8's loop: 11 seats
#else
constexpr Layout kL{0x82A2DCD0, 0x1F4, 0x210, 0x21C, 0xD0, 0x1AC, 14};  // 0x82541430's loop: 14 seats
#endif

constexpr uint32_t kEntLink = 0x1B0;        // player: the vehicle's handle; vehicle: its driver's (the claim sets both)
#if defined(COD3_MP)
constexpr uint32_t kEntHealth = 0x308;      // entity health (MP's exit-from-vehicle call takes it)
#endif
constexpr uint32_t kRiding = 0x100000;      // ps flags: riding
constexpr uint32_t kSeatStride = 0x1C;
constexpr uint32_t kGenMask = 0x3FFFF;      // a handle's generation: 18 bits
constexpr uint32_t kIndexMask = 0x3FFF;
constexpr uint32_t kEntities = 0x1000;

bool Valid(uint32_t p) { return p >= 0x10000 && (p & 3) == 0; }

// The game's own liveness test of a handle, as inlined at every use.
bool Live(uint8_t* base, uint32_t handle) {
  const uint32_t index = handle & kIndexMask;
  if (index >= kEntities) return false;
  const uint32_t slot = kL.ent_table + 8 * index;
  return (handle >> 14) == g::ReadU32(base, slot + 4) && g::ReadU32(base, slot) != 0;
}

uint32_t Entity(uint8_t* base, uint32_t handle) {
  return Live(base, handle) ? g::ReadU32(base, kL.ent_table + 8 * (handle & kIndexMask)) : 0;
}

#if defined(COD3_VEHICLE_PROOF) && !defined(COD3_MP)
// A handle of the same slot that is certainly dead: the next generation.
uint32_t DeadTwin(uint32_t handle) {
  const uint32_t gen = ((handle >> 14) + 1) & kGenMask;
  return (gen == 0 ? 1u : gen) << 14 | (handle & kIndexMask);
}
#endif

uint64_t Invoke(PPCContext& ctx, uint8_t* base, uint32_t func, std::initializer_list<uint64_t> args) {
  g::Call call(ctx, base);
  return call.Invoke(func, args);
}

// ---------------------------------------------------------------------------------------------------------------
// V6: a vehicle about to be freed lets its riders out the way its death would.
// ---------------------------------------------------------------------------------------------------------------
bool g_free_all = false;  // the level's free-all is running (game thread only)
std::atomic<uint64_t> g_freed_riders{0};

// A player riding this vehicle: a player (has a client), riding, and linked to this vehicle's handle.
bool RidesThis(uint8_t* base, uint32_t rider, uint32_t vehicle_handle) {
  if (!Valid(rider)) return false;
  const uint32_t ps = g::ReadU32(base, rider + kL.ent_client);
  return Valid(ps) && (g::ReadU32(base, ps + kL.ps_flags) & kRiding) != 0 &&
         g::ReadU32(base, rider + kEntLink) == vehicle_handle;
}

void LetRidersOut(PPCContext& ctx, uint8_t* base, uint32_t vehicle) {
  if (g_free_all || !Valid(vehicle)) return;
  const uint32_t info = g::ReadU32(base, vehicle + kL.ent_vehicle);
  if (!Valid(info)) return;
  const uint32_t handle = g::ReadU32(base, vehicle + kL.ent_handle);
  if (handle == 0 || Entity(base, handle) != vehicle) return;

  // The riders: the driver link and every seat word, each once (the console's death walks the same ones).
  uint32_t riders[1 + 14] = {};
  int count = 0;
  auto add = [&](uint32_t rider_handle) {
    const uint32_t rider = Entity(base, rider_handle);
    if (rider == 0) return;
    for (int i = 0; i < count; ++i)
      if (riders[i] == rider) return;
    riders[count++] = rider;
  };
  add(g::ReadU32(base, vehicle + kEntLink));
  for (int32_t seat = 0; seat < kL.seats; ++seat)
    add(g::ReadU32(base, info + kL.seat_words + kSeatStride * static_cast<uint32_t>(seat)));

  const bool old = REXCVAR_GET(cod3_debug_vehicle_free_old);
  for (int i = 0; i < count; ++i) {
    const uint32_t rider = riders[i];
    if (!RidesThis(base, rider, handle)) continue;  // checked again: an earlier exit may have changed the links
    if (!old) {
#if defined(COD3_MP)
      // The common leave routine 0x8257E118 (vehicle, rider, health): the normal dismount reaches it through the
      // host's seat code (0x823F9610), the die handler 0x825883F8 calls it too and adds its own 9999 damage and
      // "death" notify after it (not called here). It ends a local rider's interaction, runs the exit 0x8257ABF0
      // (rider, 1), writes the health back (unchanged: we pass the vehicle's own) and, for a local rider, notifies
      // the vehicle "deactivate" (0x82C2A8A8) with the rider. The exit notifies "player_off_vehicle" (0x82C2AA9C).
      Invoke(ctx, base, 0x8257E118, {vehicle, rider, g::ReadU32(base, vehicle + kEntHealth)});
#else
      // The exit 0x8255A820 (rider, 1): the Use dismount 0x8255FC50 ends with this same call, and so does the die
      // handler 0x82561F70 (whose own death parts are not called here). The exit never reads its second argument
      // (every caller passes 1). It notifies the vehicle "player_off_vehicle" (scr_const 119, 0x82A5100C).
      Invoke(ctx, base, 0x8255A820, {rider, 1});
#endif
    }
    const uint64_t n = g_freed_riders.fetch_add(1, std::memory_order_relaxed) + 1;
    if (REXCVAR_GET(cod3_debug_vehicles))
      REXLOG_INFO("vehicles: vehicle {:08X} freed with rider {:08X} in it (#{}): {}", vehicle, rider, n,
                  old ? "left riding (old)" : "let out through the exit");
  }
}

// The free-all marks its run, so the shutdown's frees are left as they are.
template <void (*Original)(PPCContext&, uint8_t*)>
void FreeAllHook(PPCContext& ctx, uint8_t* base) {
  const bool was = g_free_all;
  g_free_all = true;
  Original(ctx, base);
  g_free_all = was;
}

template <void (*Original)(PPCContext&, uint8_t*)>
void FreeBodyHook(PPCContext& ctx, uint8_t* base) {
  LetRidersOut(ctx, base, ctx.r3.u32);
  Original(ctx, base);
}

#if defined(COD3_VEHICLE_PROOF)
// The vehicle's use handler (r3 = the vehicle, r4 = the user): with the test on, a rider's Use frees the vehicle
// instead. The use dispatch reads only the user after the handler (SP decomp/824A0000.c ~6310-6314, MP
// decomp/824C0000.c ~5354-5358), so freeing the vehicle here is safe.
bool TestFreeOnUse(PPCContext& ctx, uint8_t* base) {
  if (!REXCVAR_GET(cod3_test_vehicle_free)) return false;
  const uint32_t vehicle = ctx.r3.u32, user = ctx.r4.u32;
  if (!Valid(vehicle) || !Valid(g::ReadU32(base, vehicle + kL.ent_vehicle))) return false;
  const uint32_t handle = g::ReadU32(base, vehicle + kL.ent_handle);
  if (!RidesThis(base, user, handle)) return false;
  REXLOG_INFO("vehicles: test: freeing vehicle {:08X} (handle {:08X}) with its rider {:08X} in it", vehicle, handle,
              user);
#if defined(COD3_MP)
  Invoke(ctx, base, 0x82587928, {vehicle});  // G_FreeEntity
#else
  Invoke(ctx, base, 0x824B5088, {handle});  // the level interface's delete (slot 0x5DC): notify, G_FreeEntity
#endif
  return true;
}
#endif

// ---------------------------------------------------------------------------------------------------------------
// V8: the release with an 18-bit generation.
// ---------------------------------------------------------------------------------------------------------------
std::atomic<uint64_t> g_wraps{0};
#if defined(COD3_VEHICLE_PROOF)
int32_t g_marked_index = -1;  // the game thread only
#endif

template <void (*Original)(PPCContext&, uint8_t*)>
void ReleaseHook(PPCContext& ctx, uint8_t* base) {
  const uint32_t table = ctx.r3.u32;  // the handle table: bitmap at +0, (entity, generation) pairs from +0x200
  const uint32_t ent = ctx.r4.u32;
  const uint32_t handle = Valid(ent) ? g::ReadU32(base, ent + kL.ent_handle) : 0;
  const uint32_t index = handle & kIndexMask;
  const bool tracked = handle != 0 && index < kEntities && Valid(table);
  const uint32_t gen_addr = table + 0x200 + 8 * index + 4;

#if defined(COD3_VEHICLE_PROOF)
  if (tracked && g_marked_index < 0 && REXCVAR_GET(cod3_test_handle_gen_wrap) && Live(base, handle)) {
    g::WriteU32(base, gen_addr, kGenMask - 1);
    g::WriteU32(base, ent + kL.ent_handle, (kGenMask - 1) << 14 | index);
    g_marked_index = static_cast<int32_t>(index);
    REXLOG_INFO("vehicles: test: slot {} set to generation 0x3FFFE", index);
  }
  const uint32_t proof_handle = tracked ? g::ReadU32(base, ent + kL.ent_handle) : 0;
  const uint32_t proof_before = tracked ? g::ReadU32(base, gen_addr) : 0;
#endif

  Original(ctx, base);
  if (!tracked) return;

  const uint32_t gen = g::ReadU32(base, gen_addr);
  if (gen > kGenMask && !REXCVAR_GET(cod3_debug_handle_gen_old)) {
    const uint32_t wrapped = (gen & kGenMask) == 0 ? 1u : (gen & kGenMask);
    g::WriteU32(base, gen_addr, wrapped);
    const uint64_t n = g_wraps.fetch_add(1, std::memory_order_relaxed) + 1;
    if (REXCVAR_GET(cod3_debug_vehicles))
      REXLOG_INFO("vehicles: slot {} generation wrapped to {} (#{})", index, wrapped, n);
  }

#if defined(COD3_VEHICLE_PROOF)
  if (static_cast<int32_t>(index) == g_marked_index)
    REXLOG_INFO("vehicles: test: slot {} freed: handle gen 0x{:X}, slot gen 0x{:X} -> 0x{:X}, {}", index,
                proof_handle >> 14, proof_before, g::ReadU32(base, gen_addr),
                (proof_handle >> 14) == proof_before ? "released" : "NOT released (the slot leaks)");
#endif
}

}  // namespace

#if !defined(COD3_MP)
// ---------------------------------------------------------------------------------------------------------------
// The campaign's hooks.
// ---------------------------------------------------------------------------------------------------------------

// V6: G_FreeEntity's body (r3 = the entity; callers G_FreeEntity 0x8253D1A0 and 0x825613B0).
REX_EXTERN(__imp__sub_82494118);
REX_HOOK_RAW(sub_82494118) { FreeBodyHook<__imp__sub_82494118>(ctx, base); }

// V6: the level's free-all (every entity, at a level change; decomp/82470000.c:1126-1157).
REX_EXTERN(__imp__sub_82472030);
REX_HOOK_RAW(sub_82472030) { FreeAllHook<__imp__sub_82472030>(ctx, base); }

#if defined(COD3_VEHICLE_PROOF)
// V6 test: the vehicle's use handler (use array 0x825F3890, index 3).
REX_EXTERN(__imp__sub_82561110);
REX_HOOK_RAW(sub_82561110) {
  if (TestFreeOnUse(ctx, base)) return;
  __imp__sub_82561110(ctx, base);
}
#endif

namespace {
// V7: the seat word of a vehicle's claimed seat, as both claims compute it: the vehicle class
// (0x829B1950[info +0x178]) +0x40 is the seat the player takes.
constexpr uint32_t kClassTable = 0x829B1950;
constexpr uint32_t kSeatFlags = 0x1A8;  // info: seat 0's flags (bit 0 tested by 0x82541390)

std::atomic<uint64_t> g_dead_seats{0};

void ClaimHook(uint8_t* base, uint32_t vehicle, const char* which) {
  if (!Valid(vehicle)) return;
  const uint32_t info = g::ReadU32(base, vehicle + kL.ent_vehicle);
  if (!Valid(info)) return;
  const int16_t class_index = static_cast<int16_t>(g::ReadU16(base, info + 0x178));
  if (class_index < 0) return;
  const uint32_t vclass = g::ReadU32(base, kClassTable + 4 * static_cast<uint32_t>(class_index));
  if (!Valid(vclass)) return;
  const int32_t seat = g::ReadS32(base, vclass + 0x40);
  if (seat < 0 || seat >= kL.seats) return;
  const uint32_t word_addr = info + kL.seat_words + kSeatStride * static_cast<uint32_t>(seat);
  const uint32_t flags_addr = info + kSeatFlags + kSeatStride * static_cast<uint32_t>(seat);

#if defined(COD3_VEHICLE_PROOF)
  if (REXCVAR_GET(cod3_test_seat_dead_occupant) && g::ReadU32(base, word_addr) == 0) {
    const uint32_t players = g::ReadU32(base, 0x82A2AB40);
    const uint32_t player = Valid(players) ? g::ReadU32(base, players + 4) : 0;
    const uint32_t own = Valid(player) ? g::ReadU32(base, player + kL.ent_handle) : 0;
    if (own != 0) {
      g::WriteU32(base, word_addr, DeadTwin(own));
      g::WriteU32(base, flags_addr, g::ReadU32(base, flags_addr) | 1);
      REXLOG_INFO("vehicles: test: seat {} of vehicle {:08X} given a dead rider {:08X}", seat, vehicle,
                  DeadTwin(own));
    }
  }
#endif

  const uint32_t word = g::ReadU32(base, word_addr);
  if (word == 0 || Live(base, word)) return;
  const bool old = REXCVAR_GET(cod3_debug_seat_claim_old);
  if (!old) {
    g::WriteU32(base, word_addr, 0);
    g::WriteU32(base, flags_addr, 0);
  }
  const uint64_t n = g_dead_seats.fetch_add(1, std::memory_order_relaxed) + 1;
  if (REXCVAR_GET(cod3_debug_vehicles))
    REXLOG_INFO("vehicles: {}: seat {} of vehicle {:08X} held by a dead rider {:08X} (#{}): {}", which, seat,
                vehicle, word, n, old ? "claim refused (old)" : "seat freed");
}
}  // namespace

// V7: the vehicle claim (r3 = the vehicle entity, r4 = the player entity).
REX_EXTERN(__imp__sub_8255ABB8);
REX_HOOK_RAW(sub_8255ABB8) {
  ClaimHook(base, ctx.r3.u32, "claim 0x8255ABB8");
  __imp__sub_8255ABB8(ctx, base);
}

// V7: the turret/vehicle claim from a use object (r3 = the object; +400 -> +0xC = the vehicle's handle). Its own
// gates come first: a dead vehicle or a player already riding returns before the seat test.
REX_EXTERN(__imp__sub_82508110);
REX_HOOK_RAW(sub_82508110) {
  const uint32_t object = ctx.r3.u32;
  const uint32_t use = Valid(object) ? g::ReadU32(base, object + 400) : 0;
  const uint32_t vehicle = Valid(use) ? Entity(base, g::ReadU32(base, use + 0xC)) : 0;
  const uint32_t players = g::ReadU32(base, 0x82A2AB40);
  const uint32_t active = g::ReadU32(base, 0x82A2A1C8);  // the active local client
  const uint32_t player = Valid(players) && active < 4 ? g::ReadU32(base, players + 4 * (active + 1)) : 0;
  const uint32_t ps = Valid(player) ? g::ReadU32(base, player + kL.ent_client) : 0;
  if (vehicle != 0 && Valid(ps) && (g::ReadU32(base, ps + kL.ps_flags) & kRiding) == 0)
    ClaimHook(base, vehicle, "claim 0x82508110");
  __imp__sub_82508110(ctx, base);
}

// V8: the handle release (r3 = the table 0x82A2DAD0, r4 = the entity); its only caller is 0x82494118.
REX_EXTERN(__imp__sub_82540878);
REX_HOOK_RAW(sub_82540878) { ReleaseHook<__imp__sub_82540878>(ctx, base); }

#else  // COD3_MP
// ---------------------------------------------------------------------------------------------------------------
// cod3mp's hooks (its own functions: tools/mp_aliases.py leaves hooks inside COD3_MP alone).
// ---------------------------------------------------------------------------------------------------------------

// V6: G_FreeEntity's body (r3 = the entity; caller G_FreeEntity 0x82587928).
REX_EXTERN(__imp__sub_824B14F0);
REX_HOOK_RAW(sub_824B14F0) { FreeBodyHook<__imp__sub_824B14F0>(ctx, base); }

// V6: the map's free-all (twin of the campaign's 0x82472030).
REX_EXTERN(__imp__sub_824B1B28);
REX_HOOK_RAW(sub_824B1B28) { FreeAllHook<__imp__sub_824B1B28>(ctx, base); }

#if defined(COD3_VEHICLE_PROOF)
// V6 test: the vehicle's use handler (use array 0x825FD088, index 3).
REX_EXTERN(__imp__sub_82579CB8);
REX_HOOK_RAW(sub_82579CB8) {
  if (TestFreeOnUse(ctx, base)) return;
  __imp__sub_82579CB8(ctx, base);
}
#endif

// V7: nothing; cod3mp's claims already test the handle (mp/decomp/82580000.c:868-873, 82520000.c:836-841).

// V8: the handle release (r3 = the table 0x82BD1DC0, r4 = the entity); its only caller is 0x824B14F0.
REX_EXTERN(__imp__sub_82561038);
REX_HOOK_RAW(sub_82561038) { ReleaseHook<__imp__sub_82561038>(ctx, base); }

#endif  // COD3_MP
