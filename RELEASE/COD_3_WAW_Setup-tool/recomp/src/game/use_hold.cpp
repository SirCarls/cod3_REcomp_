// cod3 - how long Use is held (see use_hold.h). [acct2-decomp] 2026-11-05.

#include "game/use_hold.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <string>  // [acct2-ocr]
#include <mutex>          // [acct2-main] NoteWords
#include <unordered_set>  // [acct2-main] NoteWords

#include <rex/cvar.h>
#include <rex/hook.h>  // PPCRegister, for the midasm hook below
#include <rex/logging.h>

#include "game/addresses.h"
#include "game/guest.h"
#include "game/keybinds/binds.h"  // MsSinceWaitingUseRelease
#include "game/program.h"
#include "game/use_hold_check.h"

REXCVAR_DEFINE_INT32(cod3_use_hold_ms, -1, "cod3/Game",
                     "The controller's Use button: how long it is held to pick up a weapon or ammo, man a gun or get "
                     "into a vehicle, in milliseconds. -1: the game's own (g_useholdtime: 250 with every controller "
                     "layout); 0: a press uses at once, and the hints say \"Press\" instead of \"Press and hold\". "
                     "The same button reloads: a press shorter than this reloads, so at 0 it uses what is in reach "
                     "instead of reloading. It has nothing to do with sprint. Scripted holds (planting a charge, "
                     "opening a gate) keep their own time. Multiplayer: player 1's; split-screen players 2 to 4 have "
                     "cod3_use_hold_ms_p2 .. _p4. The keyboard's Use key has cod3_use_hold_kbm_ms")
    .range(-1, 1000)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [sens-1222] 2026-12-22 The keyboard's Use key by itself. The game registers g_useholdtime as 0, a press; only the
// controller layouts' cfgs set 250, because there one button uses and reloads. So a key starts as a press, unless the
// player had already picked a time for Use (then that stays theirs until they pick one for the key).
REXCVAR_DEFINE_INT32(cod3_use_hold_kbm_ms, -2, "cod3/Game",
                     "The keyboard's Use key: how long it is held, in milliseconds, for the player on the keyboard and "
                     "mouse (any split-screen player). 0: a press; -1: the game's own; -2: not picked yet, which is "
                     "cod3_use_hold_ms if that is 0 or more, else a press")
    .range(-2, 1000)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
#if defined(COD3_MP)
// [acct2-ocr] 2026-11-07 per player (owner 23:40: "it's per person"; use_hold.h SettingMsFor).
#define COD3_USE_HOLD_PLAYER(n)                                                                              \
  REXCVAR_DEFINE_INT32(cod3_use_hold_ms_p##n, -1, "cod3/Game",                                               \
                       "Split screen: player " #n "'s own Use hold in milliseconds (0: a press); -1 = player "  \
                       "1's cod3_use_hold_ms; -2 = the game's own hold")                                        \
      .range(-2, 1000)                                                                                       \
      .lifecycle(rex::cvar::Lifecycle::kHotReload)
COD3_USE_HOLD_PLAYER(2);
COD3_USE_HOLD_PLAYER(3);
COD3_USE_HOLD_PLAYER(4);
#undef COD3_USE_HOLD_PLAYER
#endif
// [acct2-main] 2026-11-13 in both programs (was cod3mp's only): also each text with a Use word as the prompts show it.
REXCVAR_DEFINE_BOOL(cod3_debug_use_hold, false, "cod3",
                    "Log whose Use hold the server's check takes, once per entity and value, and each text with a Use "
                    "word as the prompts lay it out (game/use_hold.h)");

