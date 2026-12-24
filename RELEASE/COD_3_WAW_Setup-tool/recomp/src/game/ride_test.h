// cod3 and cod3mp - [rexglue-native thread2 helper] 2026-12-01 ridetest (tests only, off by default): a deterministic
// vehicle ride for the vehicle proofs (VEHICLES.md V3/V4/V5, the native thread's BL-4), and one counter line for them.
//
// cod3_test_ride="<player>:<vehicle class|nearest>[:<seat>][;<player>:...]" (player 1-4; class: a part of the vehicle
// class name, case ignored, e.g. "jeep", "mp_shermanTank"; "current": the vehicle the level itself seats the player
// in, taken as it is, no use made; seat: driver (default), gunner or passenger, cod3mp only; "beside": the player is
// only put at the driver's use point, for tests that press Use themselves): once that local
// player has spawned (ride_test.cpp, SpawnedNow) and cod3_test_ride_after_s more seconds went by, the player is
// put at the vehicle's use point through the game's own teleport (the setviewpos command's core) and the game's own
// use export is called for the player on the vehicle, as the player's Use button reaches it: the vehicle's use handler
// then seats the player (campaign 0x82561110 -> 0x8255FDB8; cod3mp 0x82579CB8 -> the host's seat request ->
// 0x82585540), the counterparts of the exit path the vehicle fixes use (0x8255FC50 -> 0x8255A820; 0x8257E118). The
// ride state is never written by us. The log says "ride start p<N> veh <entity number>" once the game has the player
// riding that vehicle, and "ride end p<N> veh <num>" when it no longer does. No "ride start" line: the run is VOID.
//
// cod3_test_ride_pad="<seconds after ride start>:<what>[:<hold>]|..." ('|' or ',' between steps; what as in
// cod3_test_input; an entry may start with "pN:" for one player only): pressed on the rider's own scripted pad (pad
// N for player N) relative to that player's ride start, through ScriptedInputDriver::PressNow
// (test_input.h). The ride test calls it; test_input.cpp must not name this file, as the other games build that one
// without it.
//
// cod3_debug_vehicle_counters=N (debug, 0 = off): every N seconds one line per local player with what VEHICLES V4
// measures: its vehicle, its ride_bones view's counts and pose_blend's vehicle counts (one for the whole screen).
// Log only.
#pragma once

#include <cstdint>
#include <string>

namespace cod3::ride_test {

// Once a drawn frame, on the game's main thread (render_resolution.cpp's BeginNextFrame hook, both programs): the
// spawn watch, the queued rides, the ride start/end lines, the pad script and the counter line. Reads only; the guest
// calls go through Engine::QueueGuestTask.
void EachFrame(uint8_t* base);

// Starts a ride for local player `player` (0-3) now (the spawn wait is the caller's): `target` as in cod3_test_ride
// ("nearest", a class part, optionally ":seat"). cod3mp's cod3_test_after_spawn step "K:s:ride:pN:<target>" calls it.
// False: not understood (logged).
bool Start(int player, const std::string& target);

}  // namespace cod3::ride_test
