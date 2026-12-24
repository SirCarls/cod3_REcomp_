// cod3mp: [rexglue-native thread2] 2026-12-01 src4: a map change closes every local player's in-match menus first.
//
// The game's own bug, reached from our console and test recipes (helpers/4pmenu/CRASH.md): SV_Map_f 0x825368B8
// ("map", "spmap", "devmap") frees the old match's players before it loads the new level. With a live session it
// calls 0x823FB170, which for every occupied player slot frees the server client and the entity's client
// (0x8257A620 stores ent+0x208 = 0). Its first loading-screen draw (SV_SpawnServer -> CL_MapLoading ->
// SCR_UpdateScreen) still updates the active client's in-match menu system, and so its open page. The class page's
// Update (WeaponSelectMenu__vfunc_23 0x82396358) reads that player's ent->client->team: with the class page open at a
// map change, the program dies on a read of guest address 4. The console's own flows never get there because their
// scripts close the pages first (CallbackRoundOver 0x82213440), and the "leave the match" path 0x825349E8 closes all
// four in-match systems itself before it frees the players. SV_Map_f is the one path that lacks that step.
//
// So SV_Map_f does here what 0x825349E8 does, at its start (before anything is freed, and before any of its loading
// screen draws), then runs unchanged:
// - each local player's in-match menu system (FEManager 0x82C6B1FC + 0xD0 + 4 * player) gets its vtable +0x1C with
//   r4 = -1, the exact call of 0x825349E8 (generated cod3mp_recomp.33.cpp:32338-32355: r25 = 0x82C6B1FC, r31 from
//   r25 + 208 up to r25 + 224, `li r4,-1`, `lwz r11,28(r11)`, bctrl). That slot is FEMenuSystem__vfunc_7 0x824D6270
//   (InGameMenuSystem's vtable 0x8207146C +0x1C, read from the executable; cod3mp_recomp.81.cpp:28078): GoTo(r4, -1)
//   = FEMenuSystem__vfunc_8 0x8250A148 (cod3mp_recomp.83.cpp:28796), which calls the open page's close (+0x74) and
//   sets the system's open page (+28) to -1, so nothing updates or draws a page over the loading screen. The class
//   page's close (0x82396548 -> 0x824DD3A8) only clears the pad's button bits; it never reads the client.
//   0x825349E8 calls all four systems without a test of their page; so does this.
// - each local player's message box (DialogMenuSystem, FEManager + 0xC0 + 4 * player) that has a page open gets its
//   vtable +0x1C with r4 = -1, as the session's map start does before it loads a map (0x82395498, called first by
//   0x823FD238; cod3mp_recomp.55.cpp:19234-19244, `lwzx r3` from r30 + 192, `lwz r11,28(r11)`, bctrl). That slot is
//   DialogMenuSystem__vfunc_7 0x8250ABF8 (vtable 0x82071614 +0x1C; cod3mp_recomp.37.cpp:27580): the box's GoTo(-1).
//   A box left up across the load would keep its old buttons' callbacks (QUIT, leave the session) over a new match.
//   0x82395498 does this for its page's client only; here it is every local player whose box is open.
// What is not copied: 0x82395498's in-match call uses vtable +0x18 (FEMenuSystem__vfunc_6 0x824DD080,
// cod3mp_recomp.65.cpp:30043), which goes BACK to the page's parent (the team page under the class page) instead of
// closing; and it clears the pause flag of the active client only (0x82C73024 + *0x82BCBE9C). 0x825349E8, the model
// for a path that frees the players, uses +0x1C and leaves the pause flags alone, so this does too.
// After the load the game opens each player's spawn page itself (StartRound / SpawnLocalSpectator), so a closed
// system is a state the game already handles. Every local player: split screen 1 to 4 players alike.
// Calls go through cod3::guest::Call with VirtualSlot, as button_prompts.cpp and menu_video.cpp call a page's or a
// system's virtual function (the call runs on its own register file; SV_Map_f takes no register arguments).

#include <cstdint>
#include <string>

#include <rex/hook.h>
#include <rex/logging.h>

#include "game/guest.h"
#include "game/ngl_side.h"  // [rexglue-native thread2] 2026-12-01 stuck0fix: OnLevelExit (AUDIT32 S1)

REX_EXTERN(__imp__SV_Map_f);  // 0x825368B8, the "map" / "spmap" / "devmap" command

// [rexglue-native thread2 mp-nosession] 2026-12-01 map_session_mp.cpp: a map command with no lobby session gets one,
// made with the lobby session start's own steps (0x823FB048: settings object, 0x823DBE70, 0x823FAD70, 0x823DBBB8)
// minus its 0x823F4078(1), the separate call that writes the seven mp_* match rules from the lobby's block
// (0x823FB0A8, before the network step): the console user's own rules stay, with no save and restore.
namespace cod3::mp {
bool EnsureMapSession(PPCContext& ctx, uint8_t* base);  // false: the command is held back (proof 4)
}