namespace cod3::use_hold {
namespace {

namespace addr = cod3::addr;
using cod3::guest::ReadU32;

// g_useholdtime's vmCvar {handle, modificationCount, value, integer}: the
// address the one read builds (lis/addi before `lwz r11,12(r11)`).
constexpr uint32_t kUseHoldTimeCvar = COD3_ADDR(0x829B7AB0, 0x82B33DF0);
constexpr uint32_t kCvarInteger = 12;

int GameMs(uint8_t* base) { return static_cast<int>(ReadU32(base, kUseHoldTimeCvar + kCvarInteger)); }

// [acct2-main] 2026-11-13 ServerHere (sv_running) is gone: in system link each console times its own players' Use
// (CurrentMsFor), so the hints no longer ask whether this console hosts.

// Where `words` + " [USE]" starts in `text` at or after `from` (the first
// letter in either case), or npos. [acct2-main] 2026-11-13 any action `word` ("USE", "ACTIVATE").
size_t FindWords(const std::string& text, const std::string& words, const std::string& word, size_t from) {
  const std::string target = words + " [" + word + "]";
  if (words.empty()) return std::string::npos;
  for (size_t i = from; i + target.size() <= text.size(); ++i) {
    if (text.compare(i + 1, target.size() - 1, target, 1, std::string::npos) != 0) continue;
    const unsigned char a = static_cast<unsigned char>(text[i]), b = static_cast<unsigned char>(target[0]);
    if (a == b || (a < 0x80 && b < 0x80 && std::tolower(a) == std::tolower(b))) return i;
  }
  return std::string::npos;
}

// `press` with the first letter's case of the words it replaces.
std::string SameCase(std::string press, char first) {
  const unsigned char c = static_cast<unsigned char>(first), p = static_cast<unsigned char>(press[0]);
  if (c < 0x80 && p < 0x80 && std::isalpha(c) && std::isalpha(p))
    press[0] = static_cast<char>(std::isupper(c) ? std::toupper(p) : std::tolower(p));
  return press;
}

// [acct2-main] 2026-11-13 `word` the action ("USE", "ACTIVATE").
void Replace(std::string* text, const std::string& press_and_hold, const std::string& press, const std::string& word) {
  if (press_and_hold.empty() || press.empty() || press_and_hold == press) return;
  for (size_t at = FindWords(*text, press_and_hold, word, 0); at != std::string::npos;) {
    const std::string now = SameCase(press, (*text)[at]);
    text->replace(at, press_and_hold.size(), now);
    at = FindWords(*text, press_and_hold, word, at + now.size());
  }
}

}  // namespace

int SettingMs() { return std::clamp<int>(REXCVAR_GET(cod3_use_hold_ms), -1, 1000); }

// [acct2-ocr] 2026-11-07 per player (use_hold.h).
int OwnSettingMs(int player) {
  switch (player) {
    case 0: return SettingMs();
#if defined(COD3_MP)
    case 1: return std::clamp<int>(REXCVAR_GET(cod3_use_hold_ms_p2), -2, 1000);
    case 2: return std::clamp<int>(REXCVAR_GET(cod3_use_hold_ms_p3), -2, 1000);
    case 3: return std::clamp<int>(REXCVAR_GET(cod3_use_hold_ms_p4), -2, 1000);
#endif
    default: return -1;
  }
}

int KeyboardSettingMs() {
  const int own = std::clamp<int>(REXCVAR_GET(cod3_use_hold_kbm_ms), kNotPicked, 1000);
  return own == kNotPicked ? std::max(SettingMs(), 0) : own;
}

int SettingMsFor(int player, Device device) {
  if (device == Device::kKeyboard) return KeyboardSettingMs();
  if (player <= 0 || player >= kPlayers || !cod3::kMultiplayer) return SettingMs();
  const int own = OwnSettingMs(player);
  return own == -1 ? SettingMs() : own == -2 ? -1 : own;
}

const char* SettingName(int player) {
  static constexpr const char* kNames[kPlayers] = {"cod3_use_hold_ms", "cod3_use_hold_ms_p2", "cod3_use_hold_ms_p3",
                                                   "cod3_use_hold_ms_p4"};
  if (player == 0) return kNames[0];
  return cod3::kMultiplayer && player > 0 && player < kPlayers ? kNames[player] : nullptr;
}

bool PickMs(int player, Device device, int ms) {
  const char* name = device == Device::kKeyboard ? kKeyboardSettingName : SettingName(player);
  if (!name) return false;
  // A key without a pick of its own shows and does player 1's: from now on it keeps what it did, so changing the
  // controller's never changes the key.
  if (device == Device::kController && player == 0 && REXCVAR_GET(cod3_use_hold_kbm_ms) == kNotPicked)
    rex::cvar::SetFlagByName(kKeyboardSettingName, std::to_string(KeyboardSettingMs()));
  return rex::cvar::SetFlagByName(name, std::to_string(ms));
}

void LastPress::Note(int player, int key) {
  if (player < 0 || player >= kPlayers) return;
  const bool keyboard = key == kKeyboardKey1 || key == kKeyboardKey2;
  by_[size_t(player)].store(keyboard ? Device::kKeyboard : Device::kController, std::memory_order_relaxed);
}

Device LastPress::Of(int player) const {
  if (player < 0 || player >= kPlayers) return Device::kController;
  return by_[size_t(player)].load(std::memory_order_relaxed);
}

LastPress& Presses() {
  static LastPress presses;
  return presses;
}

// [acct2-main] 2026-11-13 the player's own setting on every console (was: only where the server runs, else the
// game's). cod3mp's ClientThink_real (0x82592CD0) calls the Use check (0x8256E678 -> 0x8256B478) for this console's
// own players only, a joined console's included (MP_MOVEMENT_PLAN.md T2: the host never runs it for the joiner), and
// the check's hook below takes that player's setting there; so a joined player at 0 read "Press and hold" for a Use
// that a press already did.
int CurrentMsFor(uint8_t* base, int player, Device device) {
  const int ms = SettingMsFor(player, device);
  if (!base) return std::max(ms, 0);
  if (ms >= 0) return ms;
  return GameMs(base);
}

std::string SettingsKey() {
  std::string key;
  for (int p = 0; p < (cod3::kMultiplayer ? kPlayers : 1); ++p) key += std::to_string(OwnSettingMs(p)) + ',';
  key += "key " + std::to_string(KeyboardSettingMs());
  return key;
}

// [acct2-main] 2026-11-13 (use_hold.h NoteWords)
void NoteWords(const std::string& text, const std::string& shown, int ms, const char* how) {
  if (!REXCVAR_GET(cod3_debug_use_hold)) return;
  static std::mutex mutex;
  static std::unordered_set<std::string> seen;
  std::lock_guard lock(mutex);
  if (seen.size() >= 200 || !seen.insert(text + '\x01' + shown + '\x01' + how).second) return;
  REXLOG_INFO("cod3: Use hold words ({}, the hold {} ms): \"{}\" -> \"{}\"", how, ms, text.substr(0, 200),
              shown.substr(0, 200));
}

// [acct2-main] 2026-11-13 (owner 11-12 23:51: "KBM ... Also consider QTE events") USE and ACTIVATE: the
// campaign's levels write their use triggers' hints with [HOLD_ACTIVATE] ("[HOLD_ACTIVATE] to plant charge.", the
// boosts, "to pick up the M1 Garand", "to enter boat", "to Drive"; Forest's strings: trigger_use, HINT_ACTIVATE,
// SCRIPT_HINTSTR_PLANTEXPLOSIVES). A trigger's hint is the cursor hint the server's one Use check times
// (sub_8254A460), so its hold is this setting too, the battle actions that start that way included; their own
// steps ("Press [BATTLE_ACTION_BUTTON] to insert fuse") are presses already. A plain "Hold [ACTIVATE] ..." (Fuel
// plant's "Hold [ACTIVATE] to open Main Gates") stays as written: the levels can read the buttons themselves
// (rexglue-native NOTES, F0), so such a hold may be the level's own time, not this one.
bool HasUseWord(const std::string& text) {
  return text.find("USE]") != std::string::npos || text.find("ACTIVATE]") != std::string::npos;
}

std::string Pressed(const std::string& text, const std::string& press_and_hold, const std::string& press) {
  std::string out = text;
  for (const char* word : {"USE", "ACTIVATE"}) {  // [acct2-main] ACTIVATE too
    const std::string w = word, hold = "[HOLD_" + w + "]", verb = "[VERB_" + w + "]";
    for (size_t at = out.find(hold); at != std::string::npos; at = out.find(hold, at + 1))
      out.replace(at, hold.size(), verb);
    Replace(&out, press_and_hold, press, w);
    Replace(&out, "Press and hold", "Press", w);  // English texts, whatever language the words are in
  }
  return out;
}

}  // namespace cod3::use_hold

