// cod3mp: [rexglue-native thread2 helper mp-nosession] 2026-12-01 DRAFT v3 (paper only; not built, not run, not landed).
//
// A match started by the "map" / "spmap" / "devmap" command (SV_Map_f 0x825368B8) from the console, a bind,
// cod3_autoexec or F2's console gets the session the lobby gives every match, when it has none.
//
// Why (helpers/mp-nosession/README.md): the console starts every match through its lobby, whose CREATE runs the
// session start 0x823FB048(1, 1) and only then "spmap" (0x823FD4F8 -> 0x823FD238). The console's own leave
// (0x823FBA08 -> 0x823FB698) reads *0x82BCCAC0 + 0xAE18 with no test: in the shipped game a match always has the
// MPPlayerManager. A map command typed on PC skips the session start, so the match has none, and every leave of it
// reads guest 0xAE58 (null + 0xAE18 + 0x40): the pause menu's QUIT (docs/MULTIPLAYER.md, known problems), the
// network error countdown (0x8250BD98 -> 0x823FBA08; run wfmp4), the rotation's exitgame (0x823FD238).
//
// What 0x823FB048 is, instruction by instruction (generated sub_823FB048; D 823F0000.c), and what is called here:
//   0x823FB054..60  0x82BCCAE3 = 0, 0x82BCCAE2 = 0 (the host-lost marks)          done here
//   0x823FB068..9C  a 0x50-byte session settings object: 0x821AD880(0x50), its
//                   constructor 0x823D5F58, one reference (+4), kept in a stack slot done here
//   0x823FB0A8      0x823F4078(1): the SEVEN MATCH RULES from the lobby's block   NOT called here (below)
//   0x823FB0B4      0x823DBE70(1, 1): network up, the MPPlayerManager made
//                   (via 0x823DBE00 -> 0x82406C70), holder+0x40 = (mode == 0)    called here
//   0x823FB0F8      0x823FAD70(manager, &settings, mode 0x825D5180): the session  called here
//   0x823FB118..30  Live only: 0x823CA3F0 when holder+0x35 == 0 and
//                   *(manager + 0x139D0) + 0x1C8 != 0                            the same test here
//   0x823FB13C      0x823DBBB8: the lobby's map rotation copied to its "current"
//                   block (0x82680CA8 -> 0x82680D58) and the next map picked      called here
//   0x823FB148      0x82BCCAE0 = 1 (in a session's match; 0x823FBA08 clears it)    done here
//   0x823FB14C      0x820DB148(&slot): the settings reference released            called here
// The match rules are a separate call (0x823F4078, its own function, called before the network step), not part of
// the session start; so the session is made with the start's own steps in its own order, minus that one call, and
// the console user's mp_friendlyfire, mp_teambalance, mp_lastmanstanding, mp_scorelimit, mp_roundlimit,
// mp_timelimit and mp_respawntime are never touched (no save and restore needed).
//
// The mode (0x825D5180: 0 system link, 1 Xbox Live, 2 split screen; 0x823D2978's rows) is set to 2 first, the value
// the main menu's SPLITSCREEN row writes: a match started this way was always one only this PC plays, and at mode 2
// 0x823DBE70 clears holder+0x40 and 0x823FAD70 returns before the Demonware advertise (no network needed).
// If the session can't be made, the match goes on without one as before, with holder+0x40 cleared (a mode-2 match's
// value, so the countdown, whose leave needs a session, isn't opened). SV_Map_f keeps holder+0x40 across its run.
//
// Local players (split screen 1 to 4): the session's refill (0x82407538, after StartRound) brings in the local
// players of the table 0x82C7A324 (+0 pad, +4 state 2 = playing; 0xC88 per player). The lobby fills that table on
// the Splitscreen1st page (FE page 4, vtable 0x8207EA5C). A pad's A there goes to the page's handler 0x823C5D30
// (r3 page, r4 pad; generated sub_823C5D30), which only picks a step by the pad's pane state page+0x80+4*pad:
//   state 2      -> 0x823C1538(page, pad)                  join: the pane to 3
//   state 3 or 4 -> 0x823C0740(page, pad), 0x823BD888(page)  ready: the pane to 4; then, when the ready check
//                   0x823B7BD8(page) passes (no pane at 3, and fewer ready panes with +0xB4+i == 1 than ready
//                   panes), the table from the ready panes, the input object's per-pad bytes (0x820F9CA8()
//                   +0x1D..+0x20), 0x82BCCB04..07, 0x82524128(), 0x825219F0(-1), and the page system's move
//                   (page+8, vtable +0x28) to page 5 at mode 2
//   other        -> nothing
// Option 3 calls those steps directly, in that order: every connected pad's join first (each pad's first A), then
// every pad's ready (its second A). What the steps read, and so all option 3 checks:
//   - page = front end (*0x82C6B218) +4 [4], its vtable 0x8207EA5C (the page list's count, front end +16, > 4);
//   - page+0x48, its panel: 0x823C1538 and 0x823C0740 pass it to Panel__FindElement / 0x824EE308 untested;
//   - page+0x90+4*pad and page+0xA0+4*pad, the pad's two pane widgets: both steps call their vtable +0x3C untested;
//   - page+0x80+4*pad, the pane state: 2 for the join, 3 or 4 for the ready (the handler's own test);
//   - page+8, the page's menu system: 0x823BD888 calls its vtable +0x28 untested;
//   - page+0xB4..+0xB7 (bytes, 0x823B7BD8) and the mode 0x825D5180 (2 here; at 1 0x823C1538 would take its
//     Xbox Live sign-in branch, which is never reached) are plain values, nothing to check;
//   - the pad is connected (byte 0x82A874EC + 0x38 * pad == 1, FINDINGS-MPTEST C6): a press needs a pad.
//
// Option 4: SPLITSCREEN was never opened (the panel at page+0x48 is not built), so option 3 can't run. The main menu's
// SPLITSCREEN row does two things (0x823D2978 case 2): mode = 2, then its page system's vtable +0x28 with 4 (go to
// page 4); the page's panel is built when the front end opens it, not inside that call. So option 4 does the same
// two things, holds the map command back (SV_Map_f is not run), waits on the guest main thread, frame by frame
// (Engine::QueueGuestTask), until the page's panel is built (at most 2 s of real time, whatever the frame rate),
// then queues the same command again; that second SV_Map_f finds the page loaded and goes on as option 3. Only when
// the front end shows the main menu (its open page's vtable 0x8207E95C, MPMainMenuXBox), as that row's press needs.
//
// Proof switch (proof builds only): cod3mp_debug_map_session
//   0 = as before (no session: reproduces the crash)
//   1 = the session, as above (default)
//   2 = only holder+0x40 cleared (the narrow variant, for comparison: stops the countdown, not QUIT)
//   3 = 1, after the split-screen page's own join and ready steps for each connected pad
//   4 = 3, and when the page was never opened, the main menu's own move to it first (one deferral of the command)
//
// The session is made inside SV_Map_f and the level loads in the same call, so the level can be up before the session
// has taken in this PC's players. That is right: round_start_mp.cpp makes the match's first round wait for them, however
// the match was started. (From 12-08 to 12-22 the command itself was held back for it here, for 3 s at most.)

