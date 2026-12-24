// f2 - pages and helpers every game's F2 window shares. [f2-menus]
//
// World at War's window (recomp_waw/src/waw_f2.cpp, the first game on the shell) wrote these for itself; from Call of
// Duty 4 on, each game takes them from here and adds only its own rows: the SOUND and INTERFACE pages, the keyboard /
// controller half of CONTROLS, the queue of console commands for the game's frame hook, and the test-run script.

#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include "f2/f2_accel.h"  // [f2-menus] f2::accel: Apply, Tick, SetSupported, SetGameSensitivity
#include "f2/f2_crosshair_cs2.h"  // [acct2-ocr] f2::xhair: the special crosshairs' kinds and Plan

namespace rex::ui {
class Window;
}  // namespace rex::ui

namespace f2 {

class Overlay;
struct ConsolePage;
struct Page;
struct PageContext;

// Console commands from the UI thread (the CONSOLE page, a row that sets one of the game's dvars) to the game's
// frame hook, which runs them through the game's Cbuf_AddText. Has() is cheap enough for every frame.
class CommandQueue {
 public:
  void Push(std::string command);
  bool Has() const { return has_.load(std::memory_order_acquire); }
  void Take(std::vector<std::string>& out);  // out is swapped with the queue, which is then empty

 private:
  std::mutex mutex_;
  std::vector<std::string> commands_;
  std::atomic<bool> has_{false};
};

// VIDEO's "Resolution" section, the same in every game on the rexglue SDK (dev/agents/f2-menus/RESOLUTION-PLAN.md,
// phase 1): the render scale (the SDK's resolution_scale: every picture the game draws, N times larger) and the
// window's size at start (window_width / window_height). [acct2-main] 2026-11-28 the black bars row
// (present_letterbox) is on VIDEO > Display now (DrawPresentRows); the setting stays in kResolutionSettings for the
// page's Reset.
void DrawResolutionSection(PageContext& c);
extern const char* const kResolutionSettings[8];

// VIDEO's "Picture" section, the same in every game on the rexglue SDK, as Call of Duty 3's "Anti-aliasing & scaling"
// (2026-11-10, owner: "keep adding settings from the other f2 menu to the other titles"): post-process anti-aliasing
// (swap_post_effect), how the finished picture is fitted to the window (present_effect) with its sharpness as a
// slider (present_fsr_sharpness_reduction / present_cas_additional_sharpness), and anisotropic filtering. A row whose
// setting this build's SDK doesn't have is left out. Its settings, for the page's Reset: kPictureSettings (with the
// HDR rows' too). [acct2-main] 2026-11-28 drawn on VIDEO > Quality; the HDR rows are DrawHdrRows, on VIDEO > Colors.
void DrawPictureSection(PageContext& c);
extern const char* const kPictureSettings[8];
void DrawHdrRows(PageContext& c);

// [acct2-main] 2026-11-28 VIDEO > Display: Call of Duty 3's "V-Sync (no tearing)" (the host's present mode:
// vulkan_allow_present_mode_immediate, d3d12_allow_variable_refresh_rate_and_tearing; the row shows the one of the
// graphics API `graphics_api_setting` names, both are written) and "Black bars instead of stretching"
// (present_letterbox). Their settings: kPresentSettings.
void DrawPresentRows(PageContext& c, const char* graphics_api_setting);
extern const char* const kPresentSettings[3];
// [acct2-main] 2026-11-28 VIDEO > Frame rate: the SDK's `vsync`, which is the emulated console's own display signal
// (VBlank) and so a frame rate limit, not V-Sync. Its label shows the rate it holds the game to; `note` adds a line
// for this game (may be empty).
void DrawConsoleVsyncRow(PageContext& c, const char* note);

// Call of Duty 3's EMULATION rows that belong to the SDK, not to one game, so every game has them. [acct2-main]
// 2026-11-28 EMULATION is gone as it is in Call of Duty 3 (owner 09:01): VIDEO > Renderer has how the Xbox 360's video
// memory is emulated, resolve readback, memory and shader building (DrawRendererRows); VIDEO > GPU speed-ups the
// Vulkan speed-ups (DrawSpeedupRows); SOUND > Audio engine the sound chip's emulation (DrawSoundChipRows). Rows whose
// setting this build's SDK doesn't have are left out. Their settings, for each page's Reset, are listed here.
inline constexpr int kRendererSettingCount = 12;
inline constexpr int kSpeedupSettingCount = 8;
inline constexpr int kSoundChipSettingCount = 2;
extern const char* const kRendererSettings[kRendererSettingCount];
extern const char* const kSpeedupSettings[kSpeedupSettingCount];
extern const char* const kSoundChipSettings[kSoundChipSettingCount];
void DrawRendererRows(PageContext& c);
bool HasSpeedupRows();
void DrawSpeedupRows(PageContext& c);
void DrawSoundChipRows(PageContext& c);

// [f2-menus] 2026-11-11 02:55 Mouse acceleration inside the game only (owner 02:14: Raw Accel's, "but ONLY in-game"):
// Raw Accel's curves on the counts a port has already read for its own mouse look. No driver, nothing outside the
// game's process; off by default (f2_accel). A port calls Apply where its counts become a turn and SetSupported(true)
// once, which makes the CONTROLS page show the "Mouse acceleration" section.
// [f2-menus] 2026-11-11 03:45 they are declared in f2_accel.h (a file Call of Duty 3 builds too); here only the rows
// drawn with this window's widgets, for a port's CONTROLS page.
namespace accel {
void DrawRows(PageContext& c);
}  // namespace accel

// [f2-menus] 2026-11-11 02:40 VIDEO > Display rows of Call of Duty 3's window: "Display" (which monitor; the SDK's
// monitor / monitor_name) and "Refresh rate (fullscreen)" (f2_refresh_rate). A port draws them after Display mode.
// The Render resolution row by name (f2_render_resolution) is part of DrawResolutionSection.
void DrawDisplayRows(PageContext& c);
namespace display {
// The game's window, for those rows and for "Match the screen" (the Overlay gives it; it also applies
// f2_refresh_rate once).
void SetGameWindow(rex::ui::Window* window);
// Once a drawn UI frame: applies f2_render_resolution when it changed (the window, a test script, the command line).
// True when the settings should be saved now ("Match the screen" found another scale at the first frame).
bool Tick();
}  // namespace display

// [f2-menus] 2026-11-11 02:10 PERFORMANCE rows every port shares: "Show what each frame costs" (f2_frame_cost), whose
// lines frame_cost::Tick draws, and the low-end PC setup. [acct2-main] 2026-11-28 PERFORMANCE is gone as in Call of
// Duty 3: the frame cost rows are on VIDEO > Frame rate (DrawFrameCostRows), the low-end button on VIDEO's reset line
// (DrawLowEndButton).
void DrawFrameCostRows(PageContext& c);
void DrawLowEndButton(PageContext& c);
namespace frame_cost {
// Once a drawn UI frame (Overlay::OnDraw calls it): refreshes the numbers every second from the SDK's GPU totals,
// draws the corner lines while f2_frame_cost is on and writes the log line every f2_frame_cost_log seconds.
void Tick();
}  // namespace frame_cost

// [menus-native] 2026-11-25 (owner 03:16 "Please start porting over non-game specific settings from F2 to the other
// games"): Call of Duty 3's "Show the version number", for every port. The setup tool version the game was built
// with, read once from the manifest the tool writes next to the program (<output>/<game>/<game>.json,
// "tool_version", as Call of Duty 3 reads cod3_waw.json), or "build <date>" for a build made some other way. Shown
// small and faint as the top left corner's first line while f2_show_version is on; the frame cost lines start under
// it. A port calls SetManifest once at start (its ConfigureFonts); nothing is drawn, and INTERFACE has no row, for a
// game that doesn't (Call of Duty 3 has its own).
namespace version {
void SetManifest(const char* file_name);  // "waw.json"
const std::string& Text();                // "v2.55.1", or "build Nov 25 2026"
bool Offered();                           // SetManifest was called
}  // namespace version

// SOUND: the output device (saved at once, as Call of Duty 3's), what the 5.1 sound is mixed for, and mute.
void DrawSoundPage(PageContext& c);

// SOUND's "Speakers" row, as Call of Duty 3's (the SDK's audio_output_layout: automatic, stereo, headphones with
// virtual surround, 5.1, 7.1), saved at once. Nothing when this build's SDK doesn't have the setting. DrawSoundPage
// draws it; a game with a SOUND page of its own calls it after its output row.
void DrawSpeakersRow(PageContext& c);

// GAME > Player, as Call of Duty 3's Player tab (2026-11-10): the player's name (user_name, read by the game when it
// starts) and split-screen players 2 to 4 (user_name_2..4). Nothing at all (not even the heading) when this build's
// SDK has none. [acct2-main] 2026-11-28 the controller order (input_player_order) is CONTROLS > Controller
// (DrawControllerOrderRows) and the console language (user_language) LANGUAGE (DrawConsoleLanguageRows), as in Call
// of Duty 3. kPlayerSettings still lists all six.
void DrawPlayerSection(PageContext& c);
void DrawControllerOrderRows(PageContext& c);
void DrawConsoleLanguageRows(PageContext& c);
extern const char* const kPlayerSettings[6];

// [acct2-main] 2026-11-28 INTERFACE's rows (the page is PortPages'): This window, the look the game named in SetLook
// (f2_theme.h) and the controller shortcut (`pad_shortcut_setting`, "" for none); On screen, the version number.
void DrawThisWindowRows(PageContext& c, const char* pad_shortcut_setting);
void DrawOnScreenRows(PageContext& c);

// [acct2-main] 2026-11-28 CONTROLS' rows (the page is PortPages'). Mouse: the keyboard and mouse switch, the SDK's
// mouse-to-stick rows, `game_rows` (the game's own mouse rows, may be empty), the acceleration. Key bindings: the SDK's
// keyboard pad, a key for each controller button (`help` replaces the general line when given).
// [acct2-main] 2026-11-28 `mouse_look`: the game's own mouse look setting ("waw_mouse_look"; empty: none), which with
// mnk_mouse makes Call of Duty 3's one "Mouse aim" choice (f2_mouse_aim.h); `game_rows` show with that mouse look only.
void DrawKeyboardMouseRows(PageContext& c, const char* mouse_look, const std::function<void(PageContext&)>& game_rows);
// CONTROLS > Controller: Call of Duty 3's "Stick sensitivity" (mnk_sensitivity), the mouse-to-stick emulation's speed.
void DrawStickSensitivityRow(PageContext& c, const char* mouse_look);
inline constexpr int kPadKeyCount = 24;
extern const char* const kPadKeySettings[kPadKeyCount][2];  // {setting, label}
void DrawPadKeyRows(PageContext& c, const char* help);

// [acct2-main] 2026-11-28 Rows several ports share: the graphics API (Windows builds; `setting` "waw_graphics_api"),
// the turn while aiming down the sights (input-port's "<game>_ads_model", "_coefficient", "_percent") and Call of Duty
// 3's "Vibrate while using keyboard and mouse" ("<game>_rumble_with_keys"). Nothing when the setting isn't there.
void DrawGraphicsApiRow(PageContext& c, const char* setting);
void DrawAdsRows(PageContext& c, const char* model, const char* coefficient, const char* percent);
void DrawRumbleWithKeysRow(PageContext& c, const char* setting);

// A test run's steps for the window: "<seconds>:<step>|...", the seconds counted from the first UI frame. A step is
// open, close, page <LABEL>, set <setting> <value> (as a row would, then unsaved), save, or console <command> (as
// typed on the CONSOLE page). Each step runs once, in order.
class TestScript {
 public:
  explicit TestScript(const std::string& script);
  void Run(Overlay& overlay, CommandQueue& commands);  // once a UI frame (Overlay::Options::on_frame)