// ---------------------------------------------------------------------------
// midasm hook on `cmpw cr6,r10,r11` right after the game loads g_useholdtime's
// integer into r11 (campaign 0x8254A4F8, cod3mp 0x8256B57C: the server's hold
// check, for each client): the hold cod3_use_hold_ms asks for, when it is 0
// or more, else the game's own; both in real time (use_hold_check.h). The
// game's own value stays in its dvar.
// ---------------------------------------------------------------------------
namespace {

// What the check gives `player`: the time of the device they last pressed Use on.
int HoldFor(int player) {
  return cod3::use_hold::SettingMsFor(player, cod3::use_hold::Presses().Of(player));
}
const char* DeviceName(int player) {
  return cod3::use_hold::Presses().Of(player) == cod3::use_hold::Device::kKeyboard ? "keyboard" : "controller";
}
cod3::use_hold::UseHoldCheck& Check() {
  static cod3::use_hold::UseHoldCheck check;
  return check;
}
// Whose check runs now: the entity it was called with, and the local player that is (-1: none of this console's).
struct RunningCheck {
  uint8_t* base = nullptr;
  uint32_t entity = 0;
  int player = -1;
  int32_t now = 0;  // the game's clock when it was called
};
thread_local RunningCheck t_running;
// The player whose button is being pressed now: the campaign's one, cod3mp's active local client.
int PressingPlayer(uint8_t* base) {
  return cod3::kMultiplayer ? static_cast<int>(cod3::guest::ReadU32(base, cod3::addr::kActiveLocalClient)) : 0;
}

// The game's clock, which its button functions are given their times on.
int32_t ClockMs(PPCContext& ctx, uint8_t* base) {
  return static_cast<int32_t>(cod3::guest::Call(ctx, base).Invoke(cod3::addr::keybinds::kSysMilliseconds));
}

// The game's button functions get the key in r3 and the time it moved in r4.
void NoteUseDown(PPCContext& ctx, uint8_t* base) {
  const int player = PressingPlayer(base), key = static_cast<int32_t>(ctx.r3.u32);
  cod3::use_hold::Presses().Note(player, key);
  Check().clock().ButtonDown(player, key, static_cast<int32_t>(ctx.r4.u32), ClockMs(ctx, base));
}
void NoteUseUp(PPCContext& ctx, uint8_t* base) {
  cod3::use_hold::NoteKeyUp(base, static_cast<int32_t>(ctx.r3.u32), static_cast<int32_t>(ctx.r4.u32));
}

}  // namespace