namespace {

namespace g = cod3::guest;

constexpr uint32_t kInMatchSystems = 0x82C6B2CC;     // FEManager 0x82C6B1FC + 0xD0 + 4 * local player
constexpr uint32_t kMessageBoxSystems = 0x82C6B2BC;  // FEManager + 0xC0 + 4 * local player (DialogMenuSystem)
constexpr uint32_t kInMatchSystemVtable = 0x8207146C;    // InGameMenuSystem
constexpr uint32_t kMessageBoxSystemVtable = 0x82071614;  // DialogMenuSystem
constexpr uint32_t kSystemOpenPage = 28;             // a menu system's open page id, -1 when none
constexpr uint32_t kSystemCloseSlot = 0x1C;          // vtable +0x1C: GoTo(r4, -1); r4 = -1 closes the system
constexpr uint64_t kNoPage = ~uint64_t{0};           // r4 = -1, as `li r4,-1` sets it
constexpr int kLocalPlayers = 4;

bool Valid(uint32_t p) { return p >= 0x10000 && (p & 3) == 0; }

// Closes one menu system with its own vtable +0x1C (r3 = the system, r4 = -1). False when the pointer or its vtable
// isn't the expected class (not built yet): then nothing is called.
bool CloseSystem(PPCContext& ctx, uint8_t* base, uint32_t system, uint32_t vtable) {
  if (!Valid(system) || g::ReadU32(base, system) != vtable) return false;
  g::Call call(ctx, base);
  call.Invoke(g::VirtualSlot(base, system, kSystemCloseSlot), {system, kNoPage});
  return true;
}

void CloseLocalPlayersMenus(PPCContext& ctx, uint8_t* base) {
  std::string closed;
  for (int player = 0; player < kLocalPlayers; ++player) {
    const uint32_t system = g::ReadU32(base, kInMatchSystems + 4 * player);
    const int32_t page = Valid(system) ? g::ReadS32(base, system + kSystemOpenPage) : -1;
    if (!CloseSystem(ctx, base, system, kInMatchSystemVtable)) {
      if (system != 0) closed += " player " + std::to_string(player + 1) + ": in-match system not built;";
      continue;
    }
    if (page >= 0) closed += " player " + std::to_string(player + 1) + " page " + std::to_string(page) + ";";
  }
  for (int player = 0; player < kLocalPlayers; ++player) {
    const uint32_t system = g::ReadU32(base, kMessageBoxSystems + 4 * player);
    const int32_t page = Valid(system) ? g::ReadS32(base, system + kSystemOpenPage) : -1;
    if (page < 0) continue;  // no box up: nothing to close (0x82395498 closes its one box either way)
    if (CloseSystem(ctx, base, system, kMessageBoxSystemVtable)) {
      closed += " player " + std::to_string(player + 1) + " message box page " + std::to_string(page) + ";";
    }
  }
  REXLOG_INFO("cod3mp: map change: closed the local players' menus before the old match's players are freed:{}",
              closed.empty() ? std::string(" none was open") : closed);
}

}  // namespace

REX_HOOK_RAW(SV_Map_f) {
  // [rexglue-native thread2 mp-nosession] 2026-12-01: the lobby's session first, when the match would have none
  // (before anything of the old match is freed; SV_Map_f keeps holder+0x40 as it is set here). Proof 4 only: held
  // back while the front end opens the split-screen page; the same command is queued again then.
  if (!cod3::mp::EnsureMapSession(ctx, base)) return;
  CloseLocalPlayersMenus(ctx, base);
  // [rexglue-native thread2] 2026-12-01 stuck0fix (AUDIT32 S1): SV_Map_f frees the old match's players (0x823FB170)
  // before its SV_SpawnServer: the native worker is done with the old level first (game/ngl_side.h OnLevelExit; the
  // SV_SpawnServer that follows finds no frame since, and forgets nothing twice)
  cod3::ngl_side::OnLevelExit("map change");
  __imp__SV_Map_f(ctx, base);
}

// [rexglue-native thread2] 2026-12-01 stuck0fix (AUDIT32 S1): leaving the match (0x825349E8: closes the four in-match
// systems, frees the players with 0x823FB170 and ends the match; a split-screen player's or the host's leave): the
// level-exit fence first, then the game's own leave, unchanged.
REX_EXTERN(__imp__sub_825349E8);
REX_HOOK_RAW(sub_825349E8) {
  cod3::ngl_side::OnLevelExit("match leave");
  __imp__sub_825349E8(ctx, base);
}
