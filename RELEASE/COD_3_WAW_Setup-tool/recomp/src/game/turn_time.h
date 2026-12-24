// cod3 - [acct2-main] 2026-11-28 the view's turn by the frame's real time (owner 14:26 "you should be able to run any
// of these at any framerate without problems"; FRAMERATE-AUDIT-2026-11-28 item 5, C4).
//
// The game turns the view by whole milliseconds, read in the translated code (2026-11-28):
//  - the right stick in CL_MouseMove (campaign 0x8250FF48, cod3mp 0x8252B578): its rate (the response curve, the
//    sensitivity rows) x the client frame's msec (campaign 0x829C41E4, cod3mp 0x82B40CBC) x 0.001, its per-frame
//    limit by the same factor, then added to the view angles;
//  - the turn keys (+left, +right, +lookup, +lookdown) in CL_AdjustAngles (campaign 0x8250B460, cod3mp 0x82525698):
//    cl_yawspeed / cl_pitchspeed x the server frame's msec (campaign 0x829C3F08 + 160, cod3mp 0x82C2EBE8) x 0.001.
// A frame of 2.6 ms counts 2 or 3 ms, so above 60 fps the turn jolts from frame to frame (a third at 330 fps:
// Falaise's seat, rn92b's t114; a seventh at 144). Their hooks (game/aim_sensitivity.cpp for the stick,
// game/mouse_look.cpp for the keys) scale the game's own change of the view angles by this frame's real time over
// those milliseconds. The real time is the milliseconds plus the change in the part of a millisecond the game's
// clock hasn't counted, kept within one millisecond either way, so over any stretch the turn adds up to the game's
// own within one millisecond's worth. cod3_server_client_subms_dt switches it (campaign: game/server_step.cpp;
// multiplayer: game/mp/server_step_mp.cpp, the same name); off, or with no frame time known, the scale is 1 (the
// game's own turn).

#pragma once

namespace cod3 {

struct TurnTime {
  double scale = 1.0;     // what the game's turn is multiplied by (1: as the game)
  double real_ms = 0.0;   // the frame's real time (its msec plus the change in the uncounted part); 0: not known
  int msec = 0;           // the whole milliseconds the game turns by
};

// Guest main thread, from the CL_AdjustAngles hook: this frame's.
TurnTime ClientTurnTime();

}  // namespace cod3