void cod3::use_hold::NoteKeyUp(uint8_t* base, int key, int32_t time) {
  Check().clock().ButtonUp(PressingPlayer(base), key, time);
}

// The game's two Use buttons: +activate (the keyboard's Use) and +activatereload (the controller's X, and the
// keyboard's Use or reload). r3 is the key that pressed it. Noted before the game's own code runs, so the check
// that this press starts already knows.
REX_EXTERN(__imp__IN_ActivateDown);
REX_HOOK_RAW(IN_ActivateDown) {
  NoteUseDown(ctx, base);
  __imp__IN_ActivateDown(ctx, base);
}
REX_EXTERN(__imp__IN_ActivatereloadDown);
REX_HOOK_RAW(IN_ActivatereloadDown) {
  NoteUseDown(ctx, base);
  __imp__IN_ActivatereloadDown(ctx, base);
}
REX_EXTERN(__imp__IN_ActivateUp);
REX_HOOK_RAW(IN_ActivateUp) {
  NoteUseUp(ctx, base);
  __imp__IN_ActivateUp(ctx, base);
}
REX_EXTERN(__imp__IN_ActivatereloadUp);
REX_HOOK_RAW(IN_ActivatereloadUp) {
  NoteUseUp(ctx, base);
  __imp__IN_ActivatereloadUp(ctx, base);
}

