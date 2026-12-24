// cod3mp: [mp-teamdeath] 2026-12-21 a peer whose player was freed is no longer marked alive, so the next level start
// makes it a new player (spectator, team page, class page) and never one who is already in play.
//
// Owner 2026-12-21: "the multiplayer startup still results in the player dying right after or before selecting a team.
// Cannot be a band-aid fix. This has popped up multiple times." (also 12-08 and 12-15), and "these fixes cannot be
// map-specific. This needs to be fixed at the root."
//
// Root cause, from the game's own code (dev/waw-decomp/cod3/mp):
//  - The session keeps 24 peer slots (session +0x1010, 0x310 bytes each), built once for the whole program
//    (0x82405D50). A slot has an "alive" mark (+0x45) and the place the player spawned (+0x1F0). The spawn and revive
//    messages set both (0x823F9A78, 0x823F97F8); the killed message clears the mark (0x823FBF78).
//  - Each level start, the refill 0x82407538 makes a new player for every slot that has none. A slot marked alive
//    joins with type 3, "already playing": Join 0x82215188 sets the session state to playing, spawns the player with
//    full health and opens no team or class page. A slot not marked alive joins with type 0 and gets the game's
//    usual order: spectator, spawn page, team page, class page.
//  - When the level is changed in a running session (the console's map, spmap and map_restart, which every test
//    with a second level start uses), 0x823F9CF0 frees the slot's player and 0x823F82F0 wipes the saved place, but
//    neither clears the mark. The game clears it itself only when a single peer leaves (0x823FA448, right after its
//    own call of 0x823F9CF0). The two callers that free every player do not: 0x823FB170 (every map start and map
//    change) and 0x823FA9B8 (the session's end).
//  - So whoever was alive at the change started the next level in play with nothing chosen, on every map, at the spot
//    where the map has its spectator camera. Where that is in the air (Eder Dam: over the gap in the bridge) the
//    player fell to its death at once, before anything could be chosen.
//
// The fix is at the cause and knows no map: the mark is cleared where the player is freed, for every caller, exactly
// as the game does for a single leaving peer. The mark is the only thing that lets Join skip the team choice, so the
// next level start sees a peer without a live player and takes the type 0 order.
// A slot whose player was never on this machine is left alone (0x823F9CF0 does nothing for it either): its mark and
// place came from the peers' messages and are what Join's type 3 is for, showing a player who is already alive.
//
// Two patches that stood in this file are gone with it. Both treated what the stale mark led to: 12-01 closed the
// class and spawn pages left open over the early player; 12-08 ran the game's LocalPlayerRespawn (0x821EC4D0) to get
// it the team page. That opened the page over a live player, and choosing a team then ran the game's own
// TeamChangeKillPlayer (0x8239FB10 -> 0x823EA4E0 -> the gametype's 0x82202070), which kills a player who changes team
// while in play: the death after the choice (Merville).
//
// The whole account, with the evidence and what is not covered: dev/agents/mp-teamdeath/ROOT-CAUSE.md.
// Regression test: cod3_test_team_gate (test_team_gate_mp.h), run by dev/tools/mpgate/team_gate.py.

#include <cstdint>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

#include "game/guest.h"

REXCVAR_DECLARE(bool, cod3_debug_reload_trace);  // test_autojoin_mp.cpp

REX_EXTERN(__imp__sub_823F9CF0);  // FreePeerPlayer(r3 the session, r4 -> the peer's slot, r5 1 when the peer stays)
REX_EXTERN(__imp__sub_82215188);  // CallbackPlayerJoin(r3 -> the entity's handle, r4 type, r5 class choice)

namespace {

namespace g = cod3::guest;

constexpr uint32_t kJoinPlaying = 3;  // Join's type for a player who is already in play

// One of the session's 24 peer slots, as the game lays it out.
class PeerSlot {
 public:
  PeerSlot(uint8_t* base, uint32_t session, uint32_t address) : base_(base), session_(session), address_(address) {}

  // The slot's player on this host: 0x823F9CF0 frees it, and does nothing when there is none (-1).
  bool HasPlayer() const { return g::ReadS32(base_, address_ + kServerClient) >= 0; }
  bool MarkedAlive() const { return g::ReadU8(base_, address_ + kAliveMark) != 0; }
  void ClearAliveMark() const { g::WriteU8(base_, address_ + kAliveMark, 0); }
  int Number() const { return int((address_ - session_ - kFirstSlot) / kSlotSize); }

 private:
  static constexpr uint32_t kFirstSlot = 0x1010;    // session + this: slot 0
  static constexpr uint32_t kSlotSize = 0x310;
  static constexpr uint32_t kServerClient = 0x08;   // the player's client number on this host, -1 for none
  static constexpr uint32_t kAliveMark = 0x45;      // 1 while the peer's player is alive in the level

  uint8_t* const base_;
  const uint32_t session_;
  const uint32_t address_;
};

}  // namespace

REX_HOOK_RAW(sub_823F9CF0) {
  const PeerSlot slot(base, ctx.r3.u32, ctx.r4.u32);
  const bool frees_a_player = slot.HasPlayer();
  const bool was_marked_alive = slot.MarkedAlive();
  __imp__sub_823F9CF0(ctx, base);
  if (!frees_a_player) return;
  slot.ClearAliveMark();
  if (was_marked_alive)
    REXLOG_INFO("cod3mp: match end: peer slot {}'s player was freed while marked alive; the mark is cleared, so the "
                "next match start asks this player for a team like any new player", slot.Number());
}

// Only writes to the log; the join itself is the game's. A join as "already playing" is always written down, because
// it skips the team choice: right for another machine's player who is alive in the running match, a bug for a player
// on this machine. cod3_debug_reload_trace writes down every join.
REX_HOOK_RAW(sub_82215188) {
  const uint32_t handle = g::ReadU32(base, ctx.r3.u32);
  const uint32_t type = ctx.r4.u32;
  if (type == kJoinPlaying)
    REXLOG_INFO("cod3mp: a player (entity handle {:08X}) is carried alive into play (join type 3), without a team or "
                "class page", handle);
  if (REXCVAR_GET(cod3_debug_reload_trace))
    REXLOG_INFO("cod3mp: reload trace: CallbackPlayerJoin(handle {:08X}, type {}, choice {})", handle, type,
                int16_t(ctx.r5.u32 & 0xFFFF));
  __imp__sub_82215188(ctx, base);
}
