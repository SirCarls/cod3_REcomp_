// cod4 / cod4mp - Call of Duty 4's F2 settings window (see cod4_f2.h). [f2-menus]
//
// Every row edits a setting the port or the SDK already has; the only new ones are the window's own look, the
// controller shortcut's switch, the frame rate counter (which sets the game's cg_drawFPS) and a test script. The
// SOUND and INTERFACE pages and most of CONTROLS are the shared ones (../recomp/src/f2/f2_common.h).

#include "cod4_f2.h"

#include <algorithm>  // [f2-menus] std::min, the frame rate limit
#include <atomic>
#include <chrono>
#include <cmath>    // [acct2-main] 2026-11-28 cod4_stick_turn_subms
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <thread>  // [f2-menus] the frame rate limit's wait
#include <utility>

#include <imgui.h>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/thread.h>  // [acct2-main] 2026-11-28 the frame limit's sleep (a high-resolution timer on Windows)
#include <rex/ui/style.h>

#include "cod4_mouse.h"
#include "f2/f2_common.h"
#include "f2/f2_render_size.h"
#include "f2/f2_console.h"
#include "f2/f2_rows.h"
#include "f2/f2_theme.h"
#include "f2/f2_window.h"
// [f2-menus] the crosshair hooks at the end of this file
#ifdef COD4_MP
#include "generated/default_mp/cod4mp_pch.h"
#else
#include "generated/default/cod4_pch.h"
#endif

REXCVAR_DEFINE_STRING(cod4_ui_theme, "cod4", "cod4/Interface",
                      "Colors of the F2 settings window: cod4 (Call of Duty 4's own menus), cod3 (Call of Duty 3's), "
                      "olive, parchment or contrast");
REXCVAR_DEFINE_INT32(cod4_ui_text_size, 16, "cod4/Interface", "Text size of the F2 settings window, in pixels (14-24)")
    .range(14, 24);
REXCVAR_DEFINE_DOUBLE(cod4_ui_opacity, 0.94, "cod4/Interface",
                      "How solid the F2 settings window is (0.6 = see the game through it, 1 = solid)")
    .range(0.6, 1.0);
REXCVAR_DEFINE_BOOL(cod4_f2_pad_shortcut, true, "cod4/Interface",
                    "Back + Start held for a second on a controller opens and closes the F2 settings window");
REXCVAR_DEFINE_BOOL(cod4_show_fps, false, "cod4", "Show the game's own frame rate counter (sets the game's cg_drawFPS)");
REXCVAR_DEFINE_INT32(cod4_max_fps, 0, "cod4",
                     "Frame rate limit: the most frames a second the game runs, by a wait at each frame's start "
                     "(0 = none)")
    .range(0, 1000);
REXCVAR_DEFINE_STRING(cod4_f2_test_script, "", "cod4",
                      "Debug: F2 window steps for test runs, \"<seconds>:<step>|...\" from the first drawn frame; a "
                      "step is open, close, page <LABEL>, set <setting> <value> (as a row would, then unsaved), "
                      "save, or console <command> (as typed on the CONSOLE page)");
// [acct2-main] 2026-11-28 (owner 14:26 "you should be able to run any of these at any framerate without problems"): the
// stick's turn by each frame's real time, as Call of Duty 3's cod3_server_client_subms_dt and World at War's
// waw_stick_turn_subms. The game's frame time is whole milliseconds (Com_Frame's msec), so at 144 fps its frames are
// 7, 7, 7, 6 ms and the right stick's turn (CL_GamepadMove gives AimAssist_UpdateGamePadInput deltaTime = msec x
// 0.001) jolts by a seventh from frame to frame while the pictures come evenly: a quarter at 240 fps, a third at 300.
REXCVAR_DEFINE_BOOL(cod4_stick_turn_subms, true, "cod4",
                    "The right stick's turn (and the aim assist's pull) by each frame's real time to a fraction of a "
                    "millisecond, so the view turns evenly at any frame rate; over time it adds up to the game's own "
                    "milliseconds. Every player's stick in split screen. Off: the game's whole milliseconds (up to a "
                    "third more or less from one frame to the next above 144 fps)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_INT32(cod4_debug_stick_time, 0, "cod4",
                     "Debug: every this many seconds, how far the stick's frame time was from each frame's real time "
                     "with the game's whole milliseconds and with cod4_stick_turn_subms (0: off)");