 private:
  struct Step {
    double seconds;
    std::string action;
  };
  std::vector<Step> steps_;
  std::chrono::steady_clock::time_point first_{};
  bool started_ = false;
  size_t next_ = 0;
};

// Rows for the game's own options that the console can set (2026-11-10, owner: "Please keep going on these
// settings"; found by asking each dvar on the game's console in a level, changing it and asking again: run dv1).
// Each row is a setting of ours with three choices: "" leaves the game's own value alone, "1" and "0" force it on
// or off. `kind` picks which of the known rows a game shows (a game leaves out a row whose dvar it doesn't have).
// [acct2-main] 2026-11-28 Where a row goes (f2_layout.h), the same in every port: the HUD's and the crosshair's switches
// on INTERFACE > On screen, the aim assist on GAME > Aim, the picture's on VIDEO > Quality, and so on.
enum class Place { kView, kWeapon, kAim, kOptions, kOnScreen, kController, kMouse, kQuality };
struct GameOption {
  const char* setting;  // ours, e.g. "f2_game_subtitles"
  const char* dvar;     // the game's, e.g. "cg_subtitles"
  const char* label;
  const char* help;
  Place place;          // [acct2-main] 2026-11-28
};
// Every known row; a game passes the ones it has (by index into this table, kGameOptionCount in all).
extern const GameOption kGameOptions[];
extern const int kGameOptionCount;
// The rows of `indices` (into kGameOptions) under the current section. [f2-menus] 2026-11-10 20:30: `first` and
// `last` keep it to the rows whose number in kGameOptions is in that range, so a page can draw its rows in groups
// (0 to 10 the game's options, 11 and 12 the controller, 13 to 16 hints and small effects, 17 to 21 the picture).
void DrawGameOptionRows(PageContext& c, const int* indices, int count, int first = 0, int last = 1 << 30);
// [acct2-main] 2026-11-28 The rows of `indices` that go in `place` (kGameOptions' place), whatever their number; Any...
// tells whether there is one, Reset... puts them back (true when one needs a restart).
void DrawGameRowsAt(PageContext& c, const int* indices, int count, Place place);
bool AnyGameRowAt(const int* indices, int count, Place place);
bool ResetGameRowsAt(const int* indices, int count, Place place);
// Once a UI frame: a row whose setting changed since the last call goes to the game as a console line through
// `push` ("set <dvar> <value>", or "reset <dvar>" when it went back to the game's own). At the first call every row
// that isn't "" is sent, so a saved choice applies at the start; a forced row is sent again every 3 seconds, because
// the game puts its own value back when a profile or a level loads.
void SendGameOptions(const int* indices, int count, const std::function<void(std::string)>& push);
// [f2-menus] 2026-11-11 00:15 A port that knows whether a level runs calls SetLevelRuns once a UI frame, before
// SendGameOptions. A row given back to the game while no level runs has its "reset" sent once more two seconds
// into the next level (the game may register the dvar only then and would keep the row's value otherwise).
// ResetAgainAtLevelStart is for a port's own row that resets a dvar. A port that never calls SetLevelRuns keeps the
// old behaviour: one reset.
void SetLevelRuns(bool runs, const std::function<void(std::string)>& push);
void ResetAgainAtLevelStart(const char* dvar);

// [f2-menus] 2026-11-10 The game's own numbers as rows (under the current section): the weapon's place on screen
// (f2_gun_own with f2_gun_x / _y / _z -> cg_gun_x / _y / _z) and the game crosshair's opacity
// (f2_crosshair_alpha_own with f2_crosshair_alpha -> cg_crosshairAlpha). kGameNumberSettings are their settings,
// for a page's Reset.
extern const char* const kGameNumberSettings[6];
// [acct2-main] 2026-11-28 split by where they go: the weapon (GAME > Weapon) and the crosshair's opacity (INTERFACE >
// On screen).
void DrawGameWeaponRows(PageContext& c);
void DrawGameCrosshairOpacityRows(PageContext& c);
// [f2-menus] 2026-11-10 21:00 The game's own look numbers as rows: the right stick's look speed (f2_stick_sens_own
// with f2_stick_sens -> input_viewSensitivity) and, with `mouse`, the sensitivity of the game's own mouse look
// (f2_mouse_sens_own with f2_mouse_sens -> sensitivity). SendGameNumbers sends them too. kGameInputSettings are
// their settings, for a page's Reset.
extern const char* const kGameInputSettings[4];
// [acct2-main] 2026-11-28 split by where they go: the stick (CONTROLS > Controller) and the game's mouse look
// (CONTROLS > Mouse).
void DrawGameStickRows(PageContext& c);
void DrawGameMouseRows(PageContext& c);
// [f2-menus] 2026-11-10 22:30 The game's own gamma as rows (f2_gamma_own with f2_gamma -> r_gamma) and, with
// `brightness`, its brightness (f2_brightness_own with f2_brightness -> r_brightness; cheat protected in Call of
// Duty 4's multiplayer program, so not there). SendGameNumbers sends them too. kGamePictureSettings are their
// settings, for a page's Reset. [f2-menus] 2026-11-11 07:35 Call of Duty 2's campaign has r_gamma after all (asked of
// the running game; not in the text the dvar lists were made from) and takes it; it has no r_brightness.
extern const char* const kGamePictureSettings[4];
void DrawGamePictureRows(PageContext& c, bool brightness);
// [f2-menus] 2026-11-11 07:35 Call of Duty 2's dynamic lights as rows (f2_dlights_own with f2_dlights ->
// r_dlightLimit, 0 to 4). SendGameNumbers sends them too. kGameLightSettings are their settings, for a page's Reset.
extern const char* const kGameLightSettings[2];
void DrawGameLightRows(PageContext& c);
// [f2-menus] 2026-11-11 07:52 Call of Duty 2's campaign: bodies left lying (f2_corpses_own with f2_corpses ->
// ai_corpseCount, 0 to 64). SendGameNumbers sends them too. kGameCorpseSettings are their settings, for a Reset.
extern const char* const kGameCorpseSettings[2];
void DrawGameCorpseRows(PageContext& c);
// Once a UI frame, as SendGameOptions: "set <dvar> <value>" on a change and again every 3 seconds while a group's
// switch is on, "reset <dvar>" once when it goes off.
void SendGameNumbers(const std::function<void(std::string)>& push);

// The custom crosshair, as Call of Duty 3's (owner 2026-11-10: "keep going with any missing feature like the
// crosshair"): the port's own crosshair drawn over the game's picture where the game would draw its hip-fire
// crosshair, in the game's own color for that moment (white, red over an enemy, green over a friendly) or one
// constant color. The settings are the same in every game (f2_crosshair, f2_crosshair_style, _size, _thickness,
// _gap, _outline, _outline_thickness, _dot, _constant_color, _color).
namespace crosshair {

// The setting: the custom crosshair replaces the game's own.
bool Enabled();

// From the game's hook on its crosshair drawing (the game's thread): the game is about to draw local player `view`'s
// hip-fire crosshair in `rgba` (0-1 each; the alpha already carries the game's fades), its four side pieces pushed
// out from the middle by `spread` (in the game's 640 x 480 HUD units: what its own crosshair shows of the weapon's
// spread when you move, fire or crouch; 0 when not known). The hook skips the game's own drawing. Only view 0 is
// drawn for now (the whole picture's middle).
void Notify(int view, const float rgba[4], float spread);

// The game's spread, measured from the game's own drawing (owner 2026-11-10: "we also need to mimick the dynamic
// behaviour of both the actual game and cs2"). The game's hook on its crosshair's sides calls CaptureBegin, then the
// game's own function, then CaptureEnd. While capturing, the game's hook on ScrPlace_ApplyRect hands each rectangle
// to CaptureRect (the guest addresses of its x and width, r4 and r6), and the hook on the picture drawing skips
// the picture (Hiding(); [acct2-ocr] was Capturing()). The four side pieces come in the order top, right, bottom,
// left, so spread = (x of the 2nd - x of the 4th - 1.125 x width) / 2. CaptureEnd returns how many rectangles came
// (4 when the game drew its crosshair, 0 when it chose not to) and gives the spread.
// [acct2-ocr] 2026-11-14 CaptureBegin(true) measures the same way and leaves the game's pieces drawn (Both): the
// picture hook skips the picture only while Hiding().
void CaptureBegin(bool keep_game = false);
bool Capturing();
bool Hiding();
void CaptureRect(const uint8_t* base, uint32_t x_address, uint32_t width_address);
int CaptureEnd(float* spread);

// [acct2-ocr] 2026-11-14 Special crosshairs (owner 17:06: "you will also need to find vehicle crosshairs, and unique
// ones like the WAW flamethrower"; 17:19: "default should be the game's own"). A port says once, at start (any
// thread), which kinds its hooks tell apart (1 << xhair::kSpecial*), and the CROSSHAIR page shows a row for each.
// Its hooks ask PlanFor(kind) (xhair::kHipFire for an ordinary weapon's hip-fire crosshair) whether the game draws
// its own there and whether the custom crosshair is drawn (Notify). RunSpecial does both for a hook on a whole
// function: NotifyPlain (white, no spread) when the custom one is drawn, `game` (the game's own function) when the
// game's is. Player 1's (view 0) for now. The game's thread.
void OfferSpecial(uint32_t kinds);
xhair::Plan PlanFor(int kind);
void NotifyPlain();
template <typename Game>
void RunSpecial(int kind, Game&& game) {
  const xhair::Plan plan = PlanFor(kind);
  if (plan.mine) NotifyPlain();
  if (plan.game) game();
}

// [acct2-ocr] 2026-11-14 A weapon with a crosshair of its own. The IW games (Call of Duty 2, 4, World at War) draw the
// hip-fire crosshair with each weapon's own two pictures (a center and a side piece, material pointers in its weapon
// data); most of a level's weapons share one pair, and a weapon such as World at War's flamethrower has its own.
// `defs`: the game's weapon table (pointers, index 0 unused here); `last_index`: the guest address of its last used
// index; `center`, `side`: the two pictures' offsets in a weapon. OwnCross is true when `def`'s pair isn't the one
// most of the level's weapons share (and it has a picture at all). Pointers are compared, nothing is read from the
// pictures. Worked out again every 2 seconds and when the table changes. The game's thread.
struct WeaponTable {
  uint32_t defs, last_index, center, side;
};
bool OwnCross(const uint8_t* base, const WeaponTable& table, uint32_t def);

// Once a UI frame, window open or not (Overlay::Options::on_frame): draws the crosshair while the game asks for it.
void Draw();

// The CROSSHAIR page: the switch, the shape's rows, a preview, the color. [acct2-ocr] 2026-11-14 the shared CS2 page
// now (f2/f2_crosshair_cs2.h): every CS2 option, the preview in a column of its own.
void DrawPage(PageContext& c);

// Reads four big-endian floats (a color in the game's memory) at guest address `address`; false, and `rgba` left
// alone, when the address is 0 or a value isn't a number between 0 and 1 (so a wrong guess at the register that
// carries the color shows as "no color", not as noise).
bool ReadGuestColor(const uint8_t* base, uint32_t address, float rgba[4]);

}  // namespace crosshair

// [acct2-main] 2026-11-28 The pages of a ReXGlue port's F2 window, laid out as Call of Duty 3's (f2_layout.h; owner
// 09:01: "Consider Cod3 the "MASTER""; "look for band-aid fixes we have, and see if we can just implement a better
// system"). Each port used to build its own VIDEO, GAME, CONTROLS, INTERFACE, PERFORMANCE and EMULATION pages, each a
// little different; now a port fills in its own rows for each place and PortPages builds every page around them with
// the shared rows, in the shared order, each page's Reset covering what it shows. Any entry may be left empty.
struct PortSpec {
  using Rows = std::function<void(PageContext&)>;
  const char* graphics_api_setting = "";  // "waw_graphics_api": which present flag the V-Sync row shows
  const char* pad_shortcut_setting = "";  // "waw_f2_pad_shortcut": INTERFACE > This window's Back + Start row
  const char* mouse_look_setting = "";    // "waw_mouse_look": the game's own mouse look, for CONTROLS > Mouse aim
  const int* game_options = nullptr;      // the kGameOptions rows this game has (by index), each shown at its place
  int game_option_count = 0;
  bool game_brightness = true;            // the game's own brightness row (Call of Duty 2 has none)
  // [f2-function] 2026-12-08 shared-gamerows: the shared "Use my own ..." number rows (gamma, dynamic lights, bodies,
  // stick look speed) reach the game only through f2::SendGameNumbers. A port that doesn't call it (Black Ops, Call
  // of Duty Classic) sets this false and those rows aren't shown.
  bool game_numbers = true;
  // The game's mouse sensitivity row (f2_mouse_sens_own, f2_mouse_sens), apart from game_numbers: a port's own mouse
  // look may read it directly (Black Ops' native mouse look draft does). False where nothing reads it (Call of Duty
  // Classic until its mouse look lands) or where the port's own row sets the game's sensitivity (Call of Duty 2).
  bool game_mouse_sensitivity = true;
  bool game_corpses = true;               // false where the program has no ai_corpseCount (CoD2 and CoD4 multiplayer)
  const char* console_vsync_note = "";    // a line for this game under the console display signal's row
  // VIDEO's subtabs
  Rows display;      // first on Display (the graphics API)
  Rows resolution;   // after the render resolution, scale and window size
  Rows frame_rate;   // the frame rate limit and counter, before the console's display signal and the frame cost
  Rows quality;      // after the anti-aliasing, scaling and filtering and the game's own picture switches
  Rows renderer;     // before the GPU emulation's rows (the native renderer switch)
  Rows native_code;  // the game's own native code switches; no subtab when empty
  // GAME's subtabs
  Rows view, weapon, aim, movement, options;
  // CONTROLS' subtabs
  Rows mouse;        // after the keyboard and mouse rows, before the game's own mouse rows and the acceleration
  Rows controller;   // after the game's own controller switches, before the controller order
  Rows keys;         // first on Key bindings (the PC keys), before the keys for the controller's buttons
  const char* pad_keys_help = "";
  // INTERFACE's subtabs
  Rows prompts;      // the start-up films' skip and the like
  Rows on_screen;    // after the game's own HUD rows, before the version number
  // each page's own settings (the port's rows above), for its Reset
  std::vector<const char*> video_settings, game_settings, controls_settings, interface_settings;
  bool crosshair = true;                  // the CROSSHAIR page (f2::crosshair)
  ConsolePage* console_page = nullptr;    // with `run_command`: CONSOLE's Console subtab; without, Problems and Logs
  std::function<void(const std::string&)> run_command;
};
std::vector<Page> PortPages(const PortSpec& spec);

}  // namespace f2
