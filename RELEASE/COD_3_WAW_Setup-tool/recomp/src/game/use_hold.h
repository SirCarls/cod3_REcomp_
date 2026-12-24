// cod3 - how long Use is held to pick something up, man a gun or get into a
// vehicle, in both programs (see use_hold.cpp).
//
// [acct2-decomp] 2026-11-05 (owner 08:50: "add the option to reduce or
// completely eliminate the need to "press and hold" with the ability to just
// "press" Please make the hints reflect this change").
//
// The game's Use hold: a press of Use with a weapon or ammo, a mounted gun or
// a vehicle seat in reach starts a hold (the client's useHoldEntity and
// useHoldTime), and the thing is used once the button has been held
// g_useholdtime milliseconds. The dvar is registered as 0; every controller
// layout's cfg (assets/config/xenon_a..d.cfg, mp_xenon_a..d.cfg) sets it to
// 250. The controller's X is +activatereload: let go before the hold ends and
// it reloads instead, which is why the hold is there. The keyboard's Use key
// (F, +activate) never reloads, so it starts as a press (cod3_use_hold_kbm_ms).
//
// It has nothing to do with sprint: no other action reads this time. Until
// 2026-12-22 this row said only "hold", as the Sprint button's did, and the
// two were taken for one (movement/sprint_latch.h).
//
// The game reads the value in one place in each program: campaign 0x8254A4F4,
// cod3mp 0x8256B578 (`lwz r11,12(r11)`, the integer of the dvar's vmCvar,
// campaign 0x829B7AB0, cod3mp 0x82B33DF0), then compares it with
// level.time - useHoldTime. A midasm hook on the compare after it
// (Cod3UseHoldTime: config/default.toml, mp/config/codmp.toml) gives the
// game cod3_use_hold_ms instead, when that is 0 or more, and times the hold
// by the PC's clock (use_hold_check.h).
//
// Scripted holds (planting a charge, "Hold [ACTIVATE] to open Main Gates")
// are timed by the level scripts and keep their own time.
//
// The hints (game/button_prompts.cpp): with a hold of 0, a text's
// "Press and hold [USE]" reads "Press [USE]" and the campaign's "[HOLD_USE]"
// word "[VERB_USE]" ("Press" + the button), in the game's own words for
// "Press and hold" and "Press" (Pressed). Each player's own buttons or keys
// are then put in by the prompts as before.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <string>

namespace cod3::use_hold {

// [sens-1222] 2026-12-22 The controller's Use button and the keyboard's Use key each have a time of their own (owner:
// "That option needs a complete audit"): the button also reloads, so it needs a hold; the key doesn't.
enum class Device : uint8_t { kController, kKeyboard };

// The setting: -1 keeps the game's hold (g_useholdtime), else milliseconds
// (0: a press uses at once).
int SettingMs();

// [acct2-ocr] 2026-11-07 Per player (owner 23:40: "it's per person"). cod3mp's split-screen players 2 to 4 have their
// own, cod3_use_hold_ms_p2 .. _p4: -1 (the default) = player 1's cod3_use_hold_ms, -2 = the game's own hold, else
// milliseconds. The server's check (cod3mp 0x8256B478, r3 the entity) takes the hold of the local player whose
// entity it is (the local players' entities: ReadU32(ReadU32(0x82BCC7FC) + 4 * (local client + 1)),
// game/movement/program_mp.h); an entity that is none of this console's players gets the game's own hold. Each
// console runs its own players' ClientThink (docs/GAMEPLAY_PATCHES.md 3.4), so in system link each player's own
// setting counts on their own console. `player` is the local client, 0-3.
inline constexpr int kPlayers = 4;
// The hold `player` asks for on `device`: -1 the game's own, else milliseconds. The keyboard is one player's (the one
// who has it), so its time is the same whoever that is.
int SettingMsFor(int player, Device device);
int KeyboardSettingMs();
inline constexpr const char* kKeyboardSettingName = "cod3_use_hold_kbm_ms";
inline constexpr int kNotPicked = -2;  // the keyboard's: as cod3_use_hold_ms if that is a time, else a press
// A menu's pick (F2, the Options pages). The value is the setting's own (OwnSettingMs, KeyboardSettingMs).
bool PickMs(int player, Device device, int ms);

// Which device each local player last pressed Use on. The game keeps only that the button is down; the check that times
// it runs later, on the server's side, without the key.
class LastPress {
 public:
  void Note(int player, int key);  // the game thread, at the press
  Device Of(int player) const;

 private:
  // The two key numbers the keyboard's presses come with (keybinds/binds.cpp AUX1, AUX2); no controller sends them.
  static constexpr int kKeyboardKey1 = 239, kKeyboardKey2 = 240;
  std::array<std::atomic<Device>, kPlayers> by_{};
};
LastPress& Presses();

// The key that pressed Use for the player being served went up at `time` (the game's clock). Called at the game's own
// release, and before it for a key tapped within one frame: the game sees that one down until an update has run, but
// the hold ended with the finger. The game thread.
void NoteKeyUp(uint8_t* base, int key, int32_t time);

// The player's own setting as stored: player 0 SettingMs(); players 1-3 -1 (player 1's), -2 (the game's) or ms.
int OwnSettingMs(int player);
// Its setting's name ("cod3_use_hold_ms", "cod3_use_hold_ms_p2" ...), or nullptr past the players.
const char* SettingName(int player);

// [acct2-main] 2026-11-13 Whether `text` has a word of the Use hold: "[HOLD_USE]", "[USE]", and the campaign's
// "[HOLD_ACTIVATE]" / "[ACTIVATE]" (its use triggers' hints, the battle actions' starts among them: use_hold.cpp).
bool HasUseWord(const std::string& text);

// [acct2-main] 2026-11-13 With cod3_debug_use_hold (both programs): a text with a Use word ("[HOLD_USE]",
// "[USE]") as the prompts lay it out, `how` it was treated and the hold `ms` it was laid out for; once per text and
// result, at most 200 lines.
void NoteWords(const std::string& text, const std::string& shown, int ms, const char* how);
// What `player`'s Use takes now on `device`: the setting, else the game's own g_useholdtime.
int CurrentMsFor(uint8_t* base, int player, Device device);
// Every player's setting in one text (the prompts lay their texts out again when it changes).
std::string SettingsKey();

// `text` with the Use hold's words made a press: "[HOLD_USE]" -> "[VERB_USE]",
// and `press_and_hold` + " [USE]" -> `press` + " [USE]" (also with a small
// first letter, mid-sentence). The words are the game's (INGAME_PRESS_AND_HOLD
// and INGAME_PRESS in the language shown); English ones are tried too. Call it
// only when the hold is 0 (CurrentMsFor).
// [acct2-main] 2026-11-13 The same for ACTIVATE ("[HOLD_ACTIVATE]" -> "[VERB_ACTIVATE]"). A plain "Hold [ACTIVATE]"
// stays (a level may time that hold itself: use_hold.cpp).
std::string Pressed(const std::string& text, const std::string& press_and_hold, const std::string& press);

}  // namespace cod3::use_hold