namespace cod4::f2ui {

namespace {

// Call of Duty 4's own menu colors, counted in the Xbox 360 disc's menus (ui.ff and code_post_gfx.ff, by
// dev/agents/f2-menus/tools/ff_colors.py, 2026-11-09): black panels (0 0 0 at 1, 0.9, 0.69, 0.55, 0.375), white
// text (1 1 1), grey text 0.69, the focused item's bar a pale blue-white (0.9 0.95 1 at 0.25-0.4, 0.8 0.95 1 at
// 0.4), faint lines 0.9 0.9 1 at 0.07, and titles 1 0.8 0.4 (the same as World at War's COLOR_TITLE). World at War's
// amber focus color is not in them. The window's shades are those colors over black; boxes are a little lighter than
// the menus' faint lines, so a box still reads as a box.
constexpr ImVec4 Rgb(int r, int g, int b, float a = 1.0f) {
  return ImVec4(r / 255.0f, g / 255.0f, b / 255.0f, a);
}
const f2::ThemeColors kCod4Colors = {
    Rgb(8, 9, 10),          // window: the black panels
    Rgb(14, 15, 17, 0.98f),
    Rgb(28, 29, 32),        // frame: 0.9 0.95 1 at about 0.12 over black
    Rgb(57, 61, 64),        //   hovered: at 0.25, as the menus' focus bar
    Rgb(80, 85, 89),        //   pressed: at 0.35
    Rgb(40, 42, 45),        // button
    Rgb(57, 61, 64),
    Rgb(82, 97, 102),       //   pressed: 0.8 0.95 1 at 0.4
    Rgb(0, 0, 0),           // title: black
    Rgb(20, 21, 23),
    Rgb(57, 57, 64, 0.8f),  // border: 0.9 0.9 1 at 0.25
    Rgb(255, 255, 255),     // text: white
    Rgb(176, 176, 176),     // descriptions: 0.69 grey
    Rgb(204, 242, 255),     // accent: 0.8 0.95 1, the focus bar's pale blue (lists use it at 0.3-0.6)
    Rgb(255, 204, 102),     // headings and check marks: the titles' 1 0.8 0.4
    Rgb(230, 230, 255, 0.07f),  // every other row: the faint lines' 0.9 0.9 1 at 0.07
    Rgb(132, 200, 110),     // good
    Rgb(255, 204, 102),     // warn
    Rgb(230, 72, 56),       // bad
};

std::unique_ptr<f2::Overlay> g_overlay;
f2::ConsolePage g_console_page;
f2::CommandQueue g_commands;

using f2::Applies;
using f2::Help;
using f2::PageContext;
using f2::Section;

// [acct2-main] 2026-11-28 The pages are the shared ones (f2::PortPages, Call of Duty 3's layout; owner 09:01:
// "Consider Cod3 the "MASTER""); this game gives only its own rows, each where it goes. Moved, not changed, unless
// said: V-Sync is the shared present-mode row (the old "V-Sync" row set the SDK's vsync, the emulated console's
// VBlank: VIDEO > Frame rate, under its own name), field of view is GAME > View, the start-up films INTERFACE >
// Prompts, PERFORMANCE's rows VIDEO > Frame rate, EMULATION's VIDEO > Renderer, GPU speed-ups and SOUND > Audio engine.
// The game's own options this game has (indices into f2::kGameOptions; no cg_drawFriendlyNames or
// cg_drawCrosshairNames in the campaign: run dv1). 9 and 10 (2026-11-10): the weapon in view and the HUD.
// [f2-menus] 2026-11-10 20:30: 11 to 21 (controller, hints and small effects, the game's picture switches): all in
// the campaign's dvar list and taken by its console with cheats off (run t2022).
// 22 (21:00): smooth mouse in the game's own mouse look.
#ifdef COD4_MP
// [f2-menus] 2026-11-10 21:40: not 10. The multiplayer program has no cg_drawHUD (the name is not among its strings;
// dev/agents/f2-menus/dvars/COD4_MP_DVARS.md), so that row did nothing there.
// [f2-menus] 2026-11-10 23:45: 7 (names over friendly soldiers): cg_drawFriendlyNames is in multiplayer's list and
// its console takes it in a local match (runs c4mp-map, c4mp-devmap), where every row here was set and given back.
// [f2-menus] 2026-11-11 01:20: 8 (the name under the crosshair, cg_drawCrosshairNames): in multiplayer's list too
// (cheat flagged, which a local match doesn't mind: run c4mp3-map).
// [menus-native] 2026-12-07 portcheat: not 0, 1, 4, 5, 6, 8, 9, 17 (cheat protected in
// multiplayer's program: cg_drawCrosshair, cg_crosshairEnemyColor, aim assist, cg_drawCrosshairNames, cg_drawGun,
// sm_sunEnable; COD4_MP_DVARS.md).
const int kGameOptionRows[] = {2, 3, 7, 11, 12, 13, 14, 15, 16, 18, 19, 20, 21, 22};
#else
// [menus-native] 2026-12-07 portcheat: not 1, 4, 5, 6, 9, 17 (cheat protected in the
// campaign's program: cg_crosshairEnemyColor, aim assist, cg_drawGun, sm_sunEnable; COD4_SP_DVARS.md).
const int kGameOptionRows[] = {0, 2, 3, 10, 11, 12, 13, 14, 15, 16, 18, 19, 20, 21, 22};
#endif
constexpr int kGameOptionRowCount = int(sizeof(kGameOptionRows) / sizeof(kGameOptionRows[0]));

f2::PortSpec Spec() {
  f2::PortSpec s;
  s.graphics_api_setting = "cod4_graphics_api";
  s.pad_shortcut_setting = "cod4_f2_pad_shortcut";
  s.game_options = kGameOptionRows;
  s.game_option_count = kGameOptionRowCount;
#ifdef COD4_MP
  s.game_corpses = false;  // [f2-function] 2026-12-08 shared-gamerows: no ai_corpseCount in multiplayer
#endif
  // ---------------------------------------------------------------------------------------------- VIDEO
  // [waw-decomp] 2026-12-07 Graphics API row dropped: Vulkan only (2026-12-01); the setup tool passes it on Windows.
  s.resolution = [](PageContext& c) { f2::DrawGameDrawSizeRows(c); };  // the 3D scene's own size (IW3 games)
  s.frame_rate = [](PageContext& c) {
    // [f2-menus] 2026-11-11 05:47 the slider ended at 60: this port's game stopped at 60 frames a second by itself (run
    // fpsiw0428: a limit of 120 gave 60). [menus-native] 2026-11-24 up to 1000 again, as the other games' (owner
    // 12:37 "every game needs to be able to function propery regardless of FPS. This is a project wide rule."): the
    // game's own 60 is the CoD4 port's to lift, and a limit above it then applies as set.
    {  // [menus-native] 2026-12-07 portlayout: Call of Duty 3's list, in this port's numbers
      const char* v[] = {"0", "30", "60", "75", "85", "120", "144", "165", "200", "240", "300", "360", "500", "1000"};
      const char* n[] = {"No limit", "30", "60", "75", "85", "120", "144", "165", "200", "240", "300", "360", "500",
                         "1000"};
      if (f2::Choice("Frame rate limit", "cod4_max_fps", v, n, 14, Applies::kAtOnce, &c.restart)) {
        c.dirty = true;
      }
    }
    // [acct2-main] 2026-11-28 "With V-Sync on" was the old row's name for the console's display signal (below)
    Help("The most frames a second the game draws, by a wait at the start of each frame. The mouse turns the "
         "same at any frame rate. With \"Hold the game to the console's display "
         "signal\" on (below), that signal's rate is the limit when it is lower.");
    c.dirty |= f2::Check("Show FPS", "cod4_show_fps", Applies::kAtOnce, &c.restart);
    Help("The game's own frame rate counter in the corner (its cg_drawFPS).");
  };
  s.video_settings = {"cod4_show_fps", "cod4_max_fps", f2::kGameDrawSizeSettings[0],
                      f2::kGameDrawSizeSettings[1]};
  // ---------------------------------------------------------------------------------------------- GAME
  s.view = [](PageContext& c) {
    if (!f2::Has("cod4_fov")) return;
    Section("Field of view");
    bool own = f2::GetDouble("cod4_fov") > 0.0;
    if (ImGui::Checkbox("Use my own field of view", &own)) {
      rex::cvar::SetFlagByName("cod4_fov", own ? "80" : "0");
      c.dirty = true;
    }
    if (own)
      c.dirty |= f2::SliderDouble("Field of view", "cod4_fov", 65.0, 160.0, "%.0f", Applies::kAtOnce, &c.restart);
    Help("Off: the game's own (65 on the console). On: your field of view in degrees, beyond the console's 65-80, "
         "kept every frame so the game's menus and levels can't put it back. Aiming down the sights still zooms "
         "from it.");
  };
#ifdef COD4_MP
  s.movement = [](PageContext& c) {
    Section("Movement");
    const char* v[] = {"60", "0"};
    const char* n[] = {"The Xbox 360's (the same at any frame rate)", "The game's own (lower at high frame rates)"};
    c.dirty |= f2::Choice("Jump height", "cod4_move_snap_hz", v, n, 2, Applies::kAtOnce, &c.restart);
    Help("Multiplayer rounds the player's speed to whole units after every movement step, so the more frames a "
         "second, the lower a jump. The Xbox 360's keeps the rounding to its 60 Hz display, so a jump is as high as "
         "on the console at any frame rate. (The campaign doesn't round, so it needs nothing.)");
  };
  // [f2-menus] 2026-11-11 13:35 waw-decomp's cod4_script_folder (their 13:17; Promod's first step).
  s.options = [](PageContext& c) {
    if (!f2::Has("cod4_script_folder")) return;  // [f2-menus]
    Section("Game scripts");  // [f2-menus]
    c.dirty |= f2::TextRow("Script folder", "cod4_script_folder", &c.restart);  // [f2-menus]
    Help("A folder of game scripts (.gsc) read in place of the game's own where it has them, at the same paths "  // [f2-menus]
         "(for example <folder>/maps/mp/gametypes/_globallogic.gsc), for script mods such as Promod. Empty (the "  // [f2-menus]
         "default) = the game's own scripts only. Scripts are read when a map loads.");  // [f2-menus]
  };
  s.game_settings = {"cod4_fov", "cod4_move_snap_hz", "cod4_script_folder"};
#else
  s.options = [](PageContext& c) {
    Section("Saves");
    c.dirty |= f2::Check("Choose the save device by itself", "cod4_auto_save_device", Applies::kAfterRestart,
                         &c.restart);
    Help("The game's own select_save_device a few seconds after start, so a level never opens the \"Game save "
         "Error\" box because no device was chosen. Applies at the next start.");
  };
  s.game_settings = {"cod4_fov", "cod4_auto_save_device"};
  s.prompts = [](PageContext& c) {
    Section("Cutscene skipping");
    c.dirty |= f2::Check("Skip the start-up films", "cod4_skip_intro_movies", Applies::kAfterRestart, &c.restart);
    Help("The legal screen, Infinity Ward's logo and the intro are left out, so the main menu comes at once. "
         "Applies at the next start.");
  };
  s.interface_settings = {"cod4_skip_intro_movies"};
#endif
  // ---------------------------------------------------------------------------------------------- CONTROLS
  // [acct2-main] 2026-11-28 the game's own mouse look is CONTROLS > Mouse's "Mouse aim" now (f2_mouse_aim.h), as Call
  // of Duty 3's; these rows show with it.
  s.mouse_look_setting = "cod4_mouse_look";
  s.mouse = [](PageContext& c) {
    Help("Call of Duty 4's own PC mouse code: its sensitivity in Options, as on the PC.");
    // [menus-native] 2026-12-08 cod4_mouse_resample has no row (owner: "the f2 menu shouldn't even mention
    // it"): always on, its default; Reset keeps it on.
    // [acct2-main] 2026-11-28 input-port's ADS turn (cod4_ads.cpp) had no row
    f2::DrawAdsRows(c, "cod4_ads_model", "cod4_ads_coefficient", "cod4_ads_percent");
  };
  // [acct2-main] 2026-11-28 input-port's cod4_rumble_with_keys (cod4_rumble.cpp) had no row: Call of Duty 3's row
  s.controller = [](PageContext& c) {
    f2::DrawRumbleWithKeysRow(c, "cod4_rumble_with_keys");
    // [acct2-main] 2026-11-28 cod4_stick_turn_subms (cod4_f2.cpp): the stick's turn by each frame's real time
    c.dirty |= f2::Check("Even stick turning at high frame rates", "cod4_stick_turn_subms", Applies::kAtOnce,
                         &c.restart);
    Help("On (the default): the right stick turns the view, and the aim assist pulls it, by each frame's real "
         "time, so it turns evenly at any frame rate. Off: by the game's whole milliseconds, which make the turn "
         "jolt from frame to frame (a seventh at 144 fps, a third at 300). Every player's stick in split screen. "
         "Applies at once.");
  };
  s.controls_settings = {"cod4_mouse_look", "cod4_mouse_resample", "cod4_ads_model", "cod4_ads_coefficient",
                         "cod4_ads_percent", "cod4_rumble_with_keys",
                         "cod4_stick_turn_subms"};  // [acct2-main] 2026-11-28
  // ---------------------------------------------------------------------------------------------- CONSOLE
  // [menus-native] 2026-11-25 sub-tabs Console, Problems and Logs, as Call of Duty 3's CONSOLE (f2_console.h)
  s.console_page = &g_console_page;
  s.run_command = [](const std::string& command) {
    REXLOG_INFO("f2: console command: {}", command);
    g_commands.Push(command);
  };
  return s;
}

// ------------------------------------------------------------------------------------------------- once a UI frame
// Settings that follow a change made anywhere (F2, the command line, the setup tool), and the test script.
void OnUiFrame(f2::Overlay& overlay) {
  // The frame rate counter: the game's cg_drawFPS follows cod4_show_fps ("set", so it works before the game has
  // registered it). Only a change is sent, so a test's own cg_drawFPS stays.
  static bool shown_fps = false;
  if (REXCVAR_GET(cod4_show_fps) != shown_fps) {
    shown_fps = REXCVAR_GET(cod4_show_fps);
    g_commands.Push(shown_fps ? "set cg_drawFPS 1" : "set cg_drawFPS 0");
  }
  // [f2-menus] 2026-11-11 04:22 the frame rate limit is LimitFrameRate now (the game's frame hook): the com_maxfps this
  // sent did nothing in this program.
  f2::crosshair::Draw();  // the custom crosshair, window open or not
  // [f2-menus] 2026-11-11 00:50 a row given back at a menu is reset once more when a level starts (f2_common.h):
  // the campaign registers 13 of the rows' dvars only then (run menu0011).
  f2::SetLevelRuns(cod4::mouse::InGameplay(), [](std::string command) { g_commands.Push(std::move(command)); });
  f2::SendGameOptions(kGameOptionRows, kGameOptionRowCount, [](std::string command) { g_commands.Push(std::move(command)); });
  f2::SendGameNumbers([](std::string command) { g_commands.Push(std::move(command)); });
  static f2::TestScript script(REXCVAR_GET(cod4_f2_test_script));
  script.Run(overlay, g_commands);
}

}  // namespace

void ConfigureFonts(ImFontAtlas* atlas) {
  f2::LookSettings look;
  look.theme_name = "cod4_ui_theme";
  look.theme = &FLAGS_cod4_ui_theme_storage_;
  look.text_size_name = "cod4_ui_text_size";
  look.text_size = &FLAGS_cod4_ui_text_size_storage_;
  look.opacity_name = "cod4_ui_opacity";
  look.opacity = &FLAGS_cod4_ui_opacity_storage_;
  look.own = {"cod4", "Call of Duty 4", "Call of Duty 4's own menu colors: black panels, white text, pale blue "
                                        "highlights, orange titles.",
              &kCod4Colors};
  f2::SetLook(look);
  f2::version::SetManifest("cod4.json");  // [menus-native] 2026-11-25 INTERFACE's "Show the version number"
  f2::InstallProblemLog();  // [menus-native] 2026-11-25 CONSOLE > Problems: this session's warnings and errors
  f2::ConfigureFonts(atlas);
  REXLOG_INFO("f2: look {} (text {} px, opacity {:.2f})", f2::CurrentTheme().id, REXCVAR_GET(cod4_ui_text_size),
              REXCVAR_GET(cod4_ui_opacity));
}

void ConfigureStyle(ImGuiStyle& imgui_style, rex::ui::Style& ui_style) {
  f2::ApplyTheme(imgui_style);
  const f2::ThemeColors& c = f2::CurrentColors();
  ui_style.settings.warning = c.warn;
  ui_style.console.completion_highlight = ImVec4(c.accent.x, c.accent.y, c.accent.z, 0.45f);
}

void Attach(rex::ui::ImGuiDrawer* drawer, rex::ui::Window* window, std::filesystem::path config_path,
            std::function<void(std::function<void()>)> defer) {
  f2::Overlay::Options options;
  options.spec.title = "CALL OF DUTY 4: MODERN WARFARE";
#ifdef COD4_MP
  options.spec.id = "cod4mp_settings";
#else
  options.spec.id = "cod4_settings";
#endif
  options.spec.pages = f2::PortPages(Spec());  // [acct2-main] 2026-11-28 Call of Duty 3's layout (f2_layout.h)
  options.spec.config_path = std::move(config_path);
  options.pad_shortcut_setting = "cod4_f2_pad_shortcut";
  options.defer = std::move(defer);
  options.on_frame = OnUiFrame;
  g_overlay = std::make_unique<f2::Overlay>(drawer, window, std::move(options));
  // [f2-menus] 2026-11-11 03:20 mouse acceleration, the sensitivity randomizer and the sensitivity scales (owner
  // 02:14, 03:02, 03:09): the mouse file applies them to the game's own mouse look; the scale sets the game's
  // sensitivity dvar through the "Mouse sensitivity (game)" row's settings (a count turns 0.022 degrees x it).
  f2::accel::SetSupported(true);
  f2::accel::SetGameSensitivity("f2_mouse_sens", "f2_mouse_sens_own", 0.022, 0.01, 100.0);
  REXLOG_INFO("f2: ready (F2, or Back + Start held 1 s on a controller)");
}

void Detach() { g_overlay.reset(); }

bool GameGetsInput() { return !g_overlay || g_overlay->GameGetsInput(); }

void NoteConsoleLine(int channel, std::string_view line) { f2::ConsoleLog::Get().Add(channel, line); }

// [acct2-main] 2026-11-28 cod4_stick_turn_subms (see its definition). Each frame's real time is from one frame start
// to the next (LimitFrameRate, right after the frame limit's wait, so it is the limiter's even spacing); the stick's
// deltaTime is scaled from the game's whole milliseconds to it. The difference between the two clocks is carried from
// frame to frame and kept within a millisecond either way, so over any stretch the stick turns as far as the game's
// own milliseconds would have turned it. A frame after one without a stick update (a menu, a load) or after a hitch
// longer than 250 ms takes the game's own time. Every local player's update in one frame gets the same factor (split
// screen). Only the main thread runs these. (World at War's waw_hooks.cpp has the same.)
namespace {
namespace stick_time {
using Clock = std::chrono::steady_clock;
Clock::time_point g_start{}, g_prev_start{};  // this frame's start and the last one's
uint64_t g_frame = 0;                         // frames started
uint64_t g_scaled_frame = ~0ull;              // the frame g_factor was worked out for
uint64_t g_used_frame = ~0ull;                // the last frame that asked for the stick's time
double g_carry_ms = 0.0;                      // the real time less the game's, carried (within +-1 ms)
double g_factor = 1.0;
struct Window {                               // cod4_debug_stick_time
  Clock::time_point since{};
  uint64_t frames = 0;
  double game_ms = 0.0, ours_ms = 0.0, real_ms = 0.0, game_off = 0.0, ours_off = 0.0;
} g_window;

void FrameStart(Clock::time_point now) {
  g_prev_start = g_start;
  g_start = now;
  ++g_frame;
}

void Note(double game_ms, double ours_ms, double real_ms) {
  const int32_t every = REXCVAR_GET(cod4_debug_stick_time);
  if (every <= 0) return;
  Window& w = g_window;
  if (w.since == Clock::time_point{}) w.since = g_start;
  ++w.frames;
  w.game_ms += game_ms;
  w.ours_ms += ours_ms;
  w.real_ms += real_ms;
  w.game_off = std::max(w.game_off, std::fabs(game_ms - real_ms));
  w.ours_off = std::max(w.ours_off, std::fabs(ours_ms - real_ms));
  if (g_start - w.since < std::chrono::seconds(every)) return;
  const double mean = w.real_ms / double(w.frames);
  REXLOG_INFO("cod4: stick time: {} frames, {:.2f} ms a frame; the game's ms {:.0f}, ours {:.1f}, real {:.1f}; a "
              "frame's time off its real time by up to {:.2f} ms ({:.0f} %) with the game's, {:.2f} ms ({:.0f} %) "
              "with cod4_stick_turn_subms {}",
              w.frames, mean, w.game_ms, w.ours_ms, w.real_ms, w.game_off, 100.0 * w.game_off / mean, w.ours_off,
              100.0 * w.ours_off / mean, REXCVAR_GET(cod4_stick_turn_subms) ? "on" : "off");
  w = Window{};
  w.since = g_start;
}

// The stick's deltaTime (seconds; the game's msec x 0.001) for this frame
float Scaled(float delta_time) {
  const double game_ms = double(delta_time) * 1000.0;
  const double msec = std::round(game_ms);
  if (msec < 1.0 || msec > 250.0 || std::fabs(game_ms - msec) > 0.01) return delta_time;  // not whole ms: as it is
  if (g_scaled_frame != g_frame) {  // the frame's first stick update
    const double real_ms = std::chrono::duration<double, std::milli>(g_start - g_prev_start).count();
    double frame_ms = msec;
    if (g_used_frame + 1 != g_frame || g_prev_start == Clock::time_point{} || real_ms <= 0.0 || real_ms > 250.0) {
      g_carry_ms = 0.0;  // the first frame after a pause in the stick's updates, a load or a hitch: the game's time
    } else {
      const double before = g_carry_ms;
      g_carry_ms = std::clamp(g_carry_ms + real_ms - msec, -0.999, 0.999);
      frame_ms = msec + (g_carry_ms - before);  // the real time, unless the carry is at its limit
    }
    g_factor = (REXCVAR_GET(cod4_stick_turn_subms) && frame_ms > 0.0) ? frame_ms / msec : 1.0;
    g_scaled_frame = g_frame;
    Note(msec, msec * g_factor, real_ms);
  }
  g_used_frame = g_frame;
  return float(double(delta_time) * g_factor);
}

// The input's deltaTime (its first float, guest memory, big-endian) by Scaled
void ScaleInput(uint8_t* base, uint32_t input) {
  uint32_t bits;
  std::memcpy(&bits, base + input, sizeof(bits));
  bits = __builtin_bswap32(bits);
  float delta_time;
  std::memcpy(&delta_time, &bits, sizeof(delta_time));
  const float scaled = Scaled(delta_time);
  if (scaled == delta_time) return;
  std::memcpy(&bits, &scaled, sizeof(bits));
  bits = __builtin_bswap32(bits);
  std::memcpy(base + input, &bits, sizeof(bits));
}
}  // namespace stick_time
}  // namespace

// [f2-menus] 2026-11-11 04:22 cod4_max_fps: wait here, at the frame's start, until this frame's time on the host's clock.
// Most of the wait sleeps; the last millisecond yields, so the limit holds to well under a millisecond. A frame that
// ran late moves the schedule on instead of running the next ones fast to catch up. (World at War's waw_frame_start.)
void LimitFrameRate() {
  using clock = std::chrono::steady_clock;
  const int32_t max_fps = REXCVAR_GET(cod4_max_fps);
  if (max_fps <= 0) {
    stick_time::FrameStart(clock::now());  // [acct2-main] 2026-11-28 cod4_stick_turn_subms: the frame's real time
    return;
  }
  static clock::time_point next_frame = clock::now();
  const auto period = std::chrono::nanoseconds(1000000000LL / std::min(max_fps, 1000));
  auto waiting = clock::now();
  if (next_frame + period < waiting) next_frame = waiting;
  while (waiting < next_frame) {
    const auto left = next_frame - waiting;
    if (left > std::chrono::microseconds(1500)) {
      // [acct2-main] 2026-11-28 the SDK's sleep: on Windows a high-resolution waitable timer, which wakes within a
      // fraction of a millisecond whatever the system tick is; std::this_thread::sleep_for is Sleep(ceil(ms)) in
      // llvm-mingw's libc++ (up to ~2 ms late at the 1 ms tick, 15.6 ms when Windows drops the 1 ms request).
      // Linux: nanosleep, as before.
      rex::thread::Sleep(left - std::chrono::milliseconds(1));
    } else {
      std::this_thread::yield();
    }
    waiting = clock::now();
  }
  next_frame += period;
  stick_time::FrameStart(waiting);  // [acct2-main] 2026-11-28 cod4_stick_turn_subms: the frame's real time
}

bool HasCommands() { return g_commands.Has(); }

void TakeCommands(std::vector<std::string>& out) { g_commands.Take(out); }

}  // namespace cod4::f2ui

