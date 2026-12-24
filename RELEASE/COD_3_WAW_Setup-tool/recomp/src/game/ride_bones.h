// cod3 - [claude-9b-think] 2026-10-27: the turret and gun of the vehicle the player rides drawn between the game's
// updates (cod3_blend_ride_bones), stage 1 of FINDINGS-ANIM-BLEND. server_step.cpp calls it.
// [rexglue-native thread2] 2026-12-01 VEHICLES V3/V4: both programs, one ridden vehicle per local view (1-4 split-screen
// players; cod3mp's game/mp/server_step_mp.cpp passes them, the campaign its one player's), the rest of the ridden
// vehicle's moving bones (wheels) too, and no blend while the updates go on without the game (paused).
#pragma once

#include <cstdint>

#include "game/guest.h"  // PPCContext, guest calls

namespace cod3::ride_bones {

inline constexpr int kViews = 4;  // local views (split-screen players), by the game's local client number
// The match's most clients: cod3mp's own loops over the players' entities stop at 24 (the entity list *0x82BCC7FC
// [n + 1], n < 0x18: 0x824F9410 at mp/decomp/824F0000.c:5513-5612, 0x823ED658, 0x8239EC38, 0x823A0180, 0x823EFCA8).
// A vehicle is occupied only by a player, so there are never more occupied vehicles than this: with a slot for each,
// none is ever left to the draw-time blend (no cap of ours).
inline constexpr int kMaxClients = 24;
inline constexpr int kOthers = kMaxClients;  // occupied vehicles that aren't a local view's
inline constexpr int kSlots = kViews + kOthers;

// The vehicle each local view's player rides, by local client number (the game's own view identity: cod3mp's turret
// camera 0x82460B60 reads the view's player from the entity list by its cg's +0x1E0, the campaign's 0x82446598 by
// 0x82A2A1C8). ent 0: none. handle: the rider's vehicle handle (index and generation), the key a reused entity slot
// can't match; 0 in the campaign, where the vehicle's own +500 is read.
// [rexglue-native thread2] 2026-12-01 VEHICLES V4 (coordinator: no visible glitch): every other vehicle someone rides
// too (others), so the client game places its riders from the same blended bones the vehicle is drawn with
// (cod3mp's 0x82469968 seats a rider's body by the seat's tag, before the draws). Each entity once in all of it.
struct Ridden {
  uint32_t ent[kViews] = {};
  uint32_t handle[kViews] = {};
  int others = 0;
  uint32_t other_ent[kOthers] = {};
  uint32_t other_handle[kOthers] = {};
};

// The end of each game update (the campaign's 0x8253F438 hook, cod3mp's 0x8255FFA8, after the game's code): each
// ridden vehicle's bones as the update left them, and which of them to blend until the next update. update: the
// update's number (cod3mp: its clock's tick; the campaign reads the animation's counter 0x82A2ABC0 and ignores it).
// Game thread.
void AfterUpdate(PPCContext& ctx, uint8_t* base, const Ridden& ridden, uint64_t update);

// Before anything of the frame is drawn (the campaign: CG_DrawActiveFrame's entry; cod3mp: after the frame's
// updates, before any view's client game frame): each ridden vehicle's bones `back` of the way from the last update's
// pose back to the one before (Back(): 1 right after an update, 0 when the next is due), once per vehicle however
// many views ride it. updates: how many updates the clock has run (an update with no AfterUpdate, as while paused,
// stops the blends until the next one). Puts back a blend still in the buffer first. Game thread.
void Blend(uint8_t* base, const Ridden& ridden, float back, uint64_t updates);

// The ridden vehicles' models (0: none; the views' first, then the others'), for pose_blend's FrameStart to leave
// alone whatever cod3_blend_ride_bones is: their cameras and riders read them before the draws, so a blend at the
// draw would put the turret off the camera and the gunner off the turret.
void Models(uint8_t* base, const Ridden& ridden, uint32_t out[kSlots]);

// Before any of the frame's game code (the campaign's PutBackDrawn; cod3mp: the frame's first system call): the
// update's bones back, each only where the buffer still holds the blend. Game thread.
void Restore(uint8_t* base);

// The renderer's draw of a scene node (the campaign's 0x8242E450 hook, cod3mp's 0x82446458, before it runs): the
// verify counters. Any thread.
void AtDraw(uint8_t* base, uint32_t node);

// A clock change: the snapshots go (a blend in the buffer is still put back by Restore).
void Forget();

// [rexglue-native thread2 helper] 2026-12-01 ridetest: cod3_debug_vehicle_counters (game/ride_test.cpp) reads each
// slot's counts through this, cod3_debug_ride_bones or not. Totals since the program started (never reset: the log's
// per-second resets are added back), game thread. Counting only.
#define COD3_RIDE_BONES_TOTALS 1  // both programs have ride_bones (a build where cod3mp hasn't says 0)
inline constexpr int kTotalViews = kViews;  // the local views Totals() has (slots 0..kTotalViews-1)
struct ViewTotals {
  uint32_t ent = 0;      // the slot's vehicle now (0: none)
  int32_t number = -1;   // its handle (index and generation)
  uint64_t updates = 0, pairs = 0, guards = 0;  // guards: anchor turn + move, bone turn + move
  uint64_t frames = 0, blended = 0, verified = 0, no_pair = 0, back0 = 0, stale = 0, shared = 0, changed = 0;
  uint64_t restored = 0, kept = 0, undrawn = 0;
};
ViewTotals Totals(int slot);

// The campaign's one player (view 0).
inline Ridden One(uint32_t vehicle) {
  Ridden r;
  r.ent[0] = vehicle;
  return r;
}

}  // namespace cod3::ride_bones
