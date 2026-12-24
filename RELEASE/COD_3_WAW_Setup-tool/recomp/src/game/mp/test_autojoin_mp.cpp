// cod3mp: [claude-9b] 2026-10-27 automated tests join a team and pick a class (owner 2026-10-27 04:50: "your
// mp tests aren't actually spawning in. They are getting stuck on the in-game menu, also there needs to be
// splitscreen"). No console command does it in this game: `mr <menu> <response>` reaches the server
// (Cmd_Mr_f 0x82562C00) and sends a "menuresponse" notify nothing waits on; the team and class pages are
// the client's own in-match pages, which call the game directly (dev/agents/claude-9b-think/FINDINGS-MPTEST.md).
// So with cod3_test_autojoin set, each local player's team page (InGameSwitchSides, page 10) and class page
// (WeaponSelectMenu, page 1) are answered with the page's own accept function, as a player pressing A on
// the chosen item would: the team (and the page closed), then the class (the player spawns). Off (empty)
// by default: tests only. Both pages also work for split-screen players 2 to 4.
// [claude-9b] 2026-10-27 cod3_debug_menu_pages: one log line whenever the front end's page, a message box or a
// player's in-match page changes, by its class name, so a scripted run (split screen: main menu, DOWN DOWN A,
// Splitscreen1st, CreateLocalSessionMenu) can be checked from the log (FINDINGS-MPTEST.md part C).
// [rexglue-native thread2] 2026-12-01 autojoin-fe: and the front end, the session check and the steps after the spawn,
// each waiting for the game's own state instead of a time from the start (the block before cod3::mp_test below).

#include <array>  // [rexglue-native thread2] 2026-12-01 tr2: the menu route log's per-player clocks
#include <atomic>
#include <chrono>
#include <algorithm>
#include <cmath>    // autojoin-fe: std::isfinite
#include <cstdint>
#include <cstdlib>  // autojoin-fe: strtol, strtod
#include <string>
#include <vector>   // autojoin-fe

#ifdef _WIN32  // [rexglue-native thread2 autojoin] 2026-12-07: TerminateProcess for EndRun (as cod3mp_app.cpp EndProcess)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

#include "game/engine.h"  // autojoin-fe: QueueGuestTask
#include "game/guest.h"
#include "game/mp/test_autojoin_mp.h"
#include "game/mp/test_team_gate_mp.h"  // [mp-teamspawn] 2026-12-15
#include "game/ride_test.h"  // [rexglue-native thread2 helper] 2026-12-01 ridetest: the "ride" step
#include "test_input.h"     // autojoin-fe: ScriptedInputDriver::PressNow
#include "ui/game_console.h"  // autojoin-fe: Submit, as cod3_autoexec

REXCVAR_DEFINE_STRING(cod3_test_autojoin, "", "cod3",
                      "Tests only: each local player joins a team when the team page opens and picks a class "
                      "when the class page opens: allies, axis, or auto (players 1 and 3 allies, 2 and 4 "
                      "axis); empty: off")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_INT32(cod3_test_autojoin_kit, 0, "cod3",
                     "Tests only: the class cod3_test_autojoin picks, 0 to 6 in the class page's order "
                     "(0: rifleman)")
    .range(0, 6)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

// [rexglue-native thread2] 2026-12-01 tr2: and the spawn page (helpers/4pmenu/PAGE11.md): with this on, each local
// player's spawn prompt (SpectateMenu, page 11, "Press A to spawn") is answered with the page's own accept
// (SpectateMenu__vfunc_36, vtable +0x90, the slot the A button reaches, as on the team and class pages) after the same
// settle time. On paper (the generated cod3mp code, 0x82394E80): in the page's states 1, 3 and 5 (page +0x4C) and with
// the function at [0x82BCBF64] +3360 set, it calls the page's slot 7, then that function with the word at +484 of
// the page's local client's entity (page +0x54, through the entity table 0x82BCC7FC), then [page +8]'s slot 6 with -1
// (neither named yet); in any other state it does nothing, so the page is answered only in those states and the log
// says why it waits. That it spawns the player is the reading of the prompt ("MPSCRIPT_PRESS_X_TO_SPAWN") and of the
// call's argument, not proven: the log line after the call says the team, and a run shows whether the player spawned.
// [rexglue-native thread2] 2026-12-01 src3 (test only): how long a page has been open and drawing before autojoin
// answers it (was a fixed 500 ms), so a run's screenshots show each menu.
REXCVAR_DEFINE_INT32(cod3_test_autojoin_settle_ms, 1000, "cod3",
                     "Tests only: with cod3_test_autojoin, a team, class or spawn page is answered once it has been "
                     "open and drawing this many milliseconds")
    .range(0, 10000)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native thread2] 2026-11-30 src6 (test only): the class page's settle time per split-screen player, so a 4P
