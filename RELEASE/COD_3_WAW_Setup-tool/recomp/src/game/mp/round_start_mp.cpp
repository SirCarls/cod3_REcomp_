// cod3mp: [mp-teamdeath] 2026-12-22 a match's first round starts once this PC's players are in the session.
//
// Found next to the cause in refill_alive_mp.cpp: another way for a match to start without its team page. Nobody gets
// into play here; the match says that the connection is lost and goes back to the menu by itself after 5 s.
//
// Root cause, from the game's own code (dev/waw-decomp/cod3/mp):
//  - A new session gives each of this PC's players a place in about four steps: the session gets ready, then a request
//    (message 0x1E), its answer (0x1F), and the place is taken (0x20). While a level loads, a helper thread of SV_Map_f
//    does one step every 200 ms (0x824074C0); after the load each server frame does one.
//  - Each game mode's script thread StartGame starts the first round: at once in Battle, after 0.5 s in the others.
//    Then the refill 0x82407538 makes the players. It reads every local player's place without checking it, and when
//    none has one it takes the session for lost (0x82202568 starts the script thread QuitGameWithMessage).
//  - So the game counts on a level load of about a second or more, which a disc always gave it, and checks nothing.
//    On a PC a level can be up in 0.3 s, and then the round starts before anyone is in.
//
// The fix: StartGame first waits for what the round needs, with the scripts' own wait, whatever the map, the mode, the
// frame rate and the way the match was started. It goes on when every local player has a place, or when the session
// can't give one any more; then the game's own message is the right end.
//
// The whole account: dev/agents/mp-teamdeath/ROOT-CAUSE.md, "The other way to lose the team page".
// Regression test: cod3_test_late_session (test_late_session_mp.cpp), run by dev/tools/mpgate/team_gate.py.

#include <cstdint>

#include <rex/hook.h>
#include <rex/logging.h>

#include "game/mp/local_players_in_session.h"

REX_EXTERN(__imp__sub_821DFEE0);  // the scripts' wait(f1 seconds)

// StartGame of each game mode, the script thread that starts the first round. None takes an argument.
REX_EXTERN(__imp__sub_82215EA8);  // Battle (dm)
REX_EXTERN(__imp__sub_822164B8);  // Team Battle (tdm)
REX_EXTERN(__imp__sub_82216580);  // War (war)
REX_EXTERN(__imp__sub_82215AD8);  // Capture the Flag (ctf)
REX_EXTERN(__imp__sub_82215F68);  // Headquarters (hq)
REX_EXTERN(__imp__sub_82216170);  // Single Flag (scf)

namespace {

using cod3::mp::LocalPlayersInSession;

void LogRoundStart(uint8_t* base, const char* mode, const char* what) {
  REXLOG_INFO("cod3mp: round start ({}): {}: {}", mode, what, LocalPlayersInSession(base).Text());
}

// Runs on StartGame's script thread. Nothing that needs a destructor may live across the wait: a level change ends the
// thread in the middle of it.
void WaitForLocalPlayers(PPCContext& ctx, uint8_t* base, const char* mode) {
  if (LocalPlayersInSession(base).StillJoining()) {
    LogRoundStart(base, mode, "waits for this PC's players to get their places in the session");
    do {
      ctx.f1.f64 = 0.05f;  // the scripts' shortest wait: until the next server frame
      __imp__sub_821DFEE0(ctx, base);
    } while (LocalPlayersInSession(base).StillJoining());
  }
  LogRoundStart(base, mode, "begins");
}

}  // namespace

REX_HOOK_RAW(sub_82215EA8) { WaitForLocalPlayers(ctx, base, "dm"); __imp__sub_82215EA8(ctx, base); }
REX_HOOK_RAW(sub_822164B8) { WaitForLocalPlayers(ctx, base, "tdm"); __imp__sub_822164B8(ctx, base); }
REX_HOOK_RAW(sub_82216580) { WaitForLocalPlayers(ctx, base, "war"); __imp__sub_82216580(ctx, base); }
REX_HOOK_RAW(sub_82215AD8) { WaitForLocalPlayers(ctx, base, "ctf"); __imp__sub_82215AD8(ctx, base); }
REX_HOOK_RAW(sub_82215F68) { WaitForLocalPlayers(ctx, base, "hq"); __imp__sub_82215F68(ctx, base); }
REX_HOOK_RAW(sub_82216170) { WaitForLocalPlayers(ctx, base, "scf"); __imp__sub_82216170(ctx, base); }
