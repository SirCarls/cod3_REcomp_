// cod3 - [acct2-main] 2026-11-28 round H (FRAMERATE-AUDIT-2026-11-28 G5; owner 14:26 "you should be able to run any of
// these at any framerate without problems"): every animated model (soldiers, vehicles, anything in the animated list)
// drawn between the game's last two updates, as their positions already are (cod3_blend_pose_bones). Stage 3 of
// claude-9b-think's FINDINGS-ANIM-BLEND; stage 1 is game/ride_bones.cpp (the ridden vehicle's turret and gun).
// [acct2-main] 2026-11-28 round K: both programs. The campaign's game/server_step.cpp and cod3mp's
// game/mp/server_step_mp.cpp (its host, 60 updates a second with cod3mp_server_hz) and game/mp/pose_debug_mp.cpp (the
// node draw) call it; pose_blend.cpp has each program's addresses.
#pragma once

#include <cstdint>

namespace cod3::pose_blend {

// The end of each game update (server_step's 0x8253F438 hook, cod3mp's 0x8255FFA8, after the game's code): each model
// of the animated list as the update left its bones. Game thread.
void AfterUpdate(uint8_t* base);

// Before anything is drawn (the campaign: CG_DrawActiveFrame's entry; cod3mp: after the frame's updates): this frame's
// place between the last two updates (Back(): 1 right after an update, 0 when the next is due), a model to leave alone
// (the ridden vehicle's, which cod3_blend_ride_bones draws; 0: none) and how many updates the game's clock has run (an
// update that took no snapshot, as while paused, stops the blends until the next snapshot). Puts back a blend nothing
// put back first. Game thread.
void FrameStart(uint8_t* base, float back, uint32_t skip_model, uint64_t updates);

// [rexglue-native thread2] 2026-12-01 VEHICLES V4: the same with a model to leave alone for each of ride_bones' slots
// (cod3mp: every ridden vehicle, game/ride_bones.h Models(); 4 views + the match's 24 clients; 0 entries: none).
// game/mp/server_step_mp.cpp static_asserts it equals ride_bones::kSlots.
inline constexpr int kMaxSkip = 28;
void FrameStart(uint8_t* base, float back, const uint32_t (&skip_models)[kMaxSkip], uint64_t updates);

// [rexglue-native thread2] 2026-12-01 VEHICLES V4: cod3mp's proof switch cod3mp_debug_vehicle_blend_old (the old
// path: every vehicle as the update left it, and no ride_bones); always false in the campaign.
bool VehicleBlendOld();

// The renderer's draw of a scene node (0x8242E450's hook, cod3mp's 0x82446458, before it runs): the first time this
// frame that the node's model is drawn, its bones are written `back` of the way from the last update's pose to the one
// before, so this draw and every later one of the frame (shadows, other passes, the other split-screen views) copy the
// same pose. Game thread only (checked).
void AtDraw(uint8_t* base, uint32_t node);

// [rexglue-native thread2 vmalign] 2026-12-07 the models blended at the frame's start so far
// (cod3_blend_pose_at_frame_start), for cod3_debug_draw_moment.
uint64_t EarlyBlends();

// Before any of the frame's game code (the campaign's PutBackDrawn; cod3mp: the frame's first system call): each bone
// written back to the update's, only where the buffer still holds what was written (a writer in between keeps its
// own). Game thread.
void Restore(uint8_t* base);

// A clock change: the snapshots go (a blend still in the buffer is still put back by Restore).
void Forget();

// [rexglue-native thread2 helper] 2026-12-01 ridetest: cod3_debug_vehicle_counters' pose_blend part (game/ride_test.cpp).
// Totals since the program started, counted at AtDraw's first draw of a model in a frame when the model's entity is
// a vehicle, whatever cod3_debug_pose_blend is. One for the whole screen: the blend is per frame, not per view.
// Counting only; any thread (relaxed atomics).
struct VehicleTotals {
  uint64_t drawn = 0;     // vehicle models drawn (first draw of the frame)
  uint64_t blended = 0;   // drawn between the last two updates
  uint64_t ridden = 0;    // left to ride_bones (FrameStart's skip models: ridden vehicles)
  uint64_t old_path = 0;  // left as the update left them (cod3mp's old path / proof switch)
  uint64_t changed = 0;   // a writer after the update: left as it is
  uint64_t verified = 0;  // cod3_blend_pose_bones 2 (verify only)
};
VehicleTotals Vehicles();

}  // namespace cod3::pose_blend