// run can leave players 2-4 on the class page (and screenshot it) while player 1 picks a class. One per player, as
// the project's per-player settings are (_p2.._p4; player 1 uses cod3_test_autojoin_settle_ms). Only the class page:
// a long wait on the team page would keep the class page from ever opening. -1 (the default): the shared value.
REXCVAR_DEFINE_INT32(cod3_test_autojoin_class_settle_ms_p2, -1, "cod3",
                     "Tests only: with cod3_test_autojoin, player 2's class page is answered once it has been open "
                     "and drawing this many milliseconds; -1: cod3_test_autojoin_settle_ms")
    .range(-1, 900000)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_INT32(cod3_test_autojoin_class_settle_ms_p3, -1, "cod3",
                     "Tests only: with cod3_test_autojoin, player 3's class page is answered once it has been open "
                     "and drawing this many milliseconds; -1: cod3_test_autojoin_settle_ms")
    .range(-1, 900000)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_INT32(cod3_test_autojoin_class_settle_ms_p4, -1, "cod3",
                     "Tests only: with cod3_test_autojoin, player 4's class page is answered once it has been open "
                     "and drawing this many milliseconds; -1: cod3_test_autojoin_settle_ms")
    .range(-1, 900000)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_test_autojoin_spawn, false, "cod3",
                    "Tests only: with cod3_test_autojoin, each local player also answers the spawn prompt (page 11) "
                    "as pressing A would; off by default")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native thread2 helper teamsel] 2026-12-08 (tests only; owner 12-08: "make sure the team selection menu
// logic isn't broken. I saw you walking around without selecting a team. This is an old bug."). The answers above
// write the page's choice into guest memory and call its accept directly, so no proof ever drove the team page the
// way a player does. With cod3_test_autojoin_by_pad, each local player's team, class and (with
// cod3_test_autojoin_spawn) spawn page is answered with that player's own scripted pad instead
// (ScriptedInputDriver::PressNow, pad N for player N, as the front end driver presses): DOWN to the item, then A. The
// team page opens on AUTO SELECT (items: 0 AUTO SELECT, 1 ALLIES, 2 AXIS; FINDINGS-MPTEST A2), the class page on
// RIFLEMAN (kit 0). Nothing is written. The spawn page's state 1 needs no press (its Update 0x82395000 leaves by
// itself), so without cod3_test_autojoin_spawn nothing presses there.
REXCVAR_DEFINE_BOOL(cod3_test_autojoin_by_pad, false, "cod3",
                    "Tests only: with cod3_test_autojoin, answer the team, class and spawn pages with each player's "
                    "own scripted pad (DOWN to the item, then A) instead of calling the page's accept")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [teamsel] the negative test: this local player (1-4; 0 none) never answers any in-match page. It must stay out of
// play (spectating on its spawn or team page); if it is ever spawned the run ends with FAILED (exit 5). The spawn
// gate of cod3_test_after_spawn leaves it out.
REXCVAR_DEFINE_INT32(cod3_test_autojoin_idle_player, 0, "cod3",
                     "Tests only: this local player (1-4, 0 none) never answers a team, class or spawn page; the run "
                     "fails if it is ever spawned")
    .range(0, 4)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [teamsel] the assert: a local player spawned without ever having left the team page ends the run with FAILED.
REXCVAR_DEFINE_BOOL(cod3_test_autojoin_require_team_select, false, "cod3",
                    "Tests only: fail the run (exit 5) when a local player is spawned before it ever left the team "
                    "page (side_select, page 10)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [rexglue-native thread2] 2026-12-01 tr2 (debug, off): PAGE11.md's "cheapest check". At most once a second per
// player: the in-match menu system's draw (InGameMenuSystem__vfunc_14, pc_menu.cpp) and update
// (InGameMenuSystem__vfunc_16, 0x824DBAA8) log the system's client (+0x30), the active client the game reads the pads
// by (*0x82BCBE9C) and the open page (+0x1C); and FEText::Draw (0x824ECCA0, button_prompts.cpp's hook) logs the spawn
// page's text_line_04 (its +0x10 and +0x6C flags and its words) while a system on page 11 draws.
REXCVAR_DEFINE_BOOL(cod3_debug_menu_route, false, "cod3/Debug",
                    "Log, once a second per player, the in-match menus' client, the active client and the open page "
                    "as they draw and update, and the spawn page's prompt text as it draws (off by default)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

// [rexglue-native thread2] 2026-12-01 src4 (debug, off): helpers/4pmenu/RELOAD.md's one hooked run. After a map
// change, why a local player's spawn page stays in state 0: IsLocalPlayer's answers, the session and the peer's player
// slots at StartRound, the join and enter callbacks, and the slot reset and refill around them.
REXCVAR_DEFINE_BOOL(cod3_debug_reload_trace, false, "cod3/Debug",
                    "Log the multiplayer map-change path: IsLocalPlayer results (first 400), the session flag and "
                    "player slots at StartRound, the player join and enter callbacks, the slot reset and refill, and "
                    "the session's map start (off by default)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_BOOL(cod3_debug_menu_pages, false, "cod3",
                    "Tests: log the front end's page, message boxes and each player's in-match page by name "
                    "whenever one changes")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REX_EXTERN(__imp__sub_8252E2E0);  // CL_Frame (cod3mp), once a frame per local player
REX_EXTERN(InGameSwitchSides__vfunc_36);  // 0x823AEC18, InGameSwitchSides: accept (vtable +0x90)
REX_EXTERN(WeaponSelectMenu__vfunc_36);   // 0x823B01C0, WeaponSelectMenu: accept (vtable +0x90)
REX_EXTERN(SpectateMenu__vfunc_36);       // 0x82394E80, SpectateMenu: accept (vtable +0x90; tr2, 2026-12-01)
REX_EXTERN(__imp__sub_824C9D18);           // src3: sets a client's spawn page state (r3 state, r4 client)

namespace {

namespace g = cod3::guest;
using Clock = std::chrono::steady_clock;

constexpr uint32_t kMenuSystems = 0x82C6B2CC;   // + 4 * local player: the in-match menu system
constexpr uint32_t kMenuPages = 4;              // menu system + 4: its page table, by page id
constexpr uint32_t kMenuCurrent = 0x1C;         // menu system + 0x1C: the open page's id
constexpr uint32_t kPageClass = 1;              // "weapon": WeaponSelectMenu
constexpr uint32_t kPageTeam = 10;              // "side_select": InGameSwitchSides
constexpr uint32_t kTeamVtable = 0x82084854;
constexpr uint32_t kClassVtable = 0x82084644;
// [rexglue-native thread2] 2026-12-01 tr2: the spawn page (PAGE11.md; SpectateMenu__vfunc_36's reads)
constexpr uint32_t kPageSpawn = 11;             // "Press A to spawn": SpectateMenu
constexpr uint32_t kSpawnVtable = 0x82085174;
constexpr uint32_t kSpawnState = 0x4C;          // the page's state: its accept acts in 1, 3 and 5 only
constexpr uint32_t kSpawnExports = 0x82BCBF64;  // -> +3360: the function the accept calls (not yet set: it waits)
constexpr uint32_t kSpawnCall = 3360;
constexpr uint32_t kPageTeamChoice = 0x110;     // int: 1 axis, 2 allies
constexpr uint32_t kPageClassChoice = 0x22;     // u16: the class index (0: rifleman)
constexpr uint32_t kGentities = 0x82BCC7FC;     // *(it) + 4 * (local player + 1): the player's entity
constexpr uint32_t kEntClient = 0x208;          // the entity's client; client + 4: its team
constexpr uint32_t kPauseFlags = 0x82C73024;    // + local player: 1 while a menu has the player paused
constexpr int kPlayers = 4;
// [rexglue-native thread2] 2026-12-01 src3: a page open and drawing cod3_test_autojoin_settle_ms is answered (was a
// fixed 500 ms). The draw time per player comes from the in-match system's draw (MenuRouteDrawBegin).
std::array<std::atomic<int64_t>, kPlayers> g_drawn_ms{};  // steady-clock ms of the last draw, by system +0x30

int64_t SteadyMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count();
}

bool Valid(uint32_t p) { return p >= 0x10000 && (p & 3) == 0; }

// [rexglue-native thread2 autojoin] 2026-12-07 (AUTOJOIN.md): a test that can no longer test what it was asked to ends the run at once
// with one FAILED line and a non-zero exit code (5 failed, 6 void), instead of waiting forever (rows P4/P5-*-m sat
// 10+ minutes on a spawn that could never come). Tests only: nothing calls it unless a cod3_test_ switch is set.
// Ends the process as cod3mp_app.cpp EndProcess does (the SDK's teardown waits on game threads that never stop).
[[noreturn]] void EndRun(int code, const std::string& why) {
  REXLOG_ERROR("cod3mp: test autojoin: FAILED (exit code {}): {}", code, why);
  cod3::mp_test::EndTestProcess(code);
}

constexpr int kExitFailed = 5;  // a wait that timed out, or the match a step belonged to is gone
constexpr int kExitVoid = 6;    // the front end would have pressed something other than the path asked for

struct Player {
  uint32_t seen_page = 0;   // the page found open, and since when
  int64_t since_ms = 0;
  uint32_t done_page = 0;   // the page last answered (once per opening)
  uint32_t logged_id = 0xFFFFFFFF;
  uint32_t logged_wait = 0xFFFFFFFF;  // tr2: the spawn page's state last logged as waited on
  // [teamsel] cod3_test_autojoin_by_pad: the presses left for the open page, and when the next one may go
  std::vector<std::string> pad_steps;
  size_t pad_next = 0;
  int64_t pad_next_ms = 0;
  int64_t pad_last_ms = 0;  // the last press (A) of this page: a retry if the page is still open long after
  int pad_retries = 0;
};
Player g_players[kPlayers];
// [teamsel] per local player: it left the team page (page 10 -> another page) at least once since the program
// started; read by the spawn checks (SpawnChecks below). Game thread only.
bool g_team_selected[kPlayers] = {};

constexpr int64_t kPadStepMs = 350;      // between two presses on one page (held kPadHoldS each)
constexpr double kPadHoldS = 0.12;
constexpr int64_t kPadRetryMs = 3000;    // the page still open this long after its A: press A again
constexpr int kPadRetries = 3;

// src6: how long player `player` (0-3)'s page `id` stays open before it is answered: the class page's own value for
// players 2-4 when set (cod3_test_autojoin_class_settle_ms_pN >= 0), else cod3_test_autojoin_settle_ms.
int64_t SettleMs(int player, uint32_t id) {
  const int64_t shared = REXCVAR_GET(cod3_test_autojoin_settle_ms);
  if (id != kPageClass) return shared;
  int32_t own = -1;
  switch (player) {
    case 1: own = REXCVAR_GET(cod3_test_autojoin_class_settle_ms_p2); break;
    case 2: own = REXCVAR_GET(cod3_test_autojoin_class_settle_ms_p3); break;
    case 3: own = REXCVAR_GET(cod3_test_autojoin_class_settle_ms_p4); break;
    default: break;
  }
  return own >= 0 ? own : shared;
}

uint32_t TeamFor(int player, const std::string& want) {
  if (want == "allies") return 2;
  if (want == "axis") return 1;
  return (player % 2 == 0) ? 2 : 1;  // auto
}

uint32_t TeamNow(uint8_t* base, int player) {
  const uint32_t table = g::ReadU32(base, kGentities);
  if (!Valid(table)) return 0;
  const uint32_t ent = g::ReadU32(base, table + 4 * (player + 1));
  if (!Valid(ent)) return 0;
  const uint32_t client = g::ReadU32(base, ent + kEntClient);
  return Valid(client) ? g::ReadU32(base, client + 4) : 0;
}

void AutoJoin(PPCContext& ctx, uint8_t* base, const std::string& want) {
  const int64_t now_ms = SteadyMs();
  for (int c = 0; c < kPlayers; ++c) {
    Player& p = g_players[c];
    const uint32_t ms = g::ReadU32(base, kMenuSystems + 4 * c);
    if (!Valid(ms)) continue;
    const uint32_t id = g::ReadU32(base, ms + kMenuCurrent);
    if (id != p.logged_id) {  // the open page as it changes (the first runs check kMenuCurrent)
      // [teamsel] the team-select event: the player's team page closed (by its own accept, whoever pressed)
      if (p.logged_id == kPageTeam) {
        g_team_selected[c] = true;
        REXLOG_INFO("cod3mp: test autojoin: team select: player {} left the team page (team {}, now page {})", c + 1,
                    TeamNow(base, c), int32_t(id));
      }
      p.logged_id = id;
      p.pad_steps.clear();  // [teamsel] another page: its own presses
      p.pad_next = 0;
      p.pad_retries = 0;
      REXLOG_INFO("cod3mp: test autojoin: player {} page {} (pause flag {})", c + 1, id,
                  g::ReadU8(base, kPauseFlags + c));
    }
    if (REXCVAR_GET(cod3_test_autojoin_idle_player) == c + 1) continue;  // [teamsel] the negative test's player
    if (cod3::mp_test::TeamGate::Get().Holding(c)) continue;  // [mp-teamspawn] its team page stays unanswered for now
    // [rexglue-native thread2] 2026-12-01 tr2: the spawn page too, with cod3_test_autojoin_spawn
    const bool spawn = id == kPageSpawn && REXCVAR_GET(cod3_test_autojoin_spawn);
    if (id != kPageClass && id != kPageTeam && !spawn) continue;
    const uint32_t pages = g::ReadU32(base, ms + kMenuPages);
    if (!Valid(pages)) continue;
    const uint32_t page = g::ReadU32(base, pages + 4 * id);
    const uint32_t vtable = id == kPageTeam ? kTeamVtable : id == kPageClass ? kClassVtable : kSpawnVtable;
    if (!Valid(page) || g::ReadU32(base, page) != vtable) continue;
    const int64_t settle_ms = SettleMs(c, id);  // src6: per player for the class page
    if (p.seen_page != page) {  // let it finish opening
      p.seen_page = page;
      p.since_ms = now_ms;
      p.done_page = 0;
      if (settle_ms != REXCVAR_GET(cod3_test_autojoin_settle_ms))  // src6: say when a player's own wait applies
        REXLOG_INFO("cod3mp: test autojoin: player {} class page waits {} ms (cod3_test_autojoin_class_settle_ms_p{})",
                    c + 1, settle_ms, c + 1);
      continue;
    }
    // src3: open settle_ms, and the player's system drew at least that long after it opened
    const int64_t drawn_ms = g_drawn_ms[c].load(std::memory_order_relaxed);
    if (now_ms - p.since_ms < settle_ms || drawn_ms - p.since_ms < settle_ms || p.done_page == page) continue;
    if (spawn) {  // tr2: the accept acts only in states 1, 3 and 5 with its function set; else wait, said once
      const uint32_t state = g::ReadU32(base, page + kSpawnState);
      const uint32_t exports = g::ReadU32(base, kSpawnExports);
      const bool ready = (state == 1 || state == 3 || state == 5) && Valid(exports) &&
                         g::ReadU32(base, exports + kSpawnCall) != 0;
      if (!ready) {
        if (p.logged_wait != state) {
          p.logged_wait = state;
          REXLOG_INFO("cod3mp: test autojoin: player {} spawn page in state {}{}: its accept does nothing there, "
                      "waiting", c + 1, state, Valid(exports) ? "" : " (no spawn function yet)");
        }
        continue;
      }
      p.logged_wait = 0xFFFFFFFF;
    }
    // [teamsel] cod3_test_autojoin_by_pad: the player's own pad, one press at a time; the page closes by itself
    if (REXCVAR_GET(cod3_test_autojoin_by_pad)) {
      const char* what = id == kPageTeam ? "team" : id == kPageClass ? "class" : "spawn";
      if (p.pad_steps.empty()) {
        const uint32_t downs = id == kPageTeam    ? (want == "allies" ? 1u : want == "axis" ? 2u : 0u)
                               : id == kPageClass ? uint32_t(REXCVAR_GET(cod3_test_autojoin_kit))
                                                  : 0u;
        p.pad_steps.assign(downs, "DOWN");
        p.pad_steps.push_back("A");
        p.pad_next = 0;
        p.pad_next_ms = now_ms;
      }
      if (p.pad_next >= p.pad_steps.size()) {  // all pressed: wait for the page to close, else A again
        if (now_ms - p.pad_last_ms < kPadRetryMs) continue;
        if (++p.pad_retries > kPadRetries)
          EndRun(kExitFailed, fmt::format("player {}'s {} page (page {}) stayed open after {} A presses on pad {}",
                                          c + 1, what, id, kPadRetries + 1, c + 1));
        p.pad_steps.assign(1, "A");
        p.pad_next = 0;
        p.pad_next_ms = now_ms;
      }
      if (now_ms < p.pad_next_ms) continue;
      const std::string& press = p.pad_steps[p.pad_next++];
      const bool ok = cod3::ScriptedInputDriver::PressNow(c, press, kPadHoldS);
      p.pad_next_ms = now_ms + kPadStepMs;
      if (press == "A") p.pad_last_ms = now_ms;
      REXLOG_INFO("cod3mp: test autojoin: player {} {} page: pad {} {}{} (team {})", c + 1, what, c + 1, press,
                  p.pad_retries ? fmt::format(" again (retry {})", p.pad_retries) : std::string(), TeamNow(base, c));
      if (!ok)
        EndRun(kExitVoid, fmt::format("the scripted pad {} took no press (cod3_test_input needs \"pads=N\" with "
                                      "N >= {})", c + 1, c + 1));
      continue;
    }
    p.done_page = page;
    const PPCContext saved = ctx;
    ctx.r3.u64 = page;
    if (id == kPageTeam) {
      const uint32_t team = TeamFor(c, want);
      g::WriteU32(base, page + kPageTeamChoice, team);
      InGameSwitchSides__vfunc_36(ctx, base);
      REXLOG_INFO("cod3mp: test autojoin: player {} joined {} (team now {})", c + 1,
                  team == 2 ? "allies" : "axis", TeamNow(base, c));
    } else if (spawn) {  // [rexglue-native thread2] 2026-12-01 tr2
      const uint32_t state = g::ReadU32(base, page + kSpawnState);
      SpectateMenu__vfunc_36(ctx, base);
      REXLOG_INFO("cod3mp: test autojoin: player {} spawned (page 11's accept in state {}, team {})", c + 1, state,
                  TeamNow(base, c));
    } else {
      const int kit = REXCVAR_GET(cod3_test_autojoin_kit);
      g::WriteU16(base, page + kPageClassChoice, static_cast<uint16_t>(kit));
      WeaponSelectMenu__vfunc_36(ctx, base);
      REXLOG_INFO("cod3mp: test autojoin: player {} picked class {} (team {})", c + 1, kit, TeamNow(base, c));
    }
    ctx = saved;
    // The same page object opens again later (a death, a team change): answer it then too.
    p.seen_page = 0;
  }
}

}  // namespace

REX_HOOK_RAW(sub_8252E2E0) {
  const std::string& want = REXCVAR_GET(cod3_test_autojoin);
  if (!want.empty()) AutoJoin(ctx, base, want);
  __imp__sub_8252E2E0(ctx, base);
}

// ---------------------------------------------------------------------------------------------------------------
// [claude-9b] 2026-10-27 The menu page trace (FINDINGS-MPTEST.md C5).
namespace {

constexpr uint32_t kFeManager = 0x82C6B1FC;   // g_FEManager
constexpr uint32_t kFeFrontEnd = 28;          // + 28: the front end (its page stack)
constexpr uint32_t kFePages = 4;              // front end + 4: its pages
constexpr uint32_t kFeCount = 16;             //   + 16: how many
constexpr uint32_t kFeIndex = 28;             //   + 28: the open one
constexpr uint32_t kFeMessageBoxes = 192;     // g_FEManager + 192 + 4 i: message boxes
constexpr uint32_t kFeInMatch = 208;          // g_FEManager + 208 + 4 player: the in-match menu systems
constexpr int kTraceSlots = 1 + 4 + 4;        // front end, message boxes 0-3, players 1-4

// A page object's class name from its RTTI (vtable - 4: the complete object locator; + 12: the type
// descriptor; + 8: ".?AVName@@"); empty if anything on the way isn't a pointer.
std::string ClassName(uint8_t* base, uint32_t object) {
  if (!Valid(object)) return {};
  const uint32_t vt = g::ReadU32(base, object);
  if (!Valid(vt)) return {};
  const uint32_t col = g::ReadU32(base, vt - 4);
  if (!Valid(col)) return {};
  const uint32_t td = g::ReadU32(base, col + 12);
  if (!Valid(td)) return {};
  std::string name = g::ReadString(base, td + 8, 96);
  if (name.rfind(".?AV", 0) == 0) name = name.substr(4);
  if (name.size() > 2 && name.compare(name.size() - 2, 2, "@@") == 0) name.resize(name.size() - 2);
  return name;
}

uint32_t g_trace_seen[kTraceSlots] = {};

// The front end's open page object (0: none); [rexglue-native thread2] 2026-12-01 autojoin-fe: EachFrame's read, made
// a function for the front-end driver too.
uint32_t FrontEndPageObject(uint8_t* base) {
  const uint32_t fe = g::ReadU32(base, kFeManager + kFeFrontEnd);
  if (!Valid(fe)) return 0;
  const int32_t index = g::ReadS32(base, fe + kFeIndex);
  const uint32_t count = g::ReadU32(base, fe + kFeCount);
  const uint32_t pages = g::ReadU32(base, fe + kFePages);
  if (index < 0 || static_cast<uint32_t>(index) >= count || count >= 64 || !Valid(pages)) return 0;
  return g::ReadU32(base, pages + 4 * static_cast<uint32_t>(index));
}

void Trace(uint8_t* base, int slot, uint32_t object, const char* what) {
  if (g_trace_seen[slot] == object) return;
  g_trace_seen[slot] = object;
  const std::string name = ClassName(base, object);
  REXLOG_INFO("cod3mp: menu pages: {} {}", what, object && !name.empty() ? name : std::string("(none)"));
}

}  // namespace

// ---------------------------------------------------------------------------------------------------------------
// [rexglue-native thread2] 2026-12-01 tr2 (cod3_debug_menu_route, debug, off): PAGE11.md's cheapest check. Which
// client each in-match menu system draws and updates in (system +0x30) against the active client the game's button
// reads use (*0x82BCBE9C), and whether the spawn page's prompt (text_line_04) is drawn, visible and has words.
namespace {

constexpr uint32_t kActiveClient = 0x82BCBE9C;  // clientActiveIndex (cod3mp; the pad poll sets it per client)
constexpr uint32_t kSystemClient = 0x30;        // an in-match menu system's own local client
constexpr uint32_t kTextVisible = 0x10;         // FEText: byte +0x10 bit 0x04 visible (its +0x38 test)
constexpr uint32_t kTextFlags = 0x6C;           // FEText: +0x6C (bit 2 hides it in the panel draw, PAGE11.md (b))
constexpr uint32_t kTextWords = 28;             // FEText: String* shown (chars at +12; text_rekey.cpp)
constexpr uint32_t kTextName = 100;             // FEText: String* of its name in the panel (chars at +12)
constexpr uint32_t kStringChars = 12;
constexpr int64_t kRouteEveryMs = 1000;

constexpr uint32_t kInGameSystemVtable = 0x8207146C;  // src3: InGameMenuSystem (pc_menu.cpp mpui)
constexpr uint32_t kComFrameTime = 0x82B3E8FC;        // src3: com_frameTime, ms (addresses_mp.h crossref)
constexpr uint32_t kMenuFrameCount = 0x825FEBD8;      // src3: the menus' frame counter (addresses_mp.h pc_menu)
constexpr uint32_t kSpawnPrompt = 0x6C;               // src3: SpectateMenu +0x6C: text_line_04 (INPUT-AND-PROMPT.md 2)
thread_local uint32_t t_route_system = 0;  // the in-match system drawing on this thread (MenuRouteDrawBegin)
// Per player (system +0x30, 0-3) and kind of line: the last time one was logged, in ms of the steady clock
std::array<std::atomic<int64_t>, 12> g_route_last{};

bool RouteDue(uint32_t client, int kind) {  // kind 0 draw, 1 update, 2 text
  if (client >= 4) client = 3;  // a bad client shares the last player's clock (logged with its value)
  const int64_t now = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count();
  std::atomic<int64_t>& last = g_route_last[4 * kind + client];
  int64_t was = last.load(std::memory_order_relaxed);
  return now - was >= kRouteEveryMs && last.compare_exchange_strong(was, now, std::memory_order_relaxed);
}

std::string GuestText(uint8_t* base, uint32_t string_object) {  // a String*'s characters, or "" when none
  return Valid(string_object) ? g::ReadString(base, string_object + kStringChars, 96) : std::string();
}

void RouteLine(uint8_t* base, uint32_t system, const char* what) {
  if (!Valid(system)) return;
  const uint32_t client = g::ReadU32(base, system + kSystemClient);
  if (!RouteDue(client, what[0] == 'd' ? 0 : 1)) return;
  const uint32_t active = g::ReadU32(base, kActiveClient);
  REXLOG_INFO("cod3mp: menu route: {} of the system {:08X}: its client (+0x30) {}, the active client (*0x82BCBE9C) "
              "{}{}, its page (+0x1C) {}", what, system, client, active, client == active ? "" : " (differs)",
              g::ReadU32(base, system + kMenuCurrent));
}

}  // namespace

// [rexglue-native thread2 land] 2026-12-01: InGameMenuSystem__vfunc_16 (0x824DBAA8, the in-match system's update)
// is hooked by post_effects.cpp (P16, the menus' blur arm guard; one hook a function); its hook calls this first.
namespace cod3::mp_test {
void MenuRouteUpdate(uint8_t* base, uint32_t system) {
  if (REXCVAR_GET(cod3_debug_menu_route)) RouteLine(base, system, "update");  // tr2 (debug, off)
}
}  // namespace cod3::mp_test

// [rexglue-native thread2] 2026-12-01 src3 (cod3_debug_menu_route, debug, off): 0x824C9D18 sets a client's spawn
// page state (generated cod3mp_recomp.39.cpp): pages[11] of *(0x82C6B1FC + 208 + 4 * r4), its +0x4C = r3, then
// 0x823A3690 shows or hides text_line_01..04 for that state (INPUT-AND-PROMPT.md 2). Every call: the state and the
// client; after the original, that client's page 11 +0x4C and its text_line_04 (page +0x6C) +0x10.
REX_HOOK_RAW(sub_824C9D18) {
  if (!REXCVAR_GET(cod3_debug_menu_route)) {
    __imp__sub_824C9D18(ctx, base);
    return;
  }
  const uint32_t state = ctx.r3.u32, client = ctx.r4.u32;
  REXLOG_INFO("cod3mp: menu route: spawn state {} for client {} (active client {}, com_frameTime {}, {} ms)",
              int32_t(state), int32_t(client), g::ReadU32(base, kActiveClient), g::ReadS32(base, kComFrameTime),
              SteadyMs());
  __imp__sub_824C9D18(ctx, base);
  const uint32_t system = client < uint32_t(kPlayers) ? g::ReadU32(base, kMenuSystems + 4 * client) : 0;
  const uint32_t pages = Valid(system) ? g::ReadU32(base, system + kMenuPages) : 0;
  const uint32_t page = Valid(pages) ? g::ReadU32(base, pages + 4 * kPageSpawn) : 0;
  if (!Valid(page) || g::ReadU32(base, page) != kSpawnVtable) {
    REXLOG_INFO("cod3mp: menu route: spawn state {} for client {}: no spawn page (system {:08X}, page {:08X})",
                int32_t(state), int32_t(client), system, page);
    return;
  }
  const uint32_t text = g::ReadU32(base, page + kSpawnPrompt);
  const std::string name = Valid(text) ? GuestText(base, g::ReadU32(base, text + kTextName)) : std::string();
  if (!Valid(text) || name != "text_line_04") {
    REXLOG_INFO("cod3mp: menu route: spawn state {} for client {}: page {:08X} +0x4C {}, +0x6C {:08X} is not "
                "text_line_04 (\"{}\")", int32_t(state), int32_t(client), page,
                int32_t(g::ReadU32(base, page + kSpawnState)), text, name);
    return;
  }
  const uint8_t visible = g::ReadU8(base, text + kTextVisible);
  REXLOG_INFO("cod3mp: menu route: spawn state {} for client {}: page {:08X} +0x4C {}, text_line_04 {:08X} +0x10 "
              "{:02X} ({}), +0x6C {:08X}, words \"{}\"", int32_t(state), int32_t(client), page,
              int32_t(g::ReadU32(base, page + kSpawnState)), text, visible, visible & 0x04 ? "visible" : "hidden",
              g::ReadU32(base, text + kTextFlags), GuestText(base, g::ReadU32(base, text + kTextWords)));
}

// ---------------------------------------------------------------------------------------------------------------
// [rexglue-native thread2] 2026-12-01 src4 (cod3_debug_reload_trace, debug, off): helpers/4pmenu/RELOAD.md's hooked
// run. Layouts from the generated cod3mp code (pt/landtest/tr4/work/cod3/mp/generated/codmp):
// - the player manager: mgr = *(*0x82BCCAC0) (no manager: IsLocalPlayer says yes to everyone). The session flag
//   SV_Map_f and 0x825349E8 test is 0x821BF5C0(mgr + 0xAE18) = the word at mgr + 0xAE18 + 0x40
//   (cod3mp_recomp.35.cpp:7310, `lwz r3,64(r3)`; the call cod3mp_recomp.34.cpp:32491-32496). The peer is
//   mgr + 0xAEB0 (32502-32507).
//   SV_Map_f also saves and clears the byte at *0x82BCCAC0 + 64 (32477-32481): logged as "holder +64".
// - IsLocalPlayer 0x824C3490 (cod3mp_recomp.80.cpp:28362): r3 = an entity handle (index = low 14 bits, < 4096;
//   serial = handle >> 14), resolved through the table 0x82BD1FC0 (8 bytes an entry: +0 the entity, +4 the serial);
//   no entity: 0; no manager: 1; else 0x823E5CC0(peer, entity).
// - 0x823E5CC0 (cod3mp_recomp.52.cpp:22831): peer bytes +0x5991..+0x5994 name the local players' slots (< 24); slot
//   n = peer + 0x1010 + 0x310 * n, its client the word at slot + 8 (peer + 0x1018 + 0x310 * n); client -1: no
//   player; else the entity is (*0x82BCC7FC)[client + 1], compared with IsLocalPlayer's.
// - 0x823FB170(r3 = peer) (cod3mp_recomp.79.cpp:21300): 24 slots; a slot with its byte +0 < 24 and its word +4 != 0
//   goes to 0x823F9CF0(peer, slot, 1). 0x82407538(r3 = peer) (cod3mp_recomp.39.cpp:23337): first, with the byte
//   0x82BCCAE1 set and *0x82BCBF64 +3464 set, it calls that and returns; else it walks the four local bytes.
// - StartRound 0x822156A0: r3 = the restart flag (kept in r21; cod3mp_recomp.36.cpp:8986).
// - CallbackPlayerJoin 0x82215188 (cod3mp_recomp.7.cpp:9704): r3 -> the entity's handle (`lwz r3,0(r31)`), r4 the
//   join type, r5 the team. CallbackPlayerEnter 0x822153D8 (cod3mp_recomp.45.cpp:9940): r3 the same, r4 its arg.
// - 0x823FD4F8 (cod3mp_recomp.12.cpp:21007): stores r3 at 0x825D5184, sets the bytes +29..+32 of the object
//   0x820F9CA8 returns (*0x82A875A0, cod3mp_recomp.62.cpp:1940) to 1, then 0x823FD238(byte 0x82680CA8 + 88, 0, 0).
//   0x823FD238 (cod3mp_recomp.49.cpp:23297): r3, r4, r5 (r4 and r5 tested as bytes).
// A team below comes from the entity's client (+0x208), + 4, as TeamNow reads it.
namespace {

constexpr uint32_t kManagerHolder = 0x82BCCAC0;    // -> +0: the player manager; +64: a byte SV_Map_f clears
constexpr uint32_t kManagerHolderByte = 64;
constexpr uint32_t kSessionFlag = 0xAE18 + 0x40;   // mgr + this: the word 0x821BF5C0 returns
constexpr uint32_t kManagerPeer = 0xAEB0;          // mgr + this: the peer (MPPeer)
constexpr uint32_t kPeerLocalSlots = 0x5991;       // peer + 0x5991..+0x5994: the local players' slots
constexpr uint32_t kPeerRefilled = 0x5995;         // peer + 0x5995: 0x823F9CF0 clears it, 0x82407538 sets it
constexpr uint32_t kPeerSlots = 0x1010;            // peer + 0x1010 + 0x310 * n: player slot n
constexpr uint32_t kSlotStride = 0x310;
constexpr uint32_t kSlotClient = 8;                // slot + 8: its server client, -1 for none
constexpr uint32_t kSlotUsed = 4;                  // slot + 4: nonzero while the slot is in use (0x823FB170)
constexpr int kPeerSlotCount = 24;
constexpr uint32_t kEntityHandles = 0x82BD1FC0;    // IsLocalPlayer's handle table: 8 bytes an entry
constexpr uint32_t kRefillSkip = 0x82BCCAE1;       // 0x82407538 returns early while this byte is set (see above)
constexpr uint32_t kPadsObject = 0x82A875A0;       // -> the object 0x820F9CA8 returns (36 bytes)
constexpr uint32_t kPadsInMatch = 29;              //   + 29..+32: the bytes 0x823FD4F8 sets to 1
constexpr int kIsLocalLogCap = 400;
std::atomic<int> g_is_local_lines{0};
// [rexglue-native thread2] 2026-12-01 autojoin-fe: StartRound calls (one per level start: s1f2a, r5rot2g), counted
// always (the hook below); the session line and the after-spawn steps count level starts by it.
std::atomic<uint32_t> g_level_starts{0};

uint32_t Manager(uint8_t* base) {
  const uint32_t holder = g::ReadU32(base, kManagerHolder);
  return Valid(holder) ? g::ReadU32(base, holder) : 0;
}

uint32_t EntityOfHandle(uint8_t* base, uint32_t handle) {  // IsLocalPlayer's lookup; 0 when stale or none
  const uint32_t index = handle & 0x3FFF;
  if (index >= 4096) return 0;
  const uint32_t entry = kEntityHandles + 8 * index;
  return g::ReadU32(base, entry + 4) == (handle >> 14) ? g::ReadU32(base, entry) : 0;
}

int64_t TeamOfEntity(uint8_t* base, uint32_t ent) {  // -1 when there is no client (freed by a map change)
  const uint32_t client = Valid(ent) ? g::ReadU32(base, ent + kEntClient) : 0;
  return Valid(client) ? int64_t(g::ReadU32(base, client + 4)) : -1;
}

uint32_t EntityOfClient(uint8_t* base, int32_t client) {
  const uint32_t table = g::ReadU32(base, kGentities);
  return client >= 0 && client < 64 && Valid(table) ? g::ReadU32(base, table + 4 * uint32_t(client + 1)) : 0;
}

// The peer's local slot bytes, its refill byte and the slots that hold a client (or the first 8), on one line.
std::string PeerSlots(uint8_t* base, uint32_t peer) {
  if (!Valid(peer)) return "no peer";
  std::string s = "local slots";
  for (uint32_t i = 0; i < 4; ++i) s += " " + std::to_string(g::ReadU8(base, peer + kPeerLocalSlots + i));
  s += ", +0x5995 " + std::to_string(g::ReadU8(base, peer + kPeerRefilled)) + ", slots:";
  for (int n = 0; n < kPeerSlotCount; ++n) {
    const uint32_t slot = peer + kPeerSlots + kSlotStride * uint32_t(n);
    const int32_t client = g::ReadS32(base, slot + kSlotClient);
    if (client < 0 && n >= 8) continue;
    const uint32_t ent = EntityOfClient(base, client);
    s += fmt::format(" [{}: +0 {} used {:X} client {} ent {:08X} team {}]", n, g::ReadU8(base, slot),
                     g::ReadU32(base, slot + kSlotUsed), client, ent, TeamOfEntity(base, ent));
  }
  return s;
}

void SessionLine(uint8_t* base, const char* where) {
  const uint32_t holder = g::ReadU32(base, kManagerHolder);
  const uint32_t mgr = Manager(base);
  if (!Valid(mgr)) {
    REXLOG_INFO("cod3mp: reload trace: {}: no player manager (holder {:08X}): IsLocalPlayer says yes", where, holder);
    return;
  }
  const uint32_t peer = mgr + kManagerPeer;
  REXLOG_INFO("cod3mp: reload trace: {}: manager {:08X}, session flag (mgr+0xAE58) {}, holder +64 {}, peer {:08X}: {}",
              where, mgr, g::ReadU32(base, mgr + kSessionFlag), g::ReadU8(base, holder + kManagerHolderByte), peer,
              PeerSlots(base, peer));
}

}  // namespace

REX_EXTERN(__imp__sub_824C3490);  // IsLocalPlayer(entity handle)
REX_EXTERN(__imp__sub_822156A0);  // StartRound(restart)
REX_EXTERN(__imp__sub_822153D8);  // CallbackPlayerEnter(-> handle, arg)
REX_EXTERN(__imp__sub_823FB170);  // the peer's slot reset (SV_Map_f, map_restart, 0x825349E8)
REX_EXTERN(__imp__sub_82407538);  // the peer's slot refill (import +0x38C, after StartRound)
REX_EXTERN(__imp__sub_823FD4F8);  // the session's map start (lobby, after-match menu)
REX_EXTERN(__imp__sub_823FD238);  // builds and sends "spmap" / "map_restart" / "nextmap"

REX_HOOK_RAW(sub_824C3490) {
  if (!REXCVAR_GET(cod3_debug_reload_trace)) {
    __imp__sub_824C3490(ctx, base);
    return;
  }
  const uint32_t handle = ctx.r3.u32;
  const uint32_t caller = uint32_t(ctx.lr);
  __imp__sub_824C3490(ctx, base);
  const int line = g_is_local_lines.fetch_add(1, std::memory_order_relaxed);
  if (line >= kIsLocalLogCap) return;
  const uint32_t ent = EntityOfHandle(base, handle);
  REXLOG_INFO("cod3mp: reload trace: IsLocalPlayer(handle {:08X}: entity {:08X}, team {}) from {:08X} = {}{}", handle,
              ent, TeamOfEntity(base, ent), caller, ctx.r3.u32 & 0xFF,
              line + 1 == kIsLocalLogCap ? " (last IsLocalPlayer line)" : "");
}

REX_HOOK_RAW(sub_822156A0) {
  g_level_starts.fetch_add(1, std::memory_order_relaxed);  // [rexglue-native thread2] 2026-12-01 autojoin-fe
  if (REXCVAR_GET(cod3_debug_reload_trace)) {
    const std::string where = fmt::format("StartRound(restart {}) entry", ctx.r3.u32);
    SessionLine(base, where.c_str());
  }
  __imp__sub_822156A0(ctx, base);
}

// CallbackPlayerJoin 0x82215188 is hooked by refill_alive_mp.cpp (one hook per function), which writes this trace's
// "CallbackPlayerJoin(...)" line while cod3_debug_reload_trace is on.

REX_HOOK_RAW(sub_822153D8) {
  if (REXCVAR_GET(cod3_debug_reload_trace)) {
    const uint32_t ptr = ctx.r3.u32;
    const uint32_t handle = Valid(ptr) ? g::ReadU32(base, ptr) : 0;
    const uint32_t ent = EntityOfHandle(base, handle);
    REXLOG_INFO("cod3mp: reload trace: CallbackPlayerEnter(handle {:08X}: entity {:08X}, arg {}): team {}", handle,
                ent, int32_t(ctx.r4.u32), TeamOfEntity(base, ent));
  }
  __imp__sub_822153D8(ctx, base);
}

REX_HOOK_RAW(sub_823FB170) {
  if (!REXCVAR_GET(cod3_debug_reload_trace)) {
    __imp__sub_823FB170(ctx, base);
    return;
  }
  const uint32_t peer = ctx.r3.u32, caller = uint32_t(ctx.lr);
  REXLOG_INFO("cod3mp: reload trace: slot reset 0x823FB170 entry from {:08X}: {}", caller, PeerSlots(base, peer));
  __imp__sub_823FB170(ctx, base);
  REXLOG_INFO("cod3mp: reload trace: slot reset 0x823FB170 exit: {}", PeerSlots(base, peer));
}

REX_HOOK_RAW(sub_82407538) {
  if (!REXCVAR_GET(cod3_debug_reload_trace)) {
    __imp__sub_82407538(ctx, base);
    return;
  }
  const uint32_t peer = ctx.r3.u32, caller = uint32_t(ctx.lr);
  REXLOG_INFO("cod3mp: reload trace: slot refill 0x82407538 entry from {:08X} (byte 0x82BCCAE1 {}): {}", caller,
              g::ReadU8(base, kRefillSkip), PeerSlots(base, peer));
  __imp__sub_82407538(ctx, base);
  REXLOG_INFO("cod3mp: reload trace: slot refill 0x82407538 exit: {}", PeerSlots(base, peer));
}

REX_HOOK_RAW(sub_823FD4F8) {
  if (REXCVAR_GET(cod3_debug_reload_trace)) {
    const uint32_t pads = g::ReadU32(base, kPadsObject);
    std::string bytes = "none yet";
    if (Valid(pads)) {
      bytes.clear();
      for (uint32_t i = 0; i < 4; ++i) bytes += std::to_string(g::ReadU8(base, pads + kPadsInMatch + i)) + " ";
    }
    REXLOG_INFO("cod3mp: reload trace: session map start 0x823FD4F8(r3 {:08X}) from {:08X}: object {:08X} +29..+32 "
                "before: {}", ctx.r3.u32, uint32_t(ctx.lr), pads, bytes);
    SessionLine(base, "session map start");
  }
  __imp__sub_823FD4F8(ctx, base);
}

REX_HOOK_RAW(sub_823FD238) {
  if (REXCVAR_GET(cod3_debug_reload_trace)) {
    REXLOG_INFO("cod3mp: reload trace: map command builder 0x823FD238(r3 {}, r4 {}, r5 {}) from {:08X}",
                ctx.r3.u32, ctx.r4.u32 & 0xFF, ctx.r5.u32 & 0xFF, uint32_t(ctx.lr));
  }
  __imp__sub_823FD238(ctx, base);
}

// ---------------------------------------------------------------------------------------------------------------
// [rexglue-native thread2] 2026-12-01 autojoin-fe (tests only, every switch off by default): no press or step timed
// from the program's start. Runs s1f3a (the main menu showed at 30.8 s, after the scripted presses) and s1f2m (a 6.5 s
// stall merged the join presses) reached no session; devrun's console "spmap" then started a default 4-player match
// ("4 of 2 joined"). Three parts, each waiting for the game's own state, all on the game's main thread (EachFrame,
// once a drawn frame), all logged as "cod3mp: test autojoin: ...":
// 1. cod3_test_autojoin_frontend=local:N: the split-screen front end, a step per page, found by the page's class name
//    (the RTTI read of the page trace above). Each press goes through the scripted pads (cod3_test_input "pads=N",
//    ScriptedInputDriver::PressNow), pad i for player i, as a player's press would:
//    - MPMainMenuXBox: its row (+244 top row + +248 cursor, the sum its A 0x823D2978 switches on, menus_mp.cpp) moved
//      with DOWN / UP one press at a time until it is 2 (SPLITSCREEN, FINDINGS-MPTEST.md C2), then A;
//    - Splitscreen1st: pads 1..N press A one at a time, each waiting until one more pane is in use (pane state
//      page+0x80+4*pane != 0); then pads 1..N press A again (ready), each waiting until the panes (state, and the
//      ready byte page+0xB4+pane) change; the last ready opens CreateLocalSessionMenu on its own (C3);
//      [rexglue-native thread2 autojoin] 2026-12-07 r9 (AUTOJOIN.md "r6 blocker"): the pane states are 0 empty,
//      2 shown (a pad is connected, not joined yet), 3 joined, 4 ready. The page's A (Splitscreen1st__vfunc_36
//      0x823D1308) calls 0x823C5D30(page, pad), which picks the step by pane `pad`'s state: 2 -> 0x823C1538 (join,
//      stores 3); 3 or 4 -> 0x823C0740 (ready, stores 4), then 0x823BD888(page). 0x823BD888 runs the ready check
//      0x823B7BD8 (no pane at 3, and fewer ready panes with +0xB4 == 1 than ready panes), fills the local player
//      table from the panes at 4 and, at mode 2 (0x825D5180), moves its menu system (page+8, vtable +0x28) to page
//      5, CreateLocalSessionMenu. So each pad's FIRST A joins and its SECOND A readies; the match starts from the
//      last ready. The r6 driver counted a pane at 2 as joined, skipped the joins and pressed one A a pad (all panes
//      3, the ready check never passes). Now: joined = state 3 or 4; the join presses go to the wanted pads at 2, the
//      ready presses to the wanted pads at 3, each pad pressing for its own pane (pane = pad, 0x823C5D30's index).
//    - CreateLocalSessionMenu: pad 1 presses A (C4: 0x823D14B0 creates the session and loads the map).
//    Before the first press: the voice and session system is up (0x82A9ACB8 != 0; C1). A page is pressed once it has
//    been open cod3_test_autojoin_settle_ms and drawn 10 frames; a press that changed nothing is pressed again after
//    cod3_test_autojoin_retry_ms and 20 drawn frames (so a stall is waited out, never counted as waiting); the whole
//    path has cod3_test_autojoin_frontend_timeout seconds, then one FAILED line.
//    [autojoin-fe namecheck] Before EVERY confirm (A) press, what A would take is checked by name: the page by its
//    class name and its A handler (vtable +0x90: MPMainMenuXBox 0x823D2978, Splitscreen1st 0x823D1308,
//    CreateLocalSessionMenu 0x823D14B0, as test_syslink_mp.cpp checks them), and on the main menu the highlighted
//    row's string id: the load (0x823C20D8, generated "DifficultyMenu__vfunc_20") fills list rows 0-4 of the list box
//    at page+0x94 with the ids at 0x825D4738 + 4 * row (MPFRONTEND_PLAY_XBOX_LIVE, _SYSTEM_LINK, _SPLITSCREEN,
//    MPFRONTEND_OPTIONS_ALLCAPS, MPFRONTEND_DOWNLOAD_CONTENT; read in the image), and its A (0x823D2978) switches on
//    the row +0xF4 + +0xF8. The row's shown (localized) text is logged with it. A mismatch ends the driver with
//    "front end: VOID: highlighted <X>, wanted <Y>" and no press: the run is not a test of the path asked for.
// 2. Each level start (StartRound 0x822156A0, hooked above) the session reached is logged once the client plays in the
//    match (0x82C2DAC8 == 2, session.cpp) and the local player count (0x82BCC878, ultrawide.cpp's kMpLocalPlayers) has
//    held 2 s: "test autojoin: session reached with N local players (wanted M); level start K; ...", the gate's line.
// 3. cod3_test_after_spawn: steps run a time after "every local player spawned": after level start K, each local
//    player has its team (TeamNow 1 or 2), no in-match page open (+0x1C == -1) and no pause flag, held
//    cod3_test_spawn_settle_ms. Spawn event K is that moment for level start K (1: the first match, 2: after the first
//    map change or rotation). Steps, joined with '|': "K:seconds:cmd:<console line>" (the console's Submit, as
//    cod3_autoexec's steps, on the game's thread through Engine::QueueGuestTask), "K:seconds:sdl:<cod3_test_sdl_input
//    entry without its time>" (pushed by the UI thread, cod3mp_app.cpp QueueSdlTestEntry),
//    "K:seconds:pad:pN:<what>[:<hold>]" (PressNow).
//    [mp-teamdeath] 2026-12-22: "K:seconds:leave:menu" leaves the match as the pause menu's QUIT does (LeaveMatch), and
//    part 1 hosts the next one from the main menu: a second match in one program run, the way a player starts it.
//    [rexglue-native thread2 helper] 2026-12-01 ridetest: "K:seconds:ride:pN:<vehicle class part|nearest>[:seat]" puts
//    player N in a vehicle through the game's own use (game/ride_test.cpp; cod3_test_ride is the same without the
//    after-spawn clock).
REXCVAR_DEFINE_STRING(cod3_test_autojoin_frontend, "", "cod3",
                      "Tests only: drive the split-screen front end page by page, waiting for each page: local:N "
                      "(N = 1-4 local players, with cod3_test_input \"pads=N\"); empty: off");
// [mp-teamdeath] 2026-12-22: which map the create page starts; without it that is the one it opens on, mp_merv. The
// owner asked for Eder Dam ("make sure you're testing eder damn too for the death screen").
REXCVAR_DEFINE_STRING(cod3_test_autojoin_map, "", "cod3",
                      "Tests only: with cod3_test_autojoin_frontend, the map to start, by its file name (mp_merv, "
                      "poissons, ederdam, ...), or one for each match hosted, joined with ','; empty: the one the "
                      "create page opens on");
REXCVAR_DEFINE_STRING(cod3_test_autojoin_mode, "", "cod3",
                      "Tests only: with cod3_test_autojoin_frontend, the game mode to start: war, ctf, scf (Single "
                      "Flag), hq, tdm or dm (Battle); empty: the one the create page opens on, war");
REXCVAR_DEFINE_INT32(cod3_test_autojoin_frontend_timeout, 240, "cod3",
                     "Tests only: seconds cod3_test_autojoin_frontend may take to reach a match before it logs FAILED")
    .range(30, 900);
REXCVAR_DEFINE_INT32(cod3_test_autojoin_retry_ms, 2500, "cod3",
                     "Tests only: a front-end press that changed nothing is pressed again after this many "
                     "milliseconds (and 20 drawn frames)")
    .range(500, 20000);
REXCVAR_DEFINE_STRING(cod3_test_after_spawn, "", "cod3",
                      "Tests only: steps run seconds after every local player spawned in level start K, joined with "
                      "'|': K:seconds:cmd:<console line>, K:seconds:sdl:key:W:down, K:seconds:pad:p1:A:0.12, "
                      "K:seconds:ride:p1:nearest, K:seconds:leave:menu (then cod3_test_autojoin_frontend hosts the "
                      "next match); empty: off");
REXCVAR_DEFINE_INT32(cod3_test_spawn_settle_ms, 3000, "cod3",
                     "Tests only: how long every local player must have been spawned (team, no page, no pause) "
                     "before it counts for cod3_test_after_spawn")
    .range(500, 30000);
// [rexglue-native thread2 autojoin] 2026-12-07 (AUTOJOIN.md)
REXCVAR_DEFINE_INT32(cod3_test_spawn_timeout, 180, "cod3",
                     "Tests only: seconds cod3_test_after_spawn may wait for its next spawn event (all local players "
                     "spawned) or the next level start before the run ends with FAILED and exit code 5; 0: no limit")
    .range(0, 3600);
REXCVAR_DEFINE_BOOL(cod3_test_autojoin_same_players, true, "cod3",
                    "Tests only: with cod3_test_autojoin, every level start must have as many local players as the "
                    "first (and as cod3_test_autojoin_frontend local:N asks), else the run ends with FAILED");

namespace {

constexpr uint32_t kVoiceSystem = 0x82A9ACB8;     // 0 until the voice and session system is up (menus_mp.cpp)
constexpr uint32_t kClientState = 0x82C2DAC8;     // 2 while the client plays in a match (session.cpp)
constexpr uint32_t kClientInMatch = 2;
constexpr uint32_t kClientNoMatch = 0;            // CL_Disconnect 0x8252CBA8 sets it; CL_MapLoading 0x8252E888 sets 1
constexpr uint32_t kMpLocalPlayers = 0x82BCC878;  // local players in the match (ultrawide.cpp)
constexpr uint32_t kMainRowTop = 244, kMainRowCursor = 248;  // MPMainMenuXBox: its A switches on the sum
constexpr uint32_t kMainRowSplitscreen = 2;       // 0 XBOX LIVE, 1 SYSTEM LINK, 2 SPLITSCREEN (FINDINGS-MPTEST C2)
constexpr uint32_t kJoinPaneState = 0x80;         // Splitscreen1st + 4 pane: 0 empty (C3; test_syslink_mp.cpp)
constexpr int32_t kPaneShown = 2, kPaneJoined = 3, kPaneReady = 4;  // r9: 0x823C1538 stores 3, 0x823C0740 stores 4
constexpr uint32_t kJoinPaneReady = 0xB4;         // Splitscreen1st + pane: the ready byte (0x823B7BD8)
constexpr int kPanes = 4;
constexpr double kTapS = 0.12;                    // a press's hold (pads.inc's; FINDINGS C1: at least 2 frames)
// The settle and retry intervals (the only fixed times): frames are counted too, so a stall never counts as waiting.
constexpr uint64_t kSettleFrames = 10, kRetryFrames = 20, kGapFrames = 3;
constexpr int64_t kGapMs = 300;                   // between two presses (FINDINGS C1: about 300 ms)
constexpr int64_t kSessionSettleMs = 2000;

uint64_t g_frames = 0;  // EachFrame calls (drawn frames), game thread

bool InMatch(uint8_t* base) { return g::ReadU32(base, kClientState) == kClientInMatch; }

// --- 1. the front end ------------------------------------------------------------------------------------------
enum class FeStep { kOff, kLeaving, kWaitSystem, kMainMenu, kJoin, kReady, kCreate, kWaitMatch, kDone, kFailed, kVoid };
const char* FeStepName(FeStep s) {
  switch (s) {
    case FeStep::kOff: return "off";
    case FeStep::kLeaving: return "leaving the match";
    case FeStep::kWaitSystem: return "waiting for the main menu and the voice and session system";
    case FeStep::kMainMenu: return "main menu";
    case FeStep::kJoin: return "split-screen join";
    case FeStep::kReady: return "split-screen ready";
    case FeStep::kCreate: return "create page";
    case FeStep::kWaitMatch: return "waiting for the match";
    case FeStep::kDone: return "done";
    case FeStep::kFailed: return "failed";
    case FeStep::kVoid: return "void";  // [autojoin-fe namecheck]
  }
  return "?";
}

struct FrontEnd {
  bool parsed = false;
  int want = 0;                 // N of local:N; 0: off
  FeStep step = FeStep::kOff;
  int64_t start_ms = 0;
  uint32_t page = 0;            // the front end's page object, and since when (ms, frame)
  std::string page_name;
  int64_t page_ms = 0;
  uint64_t page_frame = 0;
  bool waiting = false;         // a press made, its effect not seen yet
  std::string press_what;       // what it was, and the page's signature before it
  int press_pad = 0;
  std::string press_sig;
  int64_t press_ms = 0;
  uint64_t press_frame = 0;
  int retries = 0;
  int64_t ready_ms = 0;         // a gap after a press that worked
  uint64_t ready_frame = 0;
  int next_pad = 0;             // join / ready: the pad whose press is next
  int joined_before = 0;
  std::string route;            // for the session line
  size_t matches_before = 0;    // [mp-teamdeath] how many were hosted and left before this one
};
FrontEnd g_fe;

int WantedPlayers() {  // N of cod3_test_autojoin_frontend, 0 when off (or not understood); read once
  if (!g_fe.parsed) {
    g_fe.parsed = true;
    const std::string& v = REXCVAR_GET(cod3_test_autojoin_frontend);
    if (v.size() == 7 && v.rfind("local:", 0) == 0 && v[6] >= '1' && v[6] <= '4') {
      g_fe.want = v[6] - '0';
      g_fe.step = FeStep::kWaitSystem;
      g_fe.start_ms = SteadyMs();
      REXLOG_INFO("cod3mp: test autojoin: front end: local:{} (split screen, {} local player(s)), waiting for the "
                  "main menu", g_fe.want, g_fe.want);
    } else if (!v.empty()) {
      REXLOG_WARN("cod3mp: test autojoin: front end: \"{}\" not understood (local:1 .. local:4); off", v);
    }
  }
  return g_fe.want;
}

void FeFail(const std::string& why) {
  REXLOG_INFO("cod3mp: test autojoin: front end: FAILED after {:.1f} s at the {} step (page {}): {}; route so far: {}",
              double(SteadyMs() - g_fe.start_ms) / 1000.0, FeStepName(g_fe.step),
              g_fe.page_name.empty() ? std::string("(none)") : g_fe.page_name, why,
              g_fe.route.empty() ? std::string("(none)") : g_fe.route);
  g_fe.step = FeStep::kFailed;
  EndRun(kExitFailed, "front end: " + why);  // [rexglue-native thread2 autojoin] 2026-12-07: was a log line, then a run that never ended
}

// What a press on this page is judged by: the main menu's row, the join page's panes; other pages: nothing (the
// page itself changing is the press's effect).
std::string PageSignature(uint8_t* base, uint32_t page, const std::string& name, int* joined) {
  if (joined) *joined = 0;
  if (name == "MPMainMenuXBox")
    return "row " + std::to_string(g::ReadU32(base, page + kMainRowTop) + g::ReadU32(base, page + kMainRowCursor));
  if (name == "Splitscreen1st") {
    std::string s = "panes (state/ready)";
    for (int i = 0; i < kPanes; ++i) {
      const int32_t state = g::ReadS32(base, page + kJoinPaneState + 4 * uint32_t(i));
      const uint8_t ready = g::ReadU8(base, page + kJoinPaneReady + uint32_t(i));
      if ((state == kPaneJoined || state == kPaneReady) && joined) ++*joined;  // r9: 2 is shown, not joined
      s += fmt::format(" {}/{}", state, ready);
    }
    return s;
  }
  return {};
}

// [autojoin-fe namecheck] What A takes on these pages, by name (see the comment at the top of this block).
constexpr uint32_t kSlotA = 0x90;
constexpr uint32_t kMainItemIds = 0x825D4738;     // + 4 * row: the main menu's row ids (rows 0-4)
constexpr uint32_t kMainItemRows = 5;
constexpr uint32_t kMainList = 0x94;              // MPMainMenuXBox + 0x94: its list box (test_syslink: 148)
constexpr uint32_t kListShownRows = 4, kListCursor = 100, kShownRowSize = 16, kCellElements = 12;
constexpr uint32_t kTextString = 28;              // FEText: its String (characters at +12)
struct ConfirmName {
  const char* page;
  uint32_t a_handler;
  const char* item;  // the main menu's highlighted row id wanted; nullptr: the page and its A only
};
constexpr ConfirmName kConfirms[] = {
    {"MPMainMenuXBox", 0x823D2978, "MPFRONTEND_PLAY_SPLITSCREEN"},
    {"Splitscreen1st", 0x823D1308, nullptr},
    {"CreateLocalSessionMenu", 0x823D14B0, nullptr},
};

// The main menu's highlighted row as shown: the list box's shown row at its cursor, cell 0's FEText (test_syslink's
// PageItems read); "" when any pointer on the way is missing.
std::string ShownMainRowText(uint8_t* base, uint32_t page) {
  const uint32_t list = page + kMainList;
  const int32_t cursor = g::ReadS32(base, list + kListCursor);
  const uint32_t records = g::ReadU32(base, list + kListShownRows);
  if (cursor < 0 || cursor >= 16 || !Valid(records)) return {};
  const uint32_t cells = g::ReadU32(base, records + kShownRowSize * uint32_t(cursor));
  if (!Valid(cells) || g::ReadU32(base, cells) != 1) return {};
  const uint32_t elements = g::ReadU32(base, cells + kCellElements);
  const uint32_t text = Valid(elements) ? g::ReadU32(base, elements) : 0;
  const uint32_t string = Valid(text) ? g::ReadU32(base, text + kTextString) : 0;
  return Valid(string) ? GuestText(base, string) : std::string();
}

void FeVoid(const std::string& highlighted, const std::string& wanted) {
  REXLOG_INFO("cod3mp: test autojoin: front end: VOID: highlighted {}, wanted {} (after {:.1f} s at the {} step; "
              "nothing pressed; route so far: {})", highlighted, wanted, double(SteadyMs() - g_fe.start_ms) / 1000.0,
              FeStepName(g_fe.step), g_fe.route.empty() ? std::string("(none)") : g_fe.route);
  g_fe.step = FeStep::kVoid;
  EndRun(kExitVoid, "front end: VOID: highlighted " + highlighted + ", wanted " + wanted);  // [rexglue-native thread2 autojoin] 2026-12-07
}

// True when A on the open page takes what this step wants; otherwise VOID (logged) and false.
bool ConfirmTargetIsWanted(uint8_t* base, const char* wanted_page) {
  const uint32_t page = FrontEndPageObject(base);  // read again now, not the frame's copy
  const std::string name = page ? ClassName(base, page) : std::string();
  for (const ConfirmName& c : kConfirms) {
    if (std::string(wanted_page) != c.page) continue;
    const uint32_t handler = page ? g::VirtualSlot(base, page, kSlotA) : 0;
    if (name != c.page || handler != c.a_handler) {
      FeVoid(fmt::format("page {} (A {:08X})", name.empty() ? std::string("(none)") : name, handler),
             fmt::format("page {} (A {:08X})", c.page, c.a_handler));
      return false;
    }
    if (!c.item) return true;
    const uint32_t row = g::ReadU32(base, page + kMainRowTop) + g::ReadU32(base, page + kMainRowCursor);
    const uint32_t id_ptr = row < kMainItemRows ? g::ReadU32(base, kMainItemIds + 4 * row) : 0;
    const std::string id = Valid(id_ptr) ? g::ReadString(base, id_ptr, 64) : std::string();
    const std::string shown = ShownMainRowText(base, page);
    if (id != c.item) {
      FeVoid(fmt::format("row {} \"{}\" (shown \"{}\")", row, id.empty() ? "(no id)" : id, shown), c.item);
      return false;
    }
    REXLOG_INFO("cod3mp: test autojoin: front end: {}: highlighted row {} is {} (shown \"{}\"): A", name, row, id,
                shown);
    return true;
  }
  FeVoid("page " + name, std::string("a page this driver confirms on (") + wanted_page + ")");
  return false;
}

void FePress(uint8_t* base, int pad, const char* what, const std::string& why) {
  // [autojoin-fe namecheck] every confirm press is checked by name first
  if (std::string(what) == "A" && !ConfirmTargetIsWanted(base, g_fe.page_name.c_str())) return;
  g_fe.press_sig = PageSignature(base, g_fe.page, g_fe.page_name, nullptr);
  g_fe.press_what = what;
  g_fe.press_pad = pad;
  g_fe.press_ms = SteadyMs();
  g_fe.press_frame = g_frames;
  g_fe.waiting = true;
  const bool ok = cod3::ScriptedInputDriver::PressNow(pad, what, kTapS);
  REXLOG_INFO("cod3mp: test autojoin: front end: {}: pad {} {}{} ({}){}", g_fe.page_name, pad + 1, what,
              g_fe.retries ? fmt::format(" again (retry {})", g_fe.retries) : std::string(), why,
              g_fe.press_sig.empty() ? std::string() : ", before: " + g_fe.press_sig);
  if (!ok)
    FeFail(fmt::format("the scripted pad {} took no press (cod3_test_input needs \"pads={}\")", pad + 1, g_fe.want));
}

// [mp-teamdeath] 2026-12-22 cod3_test_autojoin_map: the create page's map list is put on that map, as LEFT and RIGHT do,
// before the page's A (0x823D14B0) reads the list's index and takes that entry of the map table (as
// cod3_test_syslink_map does on the system link page). False: the page has no such map, and the run has ended.
constexpr uint32_t kCreateMapList = 0xBC;   // CreateLocalSessionMenu + 0xBC: its map list
constexpr uint32_t kListIndex = 0x18;       // a list's chosen entry, u16
constexpr uint32_t kMapTable = 0x825D2240;  // the maps in the list's order; an entry's id is at + 1 (0xFF: the end)
constexpr uint32_t kMapStride = 0x72, kMapId = 1, kMapFile = 0x42;
constexpr uint32_t kMostMaps = 32;

// cod3_test_autojoin_map's entry for the match hosted next; the last one goes for all the matches after it.
std::string WantedMap() {
  const std::string& maps = REXCVAR_GET(cod3_test_autojoin_map);
  size_t start = 0;
  for (size_t match = 0; match < g_fe.matches_before; ++match) {
    const size_t comma = maps.find(',', start);
    if (comma == std::string::npos) break;
    start = comma + 1;
  }
  return maps.substr(start, maps.find(',', start) - start);
}

bool ChooseMap(uint8_t* base, uint32_t page) {
  const std::string wanted = WantedMap();
  if (wanted.empty()) return true;
  const uint32_t list = g::ReadU32(base, page + kCreateMapList);
  std::string known;
  for (uint32_t index = 0; Valid(list) && index < kMostMaps; ++index) {
    const uint32_t entry = kMapTable + index * kMapStride;
    if (g::ReadU8(base, entry + kMapId) == 0xFF) break;
    const std::string file = g::ReadString(base, entry + kMapFile, 16);
    if (file == wanted) {
      REXLOG_INFO("cod3mp: test autojoin: front end: CreateLocalSessionMenu: map list entry {} -> {} ({})",
                  g::ReadU16(base, list + kListIndex), index, file);
      g::WriteU16(base, list + kListIndex, uint16_t(index));
      return true;
    }
    known += (known.empty() ? "" : ", ") + file;
  }
  FeFail(fmt::format("the create page has no map \"{}\" (its maps: {})", wanted, known.empty() ? "none" : known));
  return false;
}

// [mp-teamdeath] 2026-12-22 cod3_test_autojoin_mode: the same for its list of game modes. Every mode starts its first
// round in a script of its own, so each one is a test of its own. False: there is no such mode, and the run has ended.
constexpr uint32_t kCreateModeList = 0xB8;  // CreateLocalSessionMenu + 0xB8: its list of game modes
constexpr const char* kCreateModes[] = {"war", "ctf", "scf", "hq", "tdm", "dm"};  // its entries, as 0x823FD238 names them

bool ChooseMode(uint8_t* base, uint32_t page) {
  const std::string& wanted = REXCVAR_GET(cod3_test_autojoin_mode);
  if (wanted.empty()) return true;
  const uint32_t list = g::ReadU32(base, page + kCreateModeList);
  const auto mode = std::find(std::begin(kCreateModes), std::end(kCreateModes), wanted);
  if (!Valid(list) || mode == std::end(kCreateModes)) {
    FeFail(fmt::format("the create page has no game mode \"{}\"", wanted));
    return false;
  }
  const uint16_t index = uint16_t(mode - std::begin(kCreateModes));
  REXLOG_INFO("cod3mp: test autojoin: front end: CreateLocalSessionMenu: mode list entry {} -> {} ({})",
              g::ReadU16(base, list + kListIndex), index, wanted);
  g::WriteU16(base, list + kListIndex, index);
  return true;
}

// [mp-teamdeath] 2026-12-22 Leaves the match and starts the front end driver again for the next one. It runs what a Yes
// in the pause menu's QUIT box runs (0x823A5440 -> 0x82528DE0), on the game's main thread like that press. With one local
// player that leaves the whole match; with more the game takes out only the player who quits, which isn't driven here.
constexpr uint32_t kQuitMatch = 0x82528DE0;  // (r3 the local player)

void LeaveMatch(uint8_t* base) {
  if (WantedPlayers() != 1 || g::ReadU32(base, kMpLocalPlayers) != 1)
    EndRun(kExitFailed, "the leave step needs one local player and cod3_test_autojoin_frontend local:1");
  FrontEnd next;
  next.parsed = true;
  next.want = g_fe.want;
  next.matches_before = g_fe.matches_before + 1;
  next.step = FeStep::kLeaving;
  next.start_ms = SteadyMs();
  g_fe = next;
  cod3::Engine::Get().QueueGuestTask([](PPCContext& ctx, uint8_t* guest_base) {
    g::Call call(ctx, guest_base);
    call.Invoke(kQuitMatch, {0});
  });
}

void FrontEndFrame(uint8_t* base) {
  if (WantedPlayers() == 0) return;
  if (g_fe.step == FeStep::kDone || g_fe.step == FeStep::kFailed || g_fe.step == FeStep::kVoid) return;
  const int64_t now = SteadyMs();
  const int64_t settle_ms = REXCVAR_GET(cod3_test_autojoin_settle_ms);
  const int64_t retry_ms = REXCVAR_GET(cod3_test_autojoin_retry_ms);
  if (now - g_fe.start_ms > int64_t(REXCVAR_GET(cod3_test_autojoin_frontend_timeout)) * 1000) {
    FeFail(g_fe.waiting ? fmt::format("pad {} {} changed nothing", g_fe.press_pad + 1, g_fe.press_what)
                        : std::string("the time limit (cod3_test_autojoin_frontend_timeout)"));
    return;
  }
  if (g_fe.step == FeStep::kLeaving) {
    if (InMatch(base)) return;
    g_fe.step = FeStep::kWaitSystem;
    REXLOG_INFO("cod3mp: test autojoin: front end: match {} left after {:.1f} s; waiting for the main menu",
                g_fe.matches_before, double(now - g_fe.start_ms) / 1000.0);
  }
  // The page, and whether it changed (a change is the effect of the last press, or the game's own step)
  const uint32_t page = FrontEndPageObject(base);
  const bool page_changed = page != g_fe.page;
  if (page_changed) {
    g_fe.page = page;
    g_fe.page_name = page ? ClassName(base, page) : std::string();
    g_fe.page_ms = now;
    g_fe.page_frame = g_frames;
    g_fe.retries = 0;
    if (g_fe.waiting && g_fe.step != FeStep::kWaitMatch) {
      g_fe.waiting = false;
      if (g_fe.step == FeStep::kReady) ++g_fe.next_pad;  // the last ready opened the next page
      g_fe.ready_ms = now + kGapMs;
      g_fe.ready_frame = g_frames + kGapFrames;
    }
  }
  if (g_fe.step == FeStep::kWaitMatch) {
    if (InMatch(base)) {  // the session line (part 2) says how many players; this part's work is done
      g_fe.route += " > match";
      g_fe.step = FeStep::kDone;
      REXLOG_INFO("cod3mp: test autojoin: front end: in the match after {:.1f} s; route: {}",
                  double(now - g_fe.start_ms) / 1000.0, g_fe.route);
    } else if (page && page_changed && g_fe.page_name != "CreateLocalSessionMenu") {
      FeFail("the front end showed " + g_fe.page_name + " instead of loading the match");
    } else if (page && g_fe.page_name == "CreateLocalSessionMenu" && now - g_fe.press_ms >= retry_ms &&
               g_frames - g_fe.press_frame >= kRetryFrames) {
      ++g_fe.retries;  // the create page still up: its A was not taken
      FePress(base, 0, "A", "create the session and load the map");
    }
    return;
  }
  if (InMatch(base)) {  // a match before the create page's A: started by something else (a console map)
    FeFail("a match started before the create page's A (a console map? devrun --level sends spmap)");
    return;
  }
  if (!page) return;                                // no page yet (the front end is loading)
  if (g::ReadU32(base, kVoiceSystem) == 0) return;  // FINDINGS C1: wait for the voice and session system
  if (g_fe.step == FeStep::kWaitSystem) {
    if (cod3::ScriptedInputDriver::LivePads() < g_fe.want) {
      FeFail(fmt::format("{} scripted pad(s), {} wanted (cod3_test_input \"pads={}\")",
                         cod3::ScriptedInputDriver::LivePads(), g_fe.want, g_fe.want));
      return;
    }
    g_fe.step = FeStep::kMainMenu;
  }
  // A press waiting for its effect: the page's signature changed (the page itself changing was handled above)
  int joined = 0;
  const std::string sig = PageSignature(base, page, g_fe.page_name, &joined);
  if (g_fe.waiting) {
    const bool effect = g_fe.step == FeStep::kJoin ? joined > g_fe.joined_before : sig != g_fe.press_sig;
    if (effect) {
      REXLOG_INFO("cod3mp: test autojoin: front end: {}: pad {} {} took effect after {} ms ({} frames): {}",
                  g_fe.page_name, g_fe.press_pad + 1, g_fe.press_what, now - g_fe.press_ms,
                  g_frames - g_fe.press_frame, sig);
      g_fe.waiting = false;
      g_fe.retries = 0;
      g_fe.ready_ms = now + kGapMs;
      g_fe.ready_frame = g_frames + kGapFrames;
      if (g_fe.step == FeStep::kReady) ++g_fe.next_pad;
    } else if (now - g_fe.press_ms >= retry_ms && g_frames - g_fe.press_frame >= kRetryFrames) {
      if (g_fe.step == FeStep::kJoin && sig != g_fe.press_sig) {
        // a pane changed without one more joined (signing in?): say so and wait, never press A again on it
        REXLOG_INFO("cod3mp: test autojoin: front end: Splitscreen1st: panes now {} without one more joined; waiting",
                    sig);
        g_fe.press_sig = sig;
        g_fe.press_ms = now;
        g_fe.press_frame = g_frames;
        return;
      }
      g_fe.waiting = false;
      ++g_fe.retries;  // pressed again below
    } else {
      return;
    }
  }
  // The page must have been open and drawn a while, and a gap since the last press that worked
  if (now - g_fe.page_ms < settle_ms || g_frames - g_fe.page_frame < kSettleFrames) return;
  if (now < g_fe.ready_ms || g_frames < g_fe.ready_frame) return;
  const std::string& name = g_fe.page_name;
  if (name == "MPMainMenuXBox") {
    if (g_fe.step != FeStep::kMainMenu) {  // back on the main menu (a B somewhere?): from the start
      g_fe.route += " > back to MPMainMenuXBox";
      g_fe.step = FeStep::kMainMenu;
    }
    const uint32_t row = g::ReadU32(base, page + kMainRowTop) + g::ReadU32(base, page + kMainRowCursor);
    if (row == kMainRowSplitscreen) {
      g_fe.route += g_fe.route.empty() ? "MPMainMenuXBox (row 2, A)" : " > MPMainMenuXBox (row 2, A)";
      FePress(base, 0, "A", "row 2 is SPLITSCREEN");
    } else if (row < 16) {
      FePress(base, 0, row < kMainRowSplitscreen ? "DOWN" : "UP", "moving to row 2, SPLITSCREEN");
    } else {
      FeFail(fmt::format("the main menu's row reads {}, not a row", row));
    }
    return;
  }
  if (name == "Splitscreen1st") {
    if (g_fe.step != FeStep::kJoin && g_fe.step != FeStep::kReady) {
      g_fe.step = FeStep::kJoin;
      g_fe.next_pad = 0;
      g_fe.route += " > Splitscreen1st";
      REXLOG_INFO("cod3mp: test autojoin: front end: Splitscreen1st: {} (joining pads 1 to {})", sig, g_fe.want);
    }
    if (g_fe.step == FeStep::kJoin) {
      if (joined > g_fe.want) {
        FeFail(fmt::format("{} panes joined, {} wanted (another controller joined?): {}", joined, g_fe.want, sig));
        return;
      }
      if (joined < g_fe.want) {
        // r9: the next pad to join is the first wanted pad whose own pane is shown (state 2; pane = pad, as
        // 0x823C5D30 reads it). A pad already in is never pressed again here: A on a joined pane readies it, and
        // with every joined pane ready the page would start the match with too few players. No wanted pane at 2
        // (its pad not connected yet): wait; the front end's time limit ends it.
        int pad = -1;
        for (int i = 0; i < g_fe.want && pad < 0; ++i)
          if (g::ReadS32(base, page + kJoinPaneState + 4 * uint32_t(i)) == kPaneShown) pad = i;
        if (pad < 0) return;
        g_fe.next_pad = pad;
        g_fe.joined_before = joined;
        FePress(base, g_fe.next_pad, "A", fmt::format("join: {} of {} in", joined, g_fe.want));
        return;
      }
      g_fe.step = FeStep::kReady;
      g_fe.next_pad = 0;
      g_fe.route += fmt::format(" (joined {}", joined);
      REXLOG_INFO("cod3mp: test autojoin: front end: Splitscreen1st: {} joined ({}); readying pads 1 to {}", joined,
                  sig, g_fe.want);
    }
    // r9: the ready step, the game's own start of the match. Each wanted pad whose pane is joined (3) presses A
    // again: 0x823C0740 sets its pane to 4, and the press that leaves no pane at 3 passes 0x823B7BD8, so 0x823BD888
    // moves the page system to CreateLocalSessionMenu (page 5 at mode 2); that page change is the last press's
    // effect. The pad is picked by its pane's state each time, so a retried press never readies another pane.
    int pad = -1, readied = 0;
    for (int i = 0; i < g_fe.want; ++i) {
      const int32_t state = g::ReadS32(base, page + kJoinPaneState + 4 * uint32_t(i));
      if (state == kPaneReady) ++readied;
      if (state == kPaneJoined && pad < 0) pad = i;
    }
    if (pad >= 0) {
      g_fe.next_pad = pad;
      if (readied + 1 == g_fe.want && g_fe.retries == 0) g_fe.route += fmt::format(", ready {})", g_fe.want);
      FePress(base, pad, "A", fmt::format("ready: player {} of {} (pane {} joined, {} ready)", pad + 1, g_fe.want,
                                          pad + 1, readied));
    } else if (readied < g_fe.want) {
      // a wanted pane left the joined state without being readied (a pad gone?): the panes say which
      FeFail(fmt::format("readying: {} of {} panes ready and no wanted pane joined: {}", readied, g_fe.want, sig));
    }
    // all readied and the page still here (the ready check 0x823B7BD8 refused: the +0xB4 bytes, shown in the
    // panes): the timeout ends it, with the panes in the FAILED line's route
    return;
  }
  if (name == "CreateLocalSessionMenu") {
    if (g_fe.step != FeStep::kCreate) {
      g_fe.step = FeStep::kCreate;
      g_fe.route += " > CreateLocalSessionMenu (A)";
    }
    if (!ChooseMap(base, page) || !ChooseMode(base, page)) return;  // [mp-teamdeath]
    FePress(base, 0, "A", "create the session and load the map");
    if (g_fe.step == FeStep::kCreate) g_fe.step = FeStep::kWaitMatch;  // its effect: the page goes, the match loads
    return;
  }
  // Another page (a message box's page, the after-match menu): no step of ours; the timeout ends it if it stays
}

// --- 2. the session reached, each level start -------------------------------------------------------------------
struct SessionWatch {
  uint32_t first_count = 0;  // [rexglue-native thread2 autojoin] 2026-12-07: local players at the first level start logged (0: none yet)
  uint32_t logged_level = 0;
  uint32_t level = 0;
  uint32_t count = 0xFFFFFFFF;
  int64_t since_ms = 0;
};
SessionWatch g_session;

int PeerLocalSlots(uint8_t* base) {  // the peer's local slot bytes below 24 (the reload trace's PeerSlots); -1: none
  const uint32_t mgr = Manager(base);
  if (!Valid(mgr)) return -1;
  int n = 0;
  for (uint32_t i = 0; i < 4; ++i) n += g::ReadU8(base, mgr + kManagerPeer + kPeerLocalSlots + i) < kPeerSlotCount;
  return n;
}

void SessionFrame(uint8_t* base) {
  const uint32_t level = g_level_starts.load(std::memory_order_relaxed);
  if (level == 0 || level == g_session.logged_level || !InMatch(base)) return;
  const int64_t now = SteadyMs();
  const uint32_t count = g::ReadU32(base, kMpLocalPlayers);
  if (count == 0 && cod3::mp_test::TeamGate::Get().Enabled()) return;  // nobody is in yet: the gate has a limit for that
  if (level != g_session.level || count != g_session.count) {
    g_session.level = level;
    g_session.count = count;
    g_session.since_ms = now;
    return;
  }
  if (now - g_session.since_ms < kSessionSettleMs) return;
  g_session.logged_level = level;
  const int want = WantedPlayers();
  REXLOG_INFO("cod3mp: test autojoin: session reached with {} local players (wanted {}); level start {}; the peer's "
              "local slots {}; front end route: {}", count, want ? std::to_string(want) : std::string("any"), level,
              PeerLocalSlots(base),
              want == 0                    ? std::string("none (cod3_test_autojoin_frontend off)")
              : g_fe.step == FeStep::kDone ? g_fe.route
                                           : std::string("not ours (") + FeStepName(g_fe.step) + "): " + g_fe.route);
  // [rexglue-native thread2 autojoin] 2026-12-07: rows P4/P5-*-m reached level start 2 with 4 local players after 1 at level start 1 (the
  // peer's local slots 0): the map command was sent from the split-screen lobby the row's timed pad presses had
  // opened, and the game made its own 4-player match. A test never asks for that; say so and stop.
  if (!REXCVAR_GET(cod3_test_autojoin_same_players)) return;
  if (want != 0 && count != uint32_t(want))
    EndRun(kExitFailed, fmt::format("level start {} has {} local players, cod3_test_autojoin_frontend asked for {} "
                                    "(the peer's local slots {})", level, count, want, PeerLocalSlots(base)));
  if (g_session.first_count == 0) {
    g_session.first_count = count;
  } else if (count != g_session.first_count) {
    EndRun(kExitFailed, fmt::format("level start {} has {} local players, the first had {} (the peer's local slots "
                                    "{}): the local players changed across a map change", level, count,
                                    g_session.first_count, PeerLocalSlots(base)));
  }
}

// --- 3. steps after every local player spawned ------------------------------------------------------------------
struct AfterSpawnStep {
  uint32_t event = 0;  // K
  double seconds = 0;
  std::string kind, rest;
  bool done = false;
};
constexpr size_t kMostSteps = 1024;  // four players' presses at every frame limit fit in one run
struct SpawnWatch {
  bool parsed = false;
  std::vector<AfterSpawnStep> steps;
  uint32_t armed_level = 0;  // the level start whose spawn is awaited (0: none)
  uint32_t seen_level = 0;
  int64_t all_since_ms = -1;
  uint64_t all_since_frame = 0;
  uint32_t events = 0;            // spawn events so far
  std::vector<int64_t> event_ms;  // when each happened
  // [rexglue-native thread2 autojoin] 2026-12-07 (AUTOJOIN.md)
  std::vector<uint32_t> event_level;      // the level start of each event (the match its steps belong to)
  std::vector<bool> event_cmd_sent;       // a cmd or leave step of that event was sent (it may have ended the match)
  int64_t progress_ms = -1;               // the last level start, spawn event or step sent (the timeout's clock)
};
SpawnWatch g_spawn;

void ParseAfterSpawn() {
  g_spawn.parsed = true;
  const std::string& all = REXCVAR_GET(cod3_test_after_spawn);
  size_t start = 0;
  while (start < all.size()) {
    size_t end = all.find('|', start);
    if (end == std::string::npos) end = all.size();
    const std::string text = all.substr(start, end - start);
    start = end + 1;
    if (text.empty()) continue;
    AfterSpawnStep step;
    const size_t a = text.find(':');
    const size_t b = a == std::string::npos ? a : text.find(':', a + 1);
    const size_t c = b == std::string::npos ? b : text.find(':', b + 1);
    bool ok = c != std::string::npos;
    if (ok) {
      const std::string k = text.substr(0, a), s = text.substr(a + 1, b - a - 1);
      char* tail_k = nullptr;
      char* tail_s = nullptr;
      const long event = std::strtol(k.c_str(), &tail_k, 10);
      step.seconds = std::strtod(s.c_str(), &tail_s);
      step.kind = text.substr(b + 1, c - b - 1);
      step.rest = text.substr(c + 1);
      ok = !k.empty() && *tail_k == '\0' && event >= 1 && event <= 64 && !s.empty() && *tail_s == '\0' &&
           std::isfinite(step.seconds) && step.seconds >= 0 && step.seconds < 3600 && !step.rest.empty() &&
           (step.kind == "cmd" || step.kind == "sdl" || step.kind == "pad" || step.kind == "ride" ||
            step.kind == "leave");
      step.event = uint32_t(event);
    }
    if (!ok || g_spawn.steps.size() >= kMostSteps) {
      REXLOG_WARN("cod3mp: test autojoin: after spawn: \"{}\" not understood (K:seconds:cmd|sdl|pad|ride|leave:...)",
                  text);
      continue;
    }
    g_spawn.steps.push_back(std::move(step));
  }
  if (!g_spawn.steps.empty())
    REXLOG_INFO("cod3mp: test autojoin: after spawn: {} step(s), each a time after every local player spawned",
                g_spawn.steps.size());
}

bool RunAfterSpawnStep(uint8_t* base, const AfterSpawnStep& step) {
  if (step.kind == "cmd") {  // as cod3_autoexec's steps (engine.cpp RunAutoexec), on the game's thread
    const std::string line = step.rest;
    cod3::Engine::Get().QueueGuestTask([line](PPCContext&, uint8_t*) {
      cod3::ui::GameConsole::Get().Submit(line, cod3::cheats::Source::kAutoexec);
    });
    return true;
  }
  if (step.kind == "leave") {
    LeaveMatch(base);
    return true;
  }
  if (step.kind == "sdl") return cod3::mp_test::QueueSdlTestEntry(step.rest);
  // [rexglue-native thread2 helper] 2026-12-01 ridetest: ride: pN:<target> (game/ride_test.cpp logs the rest)
  if (step.kind == "ride") {
    const std::string& t = step.rest;
    if (t.size() < 4 || t[0] != 'p' || t[1] < '1' || t[1] > '4' || t[2] != ':') return false;
    return cod3::ride_test::Start(t[1] - '1', t.substr(3));
  }
  // pad: pN:what[:hold]
  const std::string& r = step.rest;
  if (r.size() < 4 || r[0] != 'p' || r[1] < '1' || r[1] > '4' || r[2] != ':') return false;
  const std::string tail = r.substr(3);
  const size_t colon = tail.find(':');
  const double hold = colon == std::string::npos ? kTapS : std::strtod(tail.c_str() + colon + 1, nullptr);
  return cod3::ScriptedInputDriver::PressNow(r[1] - '1', tail.substr(0, colon), hold);
}

// [mp-teamspawn] 2026-12-15: in play means the game's own session state (gclient +0x784: 3 playing, 4 downed). No open page,
// no pause and a team were also true in the frame between the spawn page and the team page of a player still spectating.
bool SessionPlaying(uint8_t* base, int c) {
  const uint32_t table = g::ReadU32(base, kGentities);
  const uint32_t ent = Valid(table) ? g::ReadU32(base, table + 4 * uint32_t(c + 1)) : 0;
  const uint32_t gclient = Valid(ent) ? g::ReadU32(base, ent + 0x200) : 0;
  const uint32_t state = Valid(gclient) ? g::ReadU32(base, gclient + 0x784) : 0;
  return state == 3 || state == 4;
}

bool PlayerSpawned(uint8_t* base, int c) {
  if (!SessionPlaying(base, c)) return false;
  const uint32_t system = g::ReadU32(base, kMenuSystems + 4 * uint32_t(c));
  if (!Valid(system) || g::ReadU32(base, system + kMenuCurrent) != 0xFFFFFFFF) return false;
  if (g::ReadU8(base, kPauseFlags + uint32_t(c)) != 0) return false;
  const uint32_t team = TeamNow(base, c);
  return team == 1 || team == 2;
}

// [rexglue-native thread2 autojoin] 2026-12-07: each local player's spawn state for the FAILED line: page (-1 none), pause flag, team.
std::string PlayerStates(uint8_t* base, int players) {
  std::string s;
  for (int c = 0; c < players && c < kPlayers; ++c) {
    const uint32_t system = g::ReadU32(base, kMenuSystems + 4 * uint32_t(c));
    s += fmt::format("{}player {}: page {}, pause {}, team {}{}", c ? "; " : "", c + 1,
                     Valid(system) ? int32_t(g::ReadU32(base, system + kMenuCurrent)) : -2,
                     g::ReadU8(base, kPauseFlags + uint32_t(c)), TeamNow(base, c),
                     PlayerSpawned(base, c) ? " (spawned)" : "");
  }
  return s.empty() ? std::string("no local player") : s;
}

// [rexglue-native thread2 helper teamsel] 2026-12-08 (tests only, with cod3_test_autojoin set): one line per local
// player and level start when it is first in play, saying whether it ever left the team page; the asserts:
// cod3_test_autojoin_require_team_select (spawned before any team select: FAILED) and cod3_test_autojoin_idle_player
// (that player spawned at all: FAILED; still out of play 60 s after a level start: one line).
struct SpawnCheck {
  uint32_t level = 0;          // the level start these flags belong to
  bool spawned_logged = false;
  bool idle_logged = false;
  int64_t level_ms = 0;
};
SpawnCheck g_spawn_checks[kPlayers];
constexpr int64_t kIdleProofMs = 60000;

void SpawnChecks(uint8_t* base) {
  if (REXCVAR_GET(cod3_test_autojoin).empty() || !InMatch(base)) return;
  const uint32_t level = g_level_starts.load(std::memory_order_relaxed);
  const uint32_t count = g::ReadU32(base, kMpLocalPlayers);
  const int players = count >= 1 && count <= uint32_t(kPlayers) ? int(count) : 0;
  const int idle = REXCVAR_GET(cod3_test_autojoin_idle_player);
  const int64_t now = SteadyMs();
  for (int c = 0; c < players; ++c) {
    SpawnCheck& k = g_spawn_checks[c];
    if (k.level != level) k = SpawnCheck{level, false, false, now};
    const bool spawned = PlayerSpawned(base, c);
    if (c + 1 == idle) {
      if (spawned)
        EndRun(kExitFailed, fmt::format("idle player {} is in play without answering any page (level start {}; {})",
                                        c + 1, level, PlayerStates(base, players)));
      if (!k.idle_logged && now - k.level_ms >= kIdleProofMs) {
        k.idle_logged = true;
        REXLOG_INFO("cod3mp: test autojoin: idle player {} still out of play {} s after level start {} ({})", c + 1,
                    kIdleProofMs / 1000, level, PlayerStates(base, players));
      }
      continue;
    }
    if (!spawned || k.spawned_logged) continue;
    k.spawned_logged = true;
    REXLOG_INFO("cod3mp: test autojoin: spawn: player {} in play (level start {}, team {}; team select {})", c + 1,
                level, TeamNow(base, c), g_team_selected[c] ? "seen" : "NOT seen");
    if (!g_team_selected[c] && REXCVAR_GET(cod3_test_autojoin_require_team_select))
      EndRun(kExitFailed, fmt::format("player {} is in play but never left the team page (level start {}; {})", c + 1,
                                      level, PlayerStates(base, players)));
  }
}

void SpawnFrame(uint8_t* base) {
  if (!g_spawn.parsed) ParseAfterSpawn();
  if (g_spawn.steps.empty()) return;
  const int64_t now = SteadyMs();
  const uint32_t level = g_level_starts.load(std::memory_order_relaxed);
  if (g_spawn.progress_ms < 0) g_spawn.progress_ms = now;
  if (level != g_spawn.seen_level) {  // a level start: its spawn is awaited
    g_spawn.seen_level = level;
    g_spawn.armed_level = level;
    g_spawn.all_since_ms = -1;
    g_spawn.progress_ms = now;
  }
  if (g_spawn.armed_level != 0 && InMatch(base)) {
    const uint32_t count = g::ReadU32(base, kMpLocalPlayers);
    const int players = count >= 1 && count <= uint32_t(kPlayers) ? int(count) : 0;
    const int idle = REXCVAR_GET(cod3_test_autojoin_idle_player);  // [teamsel] the negative test's player is left out
    bool all = players > (idle >= 1 && idle <= players ? 1 : 0);   // and a match of only that player has no event
    for (int c = 0; all && c < players; ++c) all = c + 1 == idle || PlayerSpawned(base, c);
    if (!all) {
      g_spawn.all_since_ms = -1;
    } else if (g_spawn.all_since_ms < 0) {
      g_spawn.all_since_ms = now;
      g_spawn.all_since_frame = g_frames;
    } else if (now - g_spawn.all_since_ms >= REXCVAR_GET(cod3_test_spawn_settle_ms) &&
               g_frames - g_spawn.all_since_frame >= kSettleFrames) {
      ++g_spawn.events;
      g_spawn.event_ms.push_back(now);
      g_spawn.event_level.push_back(g_spawn.armed_level);
      g_spawn.event_cmd_sent.push_back(false);
      g_spawn.progress_ms = now;
      REXLOG_INFO("cod3mp: test autojoin: all {} local players spawned: spawn event {} (level start {})", players,
                  g_spawn.events, g_spawn.armed_level);
      g_spawn.armed_level = 0;
    }
  }
  bool pending = false;
  for (AfterSpawnStep& step : g_spawn.steps) {
    if (step.done) continue;
    pending = true;
    if (step.event > g_spawn.events) continue;
    if (now - g_spawn.event_ms[step.event - 1] < int64_t(step.seconds * 1000.0)) continue;
    step.done = true;
    // [rexglue-native thread2 autojoin] 2026-12-07: a step belongs to the match of its spawn event. Rows P4/P5-*-m left that match 6 s in (pad 2's
    // first input in a one-player match), the row's timed pad presses then opened the split-screen lobby, and this
    // step's "spmap" was sent from there: the game's own 4-player match, whose players 2-4 never spawn. Once that
    // match is gone (not in a match, or another level start) a step can't do what it was written for: after a map
    // change this test sent itself the event's later steps are dropped; otherwise the run ends here.
    const uint32_t i = step.event - 1;
    const bool same_match = InMatch(base) && level == g_spawn.event_level[i];
    if (!same_match) {
      if (g_spawn.event_cmd_sent[i]) {
        REXLOG_INFO("cod3mp: test autojoin: after spawn {} + {} s: {} {} dropped: the event's own step already "
                    "ended the match", step.event, step.seconds, step.kind, step.rest);
        continue;
      }
      EndRun(kExitFailed, fmt::format("after spawn {} + {} s: {} {} not sent: the match of spawn event {} (level start "
                                      "{}) is gone (now level start {}, {}); nothing the test did ended it",
                                      step.event, step.seconds, step.kind, step.rest, step.event,
                                      g_spawn.event_level[i], level, InMatch(base) ? "in a match" : "not in a match"));
    }
    if (step.kind == "cmd" || step.kind == "leave") g_spawn.event_cmd_sent[i] = true;
    g_spawn.progress_ms = now;
    const bool ok = RunAfterSpawnStep(base, step);
    REXLOG_INFO("cod3mp: test autojoin: after spawn {} + {} s: {} {}{}", step.event, step.seconds, step.kind,
                step.rest, ok ? "" : " (NOT SENT: no scripted pad, no such SDL entry, or the driver is missing)");
  }
  // [rexglue-native thread2 autojoin] 2026-12-07: the wait has a limit. Steps still to run and no level start, spawn event or step for
  // cod3_test_spawn_timeout seconds: the spawn (or the map load) can't come; say what each player is doing and stop.
  const int64_t limit_s = REXCVAR_GET(cod3_test_spawn_timeout);
  if (pending && limit_s > 0 && now - g_spawn.progress_ms > limit_s * 1000) {
    const uint32_t count = g::ReadU32(base, kMpLocalPlayers);
    const int players = count <= uint32_t(kPlayers) ? int(count) : kPlayers;
    EndRun(kExitFailed, fmt::format("no spawn event {} in {} s (cod3_test_spawn_timeout): level start {}, {}; {} local "
                                    "players (0x82BCC878), the peer's local slots {}; {}",
                                    g_spawn.events + 1, limit_s, level, InMatch(base) ? "in a match" : "not in a match",
                                    count, PeerLocalSlots(base), PlayerStates(base, players)));
  }
}

}  // namespace

namespace cod3::mp_test {

int64_t TestClockMs() { return SteadyMs(); }

void EndTestProcess(int code) {
  rex::FlushLogging();
#ifdef _WIN32
  TerminateProcess(GetCurrentProcess(), UINT(code));
#endif
  std::_Exit(code);
}

uint32_t MenuRouteDrawBegin(uint8_t* base, uint32_t system) {
  const uint32_t outer = t_route_system;
  if (!REXCVAR_GET(cod3_test_autojoin).empty() && Valid(system)) {  // src3: autojoin's settle time counts draws
    const uint32_t client = g::ReadU32(base, system + kSystemClient);
    if (client < uint32_t(kPlayers)) g_drawn_ms[client].store(SteadyMs(), std::memory_order_relaxed);
  }
  if (!REXCVAR_GET(cod3_debug_menu_route)) return outer;
  t_route_system = system;
  RouteLine(base, system, "draw");
  return outer;
}

void MenuRouteDrawEnd(uint32_t outer) { t_route_system = outer; }

void MenuRouteText(uint8_t* base, uint32_t text) {
  if (!REXCVAR_GET(cod3_debug_menu_route) || !Valid(text)) return;
  const uint32_t system = t_route_system;
  if (!Valid(system) || g::ReadU32(base, system + kMenuCurrent) != kPageSpawn) return;
  const uint32_t pages = g::ReadU32(base, system + kMenuPages);
  const uint32_t page = Valid(pages) ? g::ReadU32(base, pages + 4 * kPageSpawn) : 0;
  if (!Valid(page) || g::ReadU32(base, page) != kSpawnVtable) return;
  if (GuestText(base, g::ReadU32(base, text + kTextName)) != "text_line_04") return;
  const uint32_t client = g::ReadU32(base, system + kSystemClient);
  if (!RouteDue(client, 2)) return;
  const uint32_t active = g::ReadU32(base, kActiveClient);
  const uint8_t visible = g::ReadU8(base, text + kTextVisible);
  REXLOG_INFO("cod3mp: menu route: spawn page text_line_04 {:08X} of the system {:08X} (client {}, active client {}"
              "{}): +0x10 {:02X} ({}), +0x6C {:08X}, words \"{}\"", text, system, client, active,
              client == active ? "" : ", differs", visible, visible & 0x04 ? "visible" : "hidden",
              g::ReadU32(base, text + kTextFlags), GuestText(base, g::ReadU32(base, text + kTextWords)));
}

// [rexglue-native thread2] 2026-12-01 src3 (cod3_debug_menu_route, debug, off): every button event the menus get,
// uncapped (INPUT-AND-PROMPT.md 3.1). FEMenuSystem::HandleButton (cod3mp 0x824D5A08; r3 the system, r4 the button
// code: the generated code keeps it in r29, compares it with 128 and switches on code - 1 over 0..63; r5 the player,
// passed on as r4 to the system's +140 and the page's +176). Called first in pc_menu.cpp's hook (FEMenuSystem__vfunc_17,
// the alias of FEMenuSystem__HandleButton in mp_aliases.h), which then calls the original.
void MenuRouteButton(uint8_t* base, uint32_t system, uint32_t code, uint32_t player) {
  if (!REXCVAR_GET(cod3_debug_menu_route)) return;
  const bool in_match = Valid(system) && g::ReadU32(base, system) == kInGameSystemVtable;
  REXLOG_INFO("cod3mp: menu route: button {} (0x{:X}) player {} to the system {:08X}{}: its client (+0x30) {}, the "
              "active client (*0x82BCBE9C) {}, its page (+0x1C) {}, com_frameTime {}, frame {}, {} ms", code, code,
              int32_t(player), system, in_match ? " (in-match)" : "",
              in_match ? int64_t(g::ReadU32(base, system + kSystemClient)) : int64_t(-1),
              g::ReadU32(base, kActiveClient), Valid(system) ? int32_t(g::ReadU32(base, system + kMenuCurrent)) : -1,
              g::ReadS32(base, kComFrameTime), g::ReadU32(base, kMenuFrameCount), SteadyMs());
}

// [rexglue-native thread2] 2026-12-01 src3: a keyboard or mouse press our menu code sent (pc_menu.cpp Press), with
// the client the menu read it as (`player`, the system's own player call), and whether the page changed.
void MenuRoutePress(uint8_t* base, uint32_t system, uint32_t code, uint32_t player, const char* source,
                    uint32_t page_before, uint32_t page_after, int32_t id_before) {
  if (!REXCVAR_GET(cod3_debug_menu_route) || !Valid(system)) return;
  const bool in_match = g::ReadU32(base, system) == kInGameSystemVtable;
  const int32_t id_after = int32_t(g::ReadU32(base, system + kMenuCurrent));
  REXLOG_INFO("cod3mp: menu route: {} press {} read as player {} by the system {:08X}{} (its client {}, active "
              "client {}): page {:08X} -> {:08X}, +0x1C {} -> {}: {}", source, code, int32_t(player), system,
              in_match ? " (in-match)" : "",
              in_match ? int64_t(g::ReadU32(base, system + kSystemClient)) : int64_t(-1),
              g::ReadU32(base, kActiveClient), page_before, page_after, id_before, id_after,
              page_before != page_after || id_before != id_after ? "page changed" : "same page");
}

void EachFrame(uint8_t* base) {
  SyslinkFrame(base);  // [claude-9b-think] 2026-11-02 UNTESTED tests: cod3_test_syslink (test_syslink_mp.cpp)
  // [rexglue-native thread2] 2026-12-01 autojoin-fe (tests only, off unless their switches are set)
  ++g_frames;
  FrontEndFrame(base);
  if (WantedPlayers() != 0 || !REXCVAR_GET(cod3_test_autojoin).empty()) SessionFrame(base);
  SpawnFrame(base);
  SpawnChecks(base);  // [teamsel]
  if (InMatch(base))  // [mp-teamspawn]
    TeamGate::Get().Frame(base, g_level_starts.load(std::memory_order_relaxed),
                          int(std::min(g::ReadU32(base, kMpLocalPlayers), uint32_t(kPlayers))));
  else if (g::ReadU32(base, kClientState) == kClientNoMatch)  // [mp-teamdeath]
    TeamGate::Get().OutOfMatch();
  if (!REXCVAR_GET(cod3_debug_menu_pages)) return;
  Trace(base, 0, FrontEndPageObject(base), "front end page");
  for (int i = 0; i < 4; ++i) {
    static const char* kBox[4] = {"message box 1", "message box 2", "message box 3", "message box 4"};
    Trace(base, 1 + i, g::ReadU32(base, kFeManager + kFeMessageBoxes + 4 * i), kBox[i]);
  }
  for (int c = 0; c < 4; ++c) {
    static const char* kPlayer[4] = {"player 1's in-match menus", "player 2's in-match menus",
                                     "player 3's in-match menus", "player 4's in-match menus"};
    Trace(base, 5 + c, g::ReadU32(base, kFeManager + kFeInMatch + 4 * c), kPlayer[c]);
  }
}

}  // namespace cod3::mp_test