#include <cctype>
#include <chrono>
#include <cstdint>
#include <memory>
#include <string>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

#include "game/engine.h"
#include "game/guest.h"

// [proof build only, removed at landing]
REXCVAR_DEFINE_INT32(cod3mp_debug_map_session, 1, "cod3/Debug",
                     "Proof runs: a map command with no lobby session: 0 as before (no session), 1 the session is "
                     "made with the lobby's own steps (the fix), 2 only the network-game flag is cleared, 3 as 1 "
                     "after each connected pad's join and ready on the split-screen page, 4 as 3 with the main "
                     "menu's move to that page first when it was never opened")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [end proof build only]

namespace cod3::mp {

namespace {

namespace g = cod3::guest;

constexpr uint32_t kNetHolderPtr = 0x82BCCAC0;    // the network holder; its +0 the MPPlayerManager, 0 = no session
constexpr uint32_t kHolderLive = 0x35;            // byte: 0x823FB048 tests it before the Live-only step
constexpr uint32_t kHolderNetworkGame = 0x40;     // byte: this match needs the network (0x82406C70's link check)
constexpr uint32_t kNetworkMode = 0x825D5180;     // 0 system link, 1 Xbox Live, 2 split screen (0x823D2978)
constexpr uint32_t kModeSplitScreen = 2;
constexpr uint32_t kHostLostA = 0x82BCCAE3, kHostLostB = 0x82BCCAE2;  // 0x823FB048 clears both first
constexpr uint32_t kInSessionMatch = 0x82BCCAE0;  // 0x823FB048 sets it last; 0x823FBA08 clears it

// The session start's own steps (0x823FB048), in its order.
constexpr uint32_t kAllocate = 0x821AD880;          // (size) -> memory
constexpr uint32_t kSettingsCtor = 0x823D5F58;      // (memory) -> the settings object
constexpr uint32_t kSettingsSize = 0x50;
constexpr uint32_t kRefCount = 4;                   // the object's reference count
constexpr uint32_t kNetworkStart = 0x823DBE70;      // (1, 1) -> bool: network up, the manager made, holder+0x40
constexpr uint32_t kCreateSession = 0x823FAD70;     // (manager, &settings, mode) -> bool
constexpr uint32_t kManagerLiveInfo = 0x139D0, kLiveInfoPending = 0x1C8;
constexpr uint32_t kLiveStep = 0x823CA3F0;          // Live only
constexpr uint32_t kRotationCopy = 0x823DBBB8;      // the lobby rotation's "current" copy
constexpr uint32_t kRelease = 0x820DB148;           // (&reference)

constexpr uint32_t kManagerSession = 0xAE18;        // the manager's bdSession
constexpr uint32_t kSessionState = 0x40;            // bdSession state (0x821BF5C0 returns it); 0 = none

// Options 3 and 4: the Splitscreen1st page (claude-9b-think/FINDINGS-MPTEST.md C3, C5, C6; D 823B0000.c,
// 823C0000.c; generated sub_823C5D30, sub_823BD888).
constexpr uint32_t kFrontEndPtr = 0x82C6B218;       // the front end's menu system (g_FEManager + 28)
constexpr uint32_t kSystemPages = 4, kSystemPageCount = 16, kSystemOpenPage = 28;
constexpr uint32_t kSplitScreenPage = 4, kSplitScreenVtable = 0x8207EA5C;
constexpr uint32_t kMainMenuVtable = 0x8207E95C;    // MPMainMenuXBox
constexpr uint32_t kSystemGoToSlot = 0x28;          // a menu system's vtable +0x28: (system, page) go to that page
constexpr uint32_t kPageSystem = 8;                 // a page's menu system
constexpr uint32_t kPagePanel = 0x48;               // its panel
constexpr uint32_t kPaneState = 0x80;               // + 4 * pad: 0 empty, 2 shown, 3 joined, 4 ready
constexpr uint32_t kPaneWidgetA = 0x90, kPaneWidgetB = 0xA0;  // + 4 * pad: vtable +0x3C called untested
constexpr uint32_t kJoin = 0x823C1538;              // (page, pad)
constexpr uint32_t kReady = 0x823C0740;             // (page, pad)
constexpr uint32_t kReadyAll = 0x823BD888;          // (page)
constexpr uint32_t kPadConnected = 0x82A874EC, kPadConnectedStride = 0x38;  // byte, 1 = connected (0x820F9E38)
constexpr uint32_t kLocalPlayers = 0x82C7A324, kLocalPlayerStride = 0xC88;  // +0 pad, +4 state (2 = playing)
constexpr int kPads = 4;
constexpr auto kPageWait = std::chrono::seconds(2);  // option 4: how long the page's panel is waited for

bool Valid(uint32_t p) { return p >= 0x10000 && p < 0xC0000000u && (p & 3) == 0; }
bool ValidObject(uint8_t* base, uint32_t p) { return Valid(p) && Valid(g::ReadU32(base, p)); }

// The split-screen page, or 0 (the front end, its page list and the page's class checked).
uint32_t SplitScreenPage(uint8_t* base) {
  const uint32_t fe = g::ReadU32(base, kFrontEndPtr);
  if (!Valid(fe)) return 0;
  const uint32_t pages = g::ReadU32(base, fe + kSystemPages);
  if (!Valid(pages) || g::ReadU32(base, fe + kSystemPageCount) <= kSplitScreenPage) return 0;
  const uint32_t page = g::ReadU32(base, pages + 4 * kSplitScreenPage);
  return Valid(page) && g::ReadU32(base, page) == kSplitScreenVtable ? page : 0;
}

bool PanelBuilt(uint8_t* base, uint32_t page) { return page != 0 && ValidObject(base, g::ReadU32(base, page + kPagePanel)); }

// What a pad's steps read on the page (the list at the top), for one pad.
bool PaneUsable(uint8_t* base, uint32_t page, int pad) {
  return g::ReadU8(base, kPadConnected + kPadConnectedStride * pad) == 1 &&
         ValidObject(base, g::ReadU32(base, page + kPaneWidgetA + 4 * pad)) &&
         ValidObject(base, g::ReadU32(base, page + kPaneWidgetB + 4 * pad));
}

// Option 3: the page's own join, then its own ready, for each connected pad, as 0x823C5D30 picks them.
std::string JoinPadsOnSplitScreenPage(PPCContext& ctx, uint8_t* base) {
  const uint32_t page = SplitScreenPage(base);
  if (page == 0) return " no split-screen page";
  if (!PanelBuilt(base, page)) return " split-screen page not loaded";
  if (!ValidObject(base, g::ReadU32(base, page + kPageSystem))) return " split-screen page has no menu system";
  std::string out;
  for (int pad = 0; pad < kPads; ++pad) {  // each pad's first A
    if (!PaneUsable(base, page, pad) || g::ReadU32(base, page + kPaneState + 4 * pad) != 2) continue;
    g::Call call(ctx, base);
    call.Invoke(kJoin, {page, static_cast<uint64_t>(pad)});
    out += " pad " + std::to_string(pad) + " joined;";
  }
  for (int pad = 0; pad < kPads; ++pad) {  // each pad's second A
    const uint32_t state = g::ReadU32(base, page + kPaneState + 4 * pad);
    if (!PaneUsable(base, page, pad) || (state != 3 && state != 4)) continue;
    g::Call call(ctx, base);
    call.Invoke(kReady, {page, static_cast<uint64_t>(pad)});
    call.Invoke(kReadyAll, {page});
    out += " pad " + std::to_string(pad) + " ready;";
  }
  for (int player = 0; player < kPads; ++player) {
    const uint32_t entry = kLocalPlayers + kLocalPlayerStride * player;
    out += " player " + std::to_string(player + 1) + ": pad " + std::to_string(g::ReadS32(base, entry)) +
           " state " + std::to_string(g::ReadU32(base, entry + 4)) + ";";
  }
  return out;
}

// Option 4: the map command's words (Cmd_ArgvBuffer 0x82484E80, as command_guard_mp.cpp reads them).
constexpr uint32_t kCmdArgvBuffer = 0x82484E80, kArgBytes = 256;
std::string CommandLine(PPCContext& ctx, uint8_t* base) {
  std::string line;
  for (uint32_t i = 0; i < 4; ++i) {
    g::Call call(ctx, base);
    const uint32_t buffer = call.PushString(std::string(kArgBytes - 1, ' '));
    call.Invoke(kCmdArgvBuffer, {i, buffer, kArgBytes});
    const std::string word = g::ReadString(base, buffer, kArgBytes - 1);
    if (word.empty()) break;
    for (char ch : word)  // a map command's words: letters, digits, _ - . only (nothing else is run again)
      if (!(std::isalnum(static_cast<unsigned char>(ch)) || ch == '_' || ch == '-' || ch == '.')) return {};
    if (!line.empty()) line += ' ';
    line += word;
  }
  return line;
}

// Option 4, frame by frame on the guest main thread: once the page's panel is built (or the wait is over), the
// held command runs again.
void WaitForSplitScreenPage(std::shared_ptr<const std::string> line, std::chrono::steady_clock::time_point until) {
  Engine::Get().QueueGuestTask([line, until](PPCContext& ctx, uint8_t* base) {
    const bool built = PanelBuilt(base, SplitScreenPage(base));
    if (!built && std::chrono::steady_clock::now() < until) {
      WaitForSplitScreenPage(line, until);
      return;
    }
    REXLOG_INFO("cod3mp: map command without a session (proof 4): split-screen page {}; '{}' runs again",
                built ? "loaded" : "still not loaded after 2 s", *line);
    Engine::CbufAddText(ctx, base, *line + "\n");
  });
}

// Option 4: the main menu's SPLITSCREEN move (0x823D2978 case 2), then the command held back. False when it can't.
bool MoveToSplitScreenPageFirst(PPCContext& ctx, uint8_t* base) {
  const uint32_t fe = g::ReadU32(base, kFrontEndPtr);
  const uint32_t page = SplitScreenPage(base);
  if (page == 0 || PanelBuilt(base, page) || !ValidObject(base, fe)) return false;
  const uint32_t pages = g::ReadU32(base, fe + kSystemPages);
  const int32_t open = g::ReadS32(base, fe + kSystemOpenPage);
  if (open < 0 || static_cast<uint32_t>(open) >= g::ReadU32(base, fe + kSystemPageCount)) return false;
  const uint32_t open_page = g::ReadU32(base, pages + 4 * static_cast<uint32_t>(open));
  if (!Valid(open_page) || g::ReadU32(base, open_page) != kMainMenuVtable) return false;  // only from the main menu
  const uint32_t system = g::ReadU32(base, open_page + kPageSystem);  // the row's own `this->system`
  if (!ValidObject(base, system)) return false;
  const std::string line = CommandLine(ctx, base);
  if (line.empty()) return false;
  g::WriteU32(base, 0x825D5180, 2);  // the row's mode write (0x823D2978 case 2), then its move
  {
    g::Call call(ctx, base);
    call.Invoke(g::VirtualSlot(base, system, kSystemGoToSlot), {system, kSplitScreenPage});
  }
  REXLOG_INFO("cod3mp: map command without a session (proof 4): the main menu's move to the split-screen page "
              "first; '{}' waits for its panel", line);
  WaitForSplitScreenPage(std::make_shared<const std::string>(line), std::chrono::steady_clock::now() + kPageWait);
  return true;
}

// 0x823FB048's steps except 0x823F4078 (see the top). True when the session was made.
bool StartSessionWithoutLobbyRules(PPCContext& ctx, uint8_t* base, uint32_t holder) {
  g::WriteU8(base, kHostLostA, 0);
  g::WriteU8(base, kHostLostB, 0);
  g::Call call(ctx, base);
  // The settings reference's stack slot (0x823FB048's 80(r1)), below the caller's frame; Invoke reserves the
  // callee's frame below it.
  auto& c = call.ctx();
  c.r1.u32 = (c.r1.u32 - 0x10) & ~0xFu;
  const uint32_t slot = c.r1.u32;
  uint32_t settings = static_cast<uint32_t>(call.Invoke(kAllocate, {kSettingsSize}));
  if (settings != 0) settings = static_cast<uint32_t>(call.Invoke(kSettingsCtor, {settings}));
  g::WriteU32(base, slot, settings);
  if (settings != 0) g::WriteU32(base, settings + kRefCount, g::ReadU32(base, settings + kRefCount) + 1);

  bool made = (call.Invoke(kNetworkStart, {1, 1}) & 0xFF) != 0;
  if (made) {
    const uint32_t manager = g::ReadU32(base, holder);
    made = Valid(manager) &&
           (call.Invoke(kCreateSession, {manager, slot, g::ReadU32(base, kNetworkMode)}) & 0xFF) != 0;
    if (made) {
      const uint32_t live_info = g::ReadU32(base, manager + kManagerLiveInfo);
      if (g::ReadU8(base, holder + kHolderLive) == 0 && Valid(live_info) &&
          g::ReadU32(base, live_info + kLiveInfoPending) != 0)
        // [rexglue-native thread2 mpcrash] 2026-12-07: r3 = the live-info object, as 0x823FB048 passes it
        // (0x823FB12C `lwzx r3,r11,r10` = *(manager + 0x139D0), then `bl 0x823ca3f0`). A Call keeps one register
        // file, so without the argument r3 was kCreateSession's return (1) and 0x823CA3F0 read guest 0x1C9.
        call.Invoke(kLiveStep, {live_info});
      call.Invoke(kRotationCopy);
      g::WriteU8(base, kInSessionMatch, 1);
    }
  }
  call.Invoke(kRelease, {slot});
  return made;
}

}  // namespace

// Called first by the SV_Map_f hook (map_change_mp.cpp), on the game's main thread, before the game's SV_Map_f.
// False: the command is held back for a frame or more (option 4) and the hook must not run SV_Map_f now.
bool EnsureMapSession(PPCContext& ctx, uint8_t* base) {
  static bool held_once = false;  // option 4 holds a command back once; its second run never waits again
  const int32_t proof = REXCVAR_GET(cod3mp_debug_map_session);
  if (proof == 0) return true;
  const uint32_t holder = g::ReadU32(base, kNetHolderPtr);
  if (!Valid(holder)) return true;                    // before the game's network start: nothing to do
  if (g::ReadU32(base, holder) != 0) return true;     // a session exists (the lobby's, or an earlier map's)

  const uint32_t mode_before = g::ReadU32(base, kNetworkMode);
  const uint8_t network_game_before = g::ReadU8(base, holder + kHolderNetworkGame);
  if (proof == 2) {
    g::WriteU8(base, holder + kHolderNetworkGame, 0);
    REXLOG_INFO("cod3mp: map command without a session (proof 2): network-game flag {} -> 0, mode {} kept",
                network_game_before, mode_before);
    return true;
  }
  if (proof == 4 && !held_once && MoveToSplitScreenPageFirst(ctx, base)) {
    held_once = true;
    return false;
  }
  held_once = false;

  g::WriteU32(base, kNetworkMode, kModeSplitScreen);  // the SPLITSCREEN row's value (0x823D2978 case 2)
  if (proof >= 3) {
    REXLOG_INFO("cod3mp: map command without a session (proof {}): split-screen page:{}", proof,
                JoinPadsOnSplitScreenPage(ctx, base));
  }
  const bool made = StartSessionWithoutLobbyRules(ctx, base, holder);
  const uint32_t manager = g::ReadU32(base, holder);
  if (made && Valid(manager)) {
    REXLOG_INFO("cod3mp: map command without a session: made one with the lobby's steps (mode {} -> 2, "
                "network-game flag {} -> {}; manager {:08X}, session state {}); the match rules untouched",
                mode_before, network_game_before, g::ReadU8(base, holder + kHolderNetworkGame), manager,
                g::ReadU32(base, manager + kManagerSession + kSessionState));
    return true;
  }
  // No session after all: the match runs without one, as before; only the flag a mode-2 match has.
  g::WriteU8(base, holder + kHolderNetworkGame, 0);
  REXLOG_WARN("cod3mp: map command without a session: the session start failed (manager {:08X}); the match runs "
              "without one (its pause menu QUIT can't leave it: use QUIT TO DESKTOP)",
              manager);
  return true;
}

}  // namespace cod3::mp