#if defined(COD3_MP)
// [acct2-ocr] 2026-11-07 The local client whose entity 0x8256B478 was called with (its r3), -1 an entity of none of
// this console's players. The server's thread only.
namespace {
constexpr uint32_t kLocalEntities = 0x82BCC7FC;  // game/movement/program_mp.h mp_fn::kLocalEntities
bool Valid(uint32_t p) { return p >= 0x10000 && p < 0xC0000000u && (p & 3) == 0; }
int LocalPlayerOfEntity(uint8_t* base, uint32_t ent) {
  const uint32_t table = Valid(ent) ? cod3::guest::ReadU32(base, kLocalEntities) : 0;
  if (!Valid(table)) return -1;
  for (int p = 0; p < cod3::use_hold::kPlayers; ++p)
    if (cod3::guest::ReadU32(base, table + 4 * uint32_t(p + 1)) == ent) return p;
  return -1;
}
}  // namespace

REX_EXTERN(__imp__sub_8256B478);
REX_HOOK_RAW(sub_8256B478) {
  const RunningCheck outer = t_running;
  const int player = LocalPlayerOfEntity(base, ctx.r3.u32);
  t_running = {base, ctx.r3.u32, player, ClockMs(ctx, base)};
  if (REXCVAR_GET(cod3_debug_use_hold)) {
    static std::atomic<uint64_t> last[8] = {};
    const uint32_t ent = ctx.r3.u32;
    const int ms = player >= 0 ? HoldFor(player) : -1;
    const uint64_t key = (uint64_t(ent) << 32) | uint32_t(ms + 3) << 8 | uint32_t(player + 2);
    if (last[(ent >> 4) & 7].exchange(key, std::memory_order_relaxed) != key)
      REXLOG_INFO("cod3: Use hold check: entity {:08X} = {} -> {}", ent,
                  player >= 0 ? "local player " + std::to_string(player + 1)
                              : std::string("none of this console's players"),
                  ms >= 0 ? std::to_string(ms) + " ms" : std::string("the game's own"));
  }
  __imp__sub_8256B478(ctx, base);
  t_running = outer;
}
#else
// The campaign's check, player 1's.
REX_EXTERN(__imp__sub_8254A460);
REX_HOOK_RAW(sub_8254A460) {
  const RunningCheck outer = t_running;
  t_running = {base, ctx.r3.u32, 0, ClockMs(ctx, base)};
  __imp__sub_8254A460(ctx, base);
  t_running = outer;
}
#endif

// Keys are handed to the game once a frame, so a key can be up again while the game still has it down. The hold ends
// with the finger, so it is told before the check answers.
static void EndHoldOfReleasedKey(int player, int32_t now) {
  const auto key = Check().clock().KeyHeld(player);
  if (!key) return;
  if (const auto ago_ms = cod3::binds::MsSinceWaitingUseRelease(*key))
    Check().clock().ButtonUp(player, *key, now - static_cast<int32_t>(*ago_ms));
}

void Cod3UseHoldTime(PPCRegister& r11) {
  const int player = t_running.player;
  if (player < 0) return;  // another console's player: that console times them
  EndHoldOfReleasedKey(player, t_running.now);
  const int ms = HoldFor(player), game = static_cast<int>(r11.u32);
  static std::atomic<int> logged[cod3::use_hold::kPlayers] = {};  // ms + 3 last logged; 0: not yet
  if (logged[player].exchange(ms + 3, std::memory_order_relaxed) != ms + 3) {
    if (ms >= 0)
      REXLOG_INFO("cod3: Use is held {} ms (player {}, {}; the game's g_useholdtime is {})", ms, player + 1,
                  DeviceName(player), game);
    else
      REXLOG_INFO("cod3: Use is held the game's {} ms (g_useholdtime; player {}, {})", game, player + 1,
                  DeviceName(player));
  }
  r11.u64 = Check().HoldTimeForGame(t_running.base, t_running.entity, player, ms >= 0 ? ms : game, DeviceName(player),
                                    t_running.now);
}
