// cod3 - [rexglue-native thread2 turretaim] 2026-12-07: the mounted gun the player works drawn at the frame's own aim
// (cod3_server_smooth_turret), and a test switch that mounts the nearest gun (cod3_test_use_turret). Campaign only:
// cod3mp runs no fixed updates, so its gun is aimed in every frame already. server_step.cpp calls it.
//
// Why (helpers/turretaim/TURRETAIM.md): the game aims a mounted gun only in its updates (turret_clientaim 0x82559C50,
// G_RunFrame -> ClientEndFrame -> 0x8256CA88 -> 0x8256BE58), and its camera (0x82447D48 mode 13, 0x824457F0) takes
// its place and angles from the gun's tag_gunner_barrel (else tag_player) as those updates left the bones, so above
// 60 fps the view turned in 60 Hz steps (owner: "the mouse moving the mounted MG's seems like it's 60fps").
//
// What: after each update, the gun's aim (entity +0xA0 pitch, +0xA4 yaw, relative to its base +0x160) and its bones.
// Before the frame's camera, the aim the game's own rule gives for this frame: the newest view angles (client +0xAC,
// this frame's usercmd), less the base, held to the gun's arcs (turret info +0x2C..+0x38), moved from the update's aim
// by at most the game's rate (0x826A2508, 300 degrees a second) times the time since that update. The gun's bones are
// turned to that aim about its aim tags (tag_aim, tag_aim_animated: pitch and yaw; tag_aim_animatedY: yaw;
// tag_aim_animatedP: pitch; as 0x8244B2B0 sets them), so the camera, which reads the tag from those bones, and the
// drawn gun follow the mouse in every frame. Before any game code the update's bones go back (PutBackDrawn), so the
// game's own aim, its sounds and its arcs never see a drawn value: nothing the game keeps is written.
// The bones each aim tag turns are learned from the updates: a bone that keeps its place relative to one aim tag while
// the gun turns belongs to it (the innermost one). Each turned update also checks the rule against the game: the
// bones the game posed for the new aim, predicted from the update before by the same turn; until it holds (and while
// it doesn't), nothing is drawn differently (the camera stays as the update left it, the old behavior).
#pragma once

#include <cstdint>

#include "game/guest.h"  // PPCContext

namespace cod3::turret_aim {

// The end of each game update (0x8253F438's hook, after the game's code): the gun the player works and its aim and
// bones as the update left them; the test mount. player: the player's entity (0: none). first_person: the camera
// was the player's own (mode 0) in the last frame (the test mount waits for it). updates: the clock's update count.
// Game thread.
void AfterUpdate(PPCContext& ctx, uint8_t* base, uint32_t player, bool first_person, uint64_t updates);

// Before the frame's camera (CG_DrawActiveFrame's entry): the gun posed at this frame's aim. seconds: the time since
// the last update at this frame (0 right after it). Returns the gun's model while it is drawn here (pose_blend leaves
// that model alone), else 0. Game thread.
uint32_t Pose(uint8_t* base, uint32_t player, float seconds, uint64_t updates);

// Before any of the frame's game code (PutBackDrawn): the update's bones back, each only where the buffer still holds
// what Pose wrote. Game thread.
void Restore(uint8_t* base);

// A clock change: everything learned and kept goes.
void Forget();

// [rexglue-native thread2 clocksweep v4] 2026-12-08 TURRETAIM V4 (cod3_draw_gunner_gun_at_frame; helpers/clocksweep/v4/
// V4.md): the machine gun of a vehicle's gunner seat the player mans, drawn at the frame's view. The game aims it once an
// update (0x8255BF00: the player's view in the hull's axes, held to the vehicle's arcs, no turn rate) and poses its two
// tags from that aim (0x8254F4E8), so above 60 fps the gun turned in 60 Hz steps while the seat's camera follows the
// view every frame. Campaign only: cod3mp's server runs once a frame, its gun is aimed every frame already.
//
// After each update (0x8253F438's hook): the ridden vehicle's bones and its gunner aim. vehicle: the vehicle the player
// rides (0: none). Game thread.
void GunnerAfterUpdate(PPCContext& ctx, uint8_t* base, uint32_t player, uint32_t vehicle, uint64_t updates);
// Before ride_bones' blend of the frame (CG_DrawActiveFrame's entry): the last pose put back, and whether the records are
// still the update's. Game thread.
void GunnerBeforeBlend(uint8_t* base);
// The switch is on, `vehicle` is the one GunnerAfterUpdate keeps and the player mans its gun now: server_step.cpp
// gathers GunnerPose's inputs only then. Game thread.
bool GunnerWanted(uint8_t* base, uint32_t player, uint32_t vehicle);
// After ride_bones' blend, before the frame's camera: when the player is the gunner, the gun's two tags and the bones on
// them posed at the aim 0x8255BF00's rule gives for `view` (the angles this frame's camera takes) and `hull` (the
// vehicle's angles as this frame draws it), on the mount as ride_bones draws it (`mount_back`: Back() when ride_bones
// blended the vehicle this frame, else 0). updates: the clock's update count. Game thread.
void GunnerPose(uint8_t* base, uint32_t player, uint32_t vehicle, const float view[3], const float hull[3],
                float mount_back, uint64_t updates);
// Before any of the frame's game code, and before ride_bones::Restore (this pose sits on its blend): the bytes before
// back, each only where the buffer still holds what GunnerPose wrote. Game thread.
void GunnerRestore(uint8_t* base);
// A clock change: everything learned and kept goes.
void GunnerForget();

}  // namespace cod3::turret_aim
