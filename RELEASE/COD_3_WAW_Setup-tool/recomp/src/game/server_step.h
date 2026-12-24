// cod3 - [acct2-main] the campaign's game at a fixed rate (cod3_server_hz) and the moving things drawn
// between its updates (server_step.cpp).

#pragma once

#include <cstdint>

namespace cod3::server_step {

// The camera's offset while the player is carried by something the game moves in its updates (a
// vehicle): where the player was a part of an update ago, as the vehicle is drawn. False when the
// player walks (the movement steps smooth that) or nothing is to be smoothed. Game thread only.
bool PlayerViewOffset(uint8_t* base, float out[3]);

// [claude-9b-think] 2026-10-27 UNTESTED (cod3_server_smooth_ride) The camera's offset on a vehicle the player rides,
// in first person: from where the game placed it (cam: at the vehicle's pose of the last update) to the same place on
// the vehicle as it is drawn this frame. 1: out is set; 0: not riding, a camera mode the ride leaves (a turret's, third
// person: cod3_server_smooth_ride_cams) or the setting is off; -1: riding, nothing to move (the movement steps don't
// move a rider: their offset is left out).
// Game thread only, after 0x824505E8.
int RideViewOffset(uint8_t* base, const float cam[3], float out[3]);

// [acct2-ocr] 2026-11-07 (cod3_server_smooth_linked) After SmoothView (movement/hooks_sp.cpp), `moved`: whether it
// moved the camera. In the setting's camera modes, while the player rides no vehicle and SmoothView moved nothing,
// the camera's place is drawn between its places at the last two updates (a player linked to something the game moves
// in its updates, which the movement steps don't move). Game thread only, after CG_CalcViewValues.
void SmoothLinkedCamera(uint8_t* base, bool moved);

// [acct2-cod3-motion] 2026-11-07 (cod3_server_draw_subms) The part of a millisecond (-1 to 1) the game's clock hasn't
// counted this frame: the real time since the clock started, less the game's whole milliseconds; 0 when the setting is
// off. For drawing between fixed steps only (add it to a time on the game's clock); never for game time.
float DrawTimeFraction();

// For the frame's game time (frame_step.cpp): whether the game and its systems run in fixed steps, so that a frame of
// any length can be worth all of its time. Then, in slow motion at a high frame rate, a frame can also be worth 0 ms:
// it is drawn like any frame between two updates. Game thread only.
bool RunsFixedSteps();
void NoteEmptyFrame(bool empty);  // this frame's 0 ms is such a frame, not the pause menu's
int UpdateRate();                 // the fixed steps a second (cod3_server_hz)
uint64_t UpdatesTotal();          // the steps run since the program started

// [claude-9b-think] 2026-10-27 UNTESTED True while the player rides a vehicle and cod3_server_smooth_ride is on.
bool PlayerRides(uint8_t* base);

// [claude-9b-think] 2026-11-02 UNTESTED (cod3_move_hz_sync) The offset (ms, 0 or more) to add to the movement steps'
// ends (rules.h MoveStepEndAfter, on the usercmd clock) so that the game's updates end on step ends: each update then
// sees exactly one more step of cod3_move_hz (more when move_hz is a multiple of cod3_server_hz). 0 when the setting is
// off, the game isn't in fixed updates (cod3_server_hz 0, none run yet), or move_hz isn't a multiple of the update
// rate. Game thread only (the usercmd's Pmove).
int MoveStepPhase(uint8_t* base, int move_hz);

// [thread2 clockalign] 2026-12-07 The moment on the game's clock (ms) this frame's moving things are drawn at: the
// place between the last two updates that Back() draws them at (TickEnd(tick) less Back() of the last update's
// length; with cod3_draw_steady_delay or cod3_native_present_plan, whatever instant Back() then takes). False when
// nothing is drawn between updates (cod3_server_hz 0, cod3_server_smooth off, the level's time standing still; in
// cod3mp, a machine not hosting). One for the whole screen (one update grid for 1-4 players). Game thread only. Read by
// anim_clock.cpp so the world scene's time (sway, water, sky, the glow's pulse) is drawn at the same moment.
bool DrawInstantMs(double* ms);

// [rexglue-native thread2 clocksweep] 2026-12-08 CLOCKALIGN 4: while a fixed update's SV_Frame runs, the moment on
// the same clock as DrawInstantMs that the update ends at (TickEnd of its tick; a long frame's one update: its due
// tick's); false outside one (the client game, the draw, cod3_server_hz 0). Game thread only. Read by anim_clock.cpp
// so game code that places things on the world's moving surfaces in an update uses that update's moment.
bool UpdateEndMs(double* ms);

// [rexglue-native thread2 clocksweep b3] 2026-12-08 (game/tracer_native.cpp; helpers/clocksweep/b3/B3.md). Game thread
// only, read only:
// - DrawLagMs: Δ (ms), how far this frame's drawn moment (DrawInstantMs) is behind the game clock, which cg.time
//   follows: the lag script movers are re-clocked by (cod3_draw_movers_at_instant). False (Δ 0) when nothing is drawn
//   between updates or the lag is outside (0, 100).
// - InClientFrame: inside CG_DrawActiveFrame (B1's scope: CG_CalcMuzzlePoint's tags on the drawn body).
// - TagReadsAtUpdate: this client frame's tag reads left at the update while their body is drawn elsewhere (dm4's
//   at_update): unchanged across a bullet's visuals means its muzzle is the drawn one.
// - FrameNumber: the frame's number as the dm1 and dm4 lines give it.
bool DrawLagMs(double* lag_ms);
bool InClientFrame();
uint32_t TagReadsAtUpdate();
uint64_t FrameNumber();

// [mouse8k qte] 2026-12-07 The client msec (0x829C41E4) of the last frame's usercmds together: the game's own value
// when the frame made one usercmd; with cod3_server_cmd_split's usercmds between updates (each its piece of the
// frame), their pieces added back, so a reader of the frame's time (game/qte_actions.cpp's frame rate meters) sees
// what the game's one usercmd a frame would leave. Game thread only.
int ClientFrameMsec(uint8_t* base);

}  // namespace cod3::server_step