// ------------------------------------------------------------------------------------------------- crosshair
// [f2-menus] 2026-11-10 The custom crosshair (f2/f2_common.h, f2::crosshair). The game's CG_DrawCrosshair (campaign
// 0x822FBFF8, multiplayer 0x82312308; found in dev/x360-family/cod4_360 as the only reader of cg_crosshairDynamic)
// draws the hip-fire crosshair, after every check of its own, with two calls: the center piece (campaign 0x822FB320,
// multiplayer 0x82311610) and the sides (0x822FBD88 / 0x82312058), both (x f1, y f2, scale f3, local client, weapon,
// color): the local client in r3, the weapon in r4, the color in r5 (World at War, run xh2). With the custom
// crosshair on, the center piece is skipped and the sides' function still runs, so the game
// works out its spread; its four pieces go through ScrPlace_ApplyRect and CG_DrawRotatedPicPhysical, whose hooks
// measure them and leave them undrawn (f2::crosshair's capture). The overlay gets the game's color and spread. The color is looked for in r5 first, then r8, r6, r7: the first that points at four
// numbers between 0 and 1 that aren't all 0. f2_debug_crosshair logs the registers once a second.
namespace {
// [acct2-ocr] 2026-11-14 Special crosshairs (owner 17:06: "vehicle crosshairs, and unique ones like the WAW
// flamethrower"; 17:19: "default should be the game's own"; f2_common.h). CG_DrawCrosshair takes one of three ways
// (dev/x360-family/cod4_360): a turret (the player's flags 0x300) gets the turret weapon's scope overlay
// (CG_DrawAdsOverlay, campaign 0x822FB7F8, multiplayer 0x82311A58) or the turret crosshair (0x822FB690 / 0x82311898);
// a vehicle (campaign only: flag 0x20000 without 0x80000) gets the vehicle's reticle 0x822FB560; on foot, the
// scope's overlay while aiming, else the center piece and the sides, drawn with the weapon's own pictures (the
// weapon in r4, its center picture at +0x21C, the side one at +0x220). The HUD's vehicle reticle (campaign 0x8231F548,
// from CG_OwnerDraw 0x822EB1F0: the pip on a stick) is a vehicle's too. A weapon whose two pictures aren't the pair
// most of the level's weapons share (the weapon table: campaign 0x8339C900, its last index at 0x8379B1F4;
// multiplayer 0x823B9CD8 and 0x85022F98) has a crosshair of its own. Each kind is the game's own unless player 1
// chose Mine, Both or None for it on the CROSSHAIR page; an ordinary weapon's hip-fire crosshair is the custom one.
#ifdef COD4_MP
constexpr f2::crosshair::WeaponTable kWeapons{0x823B9CD8, 0x85022F98, 0x21C, 0x220};
[[maybe_unused]] const bool kSpecialOffered =
    (f2::crosshair::OfferSpecial((1u << f2::xhair::kSpecialOwnCross) | (1u << f2::xhair::kSpecialTurret) |
                                 (1u << f2::xhair::kSpecialScope)),
     true);
#else
constexpr f2::crosshair::WeaponTable kWeapons{0x8339C900, 0x8379B1F4, 0x21C, 0x220};
[[maybe_unused]] const bool kSpecialOffered =
    (f2::crosshair::OfferSpecial((1u << f2::xhair::kSpecialOwnCross) | (1u << f2::xhair::kSpecialTurret) |
                                 (1u << f2::xhair::kSpecialVehicle) | (1u << f2::xhair::kSpecialScope)),
     true);
#endif

// What the hip-fire hooks do for the weapon in r4: an ordinary one gets the custom crosshair, one with a crosshair
// of its own follows its row.
f2::xhair::Plan HipPlan(uint8_t* base, uint32_t weapon) {
  if (!f2::crosshair::Enabled()) return {};
  return f2::crosshair::PlanFor(f2::crosshair::OwnCross(base, kWeapons, weapon) ? f2::xhair::kSpecialOwnCross
                                                                                 : f2::xhair::kHipFire);
}

// `game` runs the game's own function: with the capture on it works out its spread and asks for its four side
// pieces, which the two hooks below it measure and leave undrawn (or, with `keep`, drawn). `notify`: the custom
// crosshair is drawn there.
template <typename Ctx, typename Game>
void CrosshairSides(Ctx& ctx, uint8_t* base, Game game, bool keep = false, bool notify = true) {
  float rgba[4] = {1.0f, 1.0f, 1.0f, 1.0f};
  const uint32_t r[6] = {ctx.r3.u32, ctx.r4.u32, ctx.r5.u32, ctx.r6.u32, ctx.r7.u32, ctx.r8.u32};
  const uint32_t candidates[] = {r[2], r[5], r[3], r[4]};  // r5 (seen 2026-11-10 in World at War), r8, r6, r7
  int found = -1;
  for (int i = 0; i < 4 && found < 0; ++i)
    if (f2::crosshair::ReadGuestColor(base, candidates[i], rgba)) found = i;
  f2::crosshair::CaptureBegin(keep);
  game();
  float spread = 0.0f;
  const int rects = f2::crosshair::CaptureEnd(&spread);
  if (rects > 0 && notify) f2::crosshair::Notify(0, rgba, spread);  // 0: the game chose not to draw (faded out)
  static std::atomic<int64_t> logged{0};
  const int64_t now = std::chrono::duration_cast<std::chrono::seconds>(
                          std::chrono::steady_clock::now().time_since_epoch())
                          .count();
  if (f2::GetBool("f2_debug_crosshair") && logged.exchange(now) != now)
    REXLOG_INFO("f2: crosshair hook: r3 {:08X} r4 {:08X} r5 {:08X} r6 {:08X} r7 {:08X} r8 {:08X}, color from "
                "candidate {} = {:.2f} {:.2f} {:.2f} {:.2f}, {} rectangles, spread {:.2f}, the game's kept {}, "
                "the custom one {}",
                r[0], r[1], r[2], r[3], r[4], r[5], found, rgba[0], rgba[1], rgba[2], rgba[3], rects, spread, keep,
                notify);
}

// The center piece and the sides: the custom crosshair for an ordinary weapon, a weapon's own by its row.
template <typename Ctx, typename Game>
void CenterPiece(Ctx& ctx, uint8_t* base, Game game) {
  if (HipPlan(base, ctx.r4.u32).game) game();
}
template <typename Ctx, typename Game>
void Sides(Ctx& ctx, uint8_t* base, Game game) {
  const f2::xhair::Plan plan = HipPlan(base, ctx.r4.u32);
  if (plan.mine || !plan.game)  // None also goes through the capture, so the game's spread still runs
    CrosshairSides(ctx, base, game, plan.game, plan.mine);
  else
    game();
}
}  // namespace
#ifdef COD4_MP
REX_EXTERN(__imp__sub_82311610);
REX_HOOK_RAW(sub_82311610) {  // the center piece
  CenterPiece(ctx, base, [&] { __imp__sub_82311610(ctx, base); });
}
REX_EXTERN(__imp__sub_82312058);
REX_HOOK_RAW(sub_82312058) {  // the sides
  Sides(ctx, base, [&] { __imp__sub_82312058(ctx, base); });
}
REX_EXTERN(__imp__sub_822B1D58);
REX_HOOK_RAW(sub_822B1D58) {  // ScrPlace_ApplyRect(place r3, &x r4, &y r5, &width r6, &height r7, ...)
  if (f2::crosshair::Capturing()) f2::crosshair::CaptureRect(base, ctx.r4.u32, ctx.r6.u32);
  __imp__sub_822B1D58(ctx, base);
}
REX_EXTERN(__imp__sub_82310460);
REX_HOOK_RAW(sub_82310460) {  // CG_DrawRotatedPicPhysical: the side piece itself
  if (f2::crosshair::Hiding()) return;  // [acct2-ocr] 2026-11-14 was Capturing(): Both keeps it drawn
  __imp__sub_82310460(ctx, base);
}
// [acct2-ocr] 2026-11-14 the special crosshairs' own functions, each the game's own unless player 1 chose otherwise.
REX_EXTERN(__imp__sub_82311898);
REX_HOOK_RAW(sub_82311898) {  // the turret crosshair (local client r3)
  f2::crosshair::RunSpecial(f2::xhair::kSpecialTurret, [&] { __imp__sub_82311898(ctx, base); });
}
REX_EXTERN(__imp__sub_82311A58);
REX_HOOK_RAW(sub_82311A58) {  // CG_DrawAdsOverlay: a scope's overlay, also a scoped turret's
  f2::crosshair::RunSpecial(f2::xhair::kSpecialScope, [&] { __imp__sub_82311A58(ctx, base); });
}
#else
REX_EXTERN(__imp__sub_822FB320);
REX_HOOK_RAW(sub_822FB320) {  // the center piece
  CenterPiece(ctx, base, [&] { __imp__sub_822FB320(ctx, base); });
}
REX_EXTERN(__imp__sub_822FBD88);
REX_HOOK_RAW(sub_822FBD88) {  // the sides
  Sides(ctx, base, [&] { __imp__sub_822FBD88(ctx, base); });
}
REX_EXTERN(__imp__sub_822C2B90);
REX_HOOK_RAW(sub_822C2B90) {  // ScrPlace_ApplyRect(place r3, &x r4, &y r5, &width r6, &height r7, ...)
  if (f2::crosshair::Capturing()) f2::crosshair::CaptureRect(base, ctx.r4.u32, ctx.r6.u32);
  __imp__sub_822C2B90(ctx, base);
}
REX_EXTERN(__imp__sub_822FA318);
REX_HOOK_RAW(sub_822FA318) {  // CG_DrawRotatedPicPhysical: the side piece itself
  if (f2::crosshair::Hiding()) return;  // [acct2-ocr] 2026-11-14 was Capturing(): Both keeps it drawn
  __imp__sub_822FA318(ctx, base);
}
// [acct2-ocr] 2026-11-14 the special crosshairs' own functions, each the game's own unless player 1 chose otherwise.
REX_EXTERN(__imp__sub_822FB690);
REX_HOOK_RAW(sub_822FB690) {  // the turret crosshair (local client r3)
  f2::crosshair::RunSpecial(f2::xhair::kSpecialTurret, [&] { __imp__sub_822FB690(ctx, base); });
}
REX_EXTERN(__imp__sub_822FB560);
REX_HOOK_RAW(sub_822FB560) {  // a vehicle's reticle (local client r3)
  f2::crosshair::RunSpecial(f2::xhair::kSpecialVehicle, [&] { __imp__sub_822FB560(ctx, base); });
}
REX_EXTERN(__imp__sub_8231F548);
REX_HOOK_RAW(sub_8231F548) {  // the HUD's vehicle reticle (an owner draw: the pip on a stick)
  f2::crosshair::RunSpecial(f2::xhair::kSpecialVehicle, [&] { __imp__sub_8231F548(ctx, base); });
}
REX_EXTERN(__imp__sub_822FB7F8);
REX_HOOK_RAW(sub_822FB7F8) {  // CG_DrawAdsOverlay: a scope's overlay, also a scoped turret's
  f2::crosshair::RunSpecial(f2::xhair::kSpecialScope, [&] { __imp__sub_822FB7F8(ctx, base); });
}
#endif

// [acct2-main] 2026-11-28 cod4_stick_turn_subms: AimAssist_UpdateGamePadInput(input r3, output r4), called once a
// usercmd for each local player by CL_GamepadMove (campaign 0x822CDA50, multiplayer 0x822D5510; its only caller,
// right after CL_MouseMove in CL_CreateCmd). The input's first float is deltaTime (CL_GamepadMove stores
// cls.frametime x 0.001 there); the update turns the view by the stick (pitch +4, yaw +16 copied to the output first)
// and the aim assist's pulls by it.
#ifdef COD4_MP
REX_EXTERN(__imp__sub_82341778);
REX_HOOK_RAW(sub_82341778) {
  cod4::f2ui::stick_time::ScaleInput(base, ctx.r3.u32);
  __imp__sub_82341778(ctx, base);
}
#else
REX_EXTERN(__imp__sub_8230AEB8);
REX_HOOK_RAW(sub_8230AEB8) {
  cod4::f2ui::stick_time::ScaleInput(base, ctx.r3.u32);
  __imp__sub_8230AEB8(ctx, base);
}
#endif
