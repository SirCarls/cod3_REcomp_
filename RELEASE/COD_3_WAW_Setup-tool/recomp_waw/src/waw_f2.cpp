// waw - World at War's F2 settings window (see waw_f2.h). [f2-menus]
//
// Every row edits a setting the port or the SDK already has; the only new ones are the window's own look, the
// controller shortcut's switch, the frame rate counter (which sets the game's cg_drawFPS) and a test script.

#include "waw_f2.h"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <string>
#include <utility>

#include <imgui.h>

#include <rex/audio/output_device.h>
#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/ui/style.h>

#include "waw_mouse.h"
#include "f2/f2_common.h"
#include "f2/f2_render_size.h"
#include "f2/f2_console.h"
#include "f2/f2_rows.h"
#include "f2/f2_theme.h"
#include "f2/f2_window.h"
#include "generated/default/waw_pch.h"  // [f2-menus] the crosshair hooks below

REXCVAR_DEFINE_STRING(waw_ui_theme, "waw", "waw/Interface",
                      "Colors of the F2 settings window: waw (World at War's own menus), cod3 (Call of Duty 3's), "
                      "olive, parchment or contrast");
REXCVAR_DEFINE_INT32(waw_ui_text_size, 16, "waw/Interface", "Text size of the F2 settings window, in pixels (14-24)")
    .range(14, 24);
REXCVAR_DEFINE_DOUBLE(waw_ui_opacity, 0.94, "waw/Interface",
                      "How solid the F2 settings window is (0.6 = see the game through it, 1 = solid)")
    .range(0.6, 1.0);
REXCVAR_DEFINE_BOOL(waw_f2_pad_shortcut, true, "waw/Interface",
                    "Back + Start held for a second on a controller opens and closes the F2 settings window");
REXCVAR_DEFINE_BOOL(waw_show_fps, false, "waw",
                    "Show the game's own frame rate counter (sets the game's cg_drawFPS)");
REXCVAR_DEFINE_STRING(waw_f2_test_script, "", "waw",
                      "Debug: F2 window steps for test runs, \"<seconds>:<step>|...\" from the first drawn frame; a "
                      "step is open, close, page <LABEL>, set <setting> <value> (as a row would, then unsaved), "
                      "save, or console <command> (as typed on the CONSOLE page)");

REXCVAR_DECLARE(int32_t, waw_max_fps);

namespace waw::f2ui {

namespace {

// World at War's own menu colors, from its menu files (the mod tools' raw/ui/*.menu and *.inc, read 2026-11-09):
// COLOR_TIER_FRAME 0.118 0.122 0.137 (the panels), COLOR_TITLEBAR 0.145 0.161 0.169, BORDER_COLOR_TIER_FRAME
// 0.35 0.35 0.37, COLOR_TEXT 0.843 (text), COLOR_BODY_TEXT 0.627 0.667 0.675 (descriptions), COLOR_FOCUSED
// 0.953 0.722 0.212 (the focused item's amber), COLOR_TITLE 1 0.8 0.4 (titles), COLOR_RED_TEXT 0.69 0.008 0.008.
// The in-between shades (hover, pressed) are steps between these.
constexpr ImVec4 Rgb(int r, int g, int b, float a = 1.0f) {
  return ImVec4(r / 255.0f, g / 255.0f, b / 255.0f, a);
}
const f2::ThemeColors kWawColors = {
    Rgb(30, 31, 35),     // window: COLOR_TIER_FRAME
    Rgb(34, 36, 40, 0.98f),
    Rgb(46, 48, 54),     // frame
    Rgb(62, 65, 72),
    Rgb(80, 84, 92),
    Rgb(54, 57, 63),     // button
    Rgb(76, 80, 88),
    Rgb(150, 112, 34),   // pressed: COLOR_FOCUSED, darker
    Rgb(37, 41, 43),     // title: COLOR_TITLEBAR
    Rgb(52, 57, 60),
    Rgb(89, 89, 94, 0.8f),  // border: BORDER_COLOR_TIER_FRAME
    Rgb(215, 215, 215),  // text: COLOR_TEXT
    Rgb(160, 170, 172),  // descriptions: COLOR_BODY_TEXT
    Rgb(243, 184, 54),   // accent: COLOR_FOCUSED
    Rgb(255, 204, 102),  // headings: COLOR_TITLE
    Rgb(230, 242, 255, 0.03f),
    Rgb(132, 186, 96),   // good
    Rgb(255, 204, 102),  // warn
    Rgb(214, 48, 40),    // bad: COLOR_RED_TEXT, lightened to read on the dark panels
};

std::unique_ptr<f2::Overlay> g_overlay;
f2::ConsolePage g_console_page;

// Commands for the game's console, from the UI thread to the game's frame hook.
std::mutex g_commands_mutex;
std::vector<std::string> g_commands;
std::atomic<bool> g_has_commands{false};

void QueueCommand(std::string command) {
  std::lock_guard<std::mutex> lock(g_commands_mutex);
  g_commands.push_back(std::move(command));
  g_has_commands.store(true, std::memory_order_release);
}

using f2::Applies;
using f2::Help;
using f2::PageContext;
using f2::Section;

// [acct2-main] 2026-11-28 The pages are the shared ones (f2::PortPages, Call of Duty 3's layout; owner 09:01:
// "Consider Cod3 the "MASTER""); this game gives only its own rows, each where it goes. Moved, not changed, unless
// said: V-Sync is the shared present-mode row (the old "V-Sync" row set the SDK's vsync, the emulated console's
// VBlank: VIDEO > Frame rate, under its own name), field of view is GAME > View, the PC keys CONTROLS > Key bindings,
// the start-up film INTERFACE > Prompts, PERFORMANCE's rows VIDEO > Frame rate and Native code, EMULATION's VIDEO >
// Renderer, GPU speed-ups and SOUND > Audio engine.
// The game's own options this game has (indices into f2::kGameOptions; all nine answered on its console, run dv1).
// [f2-menus] 2026-11-10 20:30: 11 to 16 and 18 to 21 (controller, hints and small effects, the game's picture
// switches; taken by the console with cheats off, run t2022). Not 17: sun shadows are waw_sun_shadows' row here.
// [menus-native] 2026-12-07 portcheat: not 0, 1, 4, 5, 6, 8, 9: cg_drawCrosshair,
// cg_crosshairEnemyColor, the three aim assist dvars, cg_drawCrosshairNames and cg_drawGun are cheat protected in
// this program (WAW_SP_DVARS.md).
const int kGameOptionRows[] = {2, 3, 7, 10,  // 10: the HUD
                               11, 12, 13, 14, 15, 16, 18, 19, 20, 21,
                               22};  // 22 (21:00): smooth mouse in the game's own mouse look
constexpr int kGameOptionRowCount = int(sizeof(kGameOptionRows) / sizeof(kGameOptionRows[0]));

// The keys of the SDK's keyboard pad (CONTROLS > Key bindings), with the PC keys on.
constexpr const char kPadKeysHelp[] =
    "A key for each controller button: in the menus, and in a level for the keys the PC keys don't take (all of them "  // [f2-menus] ctl 14:50
    "with the PC keys off). Several keys go with commas (Semicolon,Space). Names: letters and digits, Space, Return, "
    "Tab, Backspace, Up, Down, Left, Right, Shift+Up, LMB, RMB. Type, then press Enter.";

f2::PortSpec Spec() {
  f2::PortSpec s;
  s.graphics_api_setting = "waw_graphics_api";
  s.pad_shortcut_setting = "waw_f2_pad_shortcut";
  s.game_options = kGameOptionRows;
  s.game_option_count = kGameOptionRowCount;
  // ---------------------------------------------------------------------------------------------- VIDEO
  // [waw-decomp] 2026-12-07 Graphics API row dropped: Vulkan only (2026-12-01); the setup tool passes it on Windows.
  s.resolution = [](PageContext& c) { f2::DrawGameDrawSizeRows(c); };  // the 3D scene's own size (IW3 games)
  s.frame_rate = [](PageContext& c) {
    {  // [menus-native] 2026-12-07 portlayout: Call of Duty 3's list, in this port's numbers
      const char* v[] = {"0", "30", "60", "75", "85", "120", "144", "165", "200", "240", "300", "360", "500", "1000"};
      const char* n[] = {"The game's own", "30", "60", "75", "85", "120", "144", "165", "200", "240", "300", "360",
                         "500", "1000"};
      // [f2-function] 2026-12-08 waw-framelimit: the game's own com_maxfps follows this in OnUiFrame.
      c.dirty |= f2::Choice("Frame rate limit", "waw_max_fps", v, n, 14, Applies::kAtOnce, &c.restart);
    }
    // [acct2-main] 2026-11-28 the limit above 60 needs the console's display signal off (the row below; it was told
    // as "turn V-Sync off", the old row's name for it).
    Help("The most frames a second the game draws, paced on the PC's own clock; the game's speed doesn't change with "
         "it. Above 60, turn off \"Hold the game to the console's display signal\" "
         "below as well.");
    c.dirty |= f2::Check("Show FPS", "waw_show_fps", Applies::kAtOnce, &c.restart);
    Help("The game's own frame rate counter in the corner (its cg_drawFPS).");
  };
  s.quality = [](PageContext& c) {
    {  // [waw-lighting-1215] 2026-12-15 owner: "allow for a toggle to swap between both of them"
      const char* v[] = {"console", "pc"};
      const char* n[] = {"Xbox 360 (the default)", "PC copy"};
      c.dirty |= f2::Choice("Lighting", "waw_lighting", v, n, 2, Applies::kAtOnce, &c.restart);
      Help("How the world's baked light is drawn: as the Xbox 360 draws it, or as the PC copy does. The maps' "
           "light is the same on both; the two copies' shaders read it with slightly different numbers. "
           "Applies at once (native renderer).");
    }
    c.dirty |= f2::Check("Sun shadows", "waw_sun_shadows", Applies::kAtOnce, &c.restart);
    Help("The sun's shadows (the game's sm_sunEnable). Off by default for now: through the GPU emulation they come "
         "out as blue or purple patches and a grid of dots on soldiers, leaves and walls.");
  };
  s.native_code = [](PageContext& c) {  // [acct2-main] 2026-11-28 was PERFORMANCE's "The game's work"
    Section("The game's work");
    c.dirty |= f2::Check("A third scene worker", "waw_extra_worker", Applies::kAfterRestart, &c.restart);
    Help("One more thread for the game's scene work (the Xbox 360 code makes two). Applies after a restart.");
    const char* v[] = {"0", "1", "2"};
    const char* n[] = {"The translated code (default)", "Native code", "Both, compared (for testing)"};
    c.dirty |= f2::Choice("Model skinning", "waw_native_skin", v, n, 3, Applies::kAtOnce, &c.restart);
    Help("How soldiers' and weapons' vertices follow their bones: the game's own code as translated, or the same "
         "work in native code.");
  };
  s.video_settings = {"waw_max_fps", "waw_show_fps", "waw_sun_shadows", "waw_lighting", "waw_extra_worker",
                      "waw_native_skin", f2::kGameDrawSizeSettings[0], f2::kGameDrawSizeSettings[1]};
  // ---------------------------------------------------------------------------------------------- GAME
  s.view = [](PageContext& c) {
    if (!f2::Has("waw_fov")) return;
    Section("Field of view");
    bool own = f2::GetDouble("waw_fov") > 0.0;
    if (ImGui::Checkbox("Use my own field of view", &own)) {
      rex::cvar::SetFlagByName("waw_fov", own ? "80" : "0");
      c.dirty = true;
    }
    if (own) c.dirty |= f2::SliderDouble("Field of view", "waw_fov", 65.0, 160.0, "%.0f", Applies::kAtOnce, &c.restart);
    Help("Off: the game's own (65, set by each level). On: your field of view in degrees, kept every frame even when "
         "a level sets its own.");
  };
  s.movement = [](PageContext& c) {
    Section("Movement");
    {
      const char* v[] = {"60", "0"};
      const char* n[] = {"The Xbox 360's (about 38 units at any frame rate)",
                         "The game's own (lower at high frame rates)"};
      c.dirty |= f2::Choice("Jump height", "waw_move_snap_hz", v, n, 2, Applies::kAtOnce, &c.restart);
      Help("The game cuts the player's speed to whole units after every movement step, so the more frames a second, "
           "the lower a jump (38 units at 30 fps, about 31 at 250 fps and up). The Xbox 360's keeps the cut to its "
           "60 Hz display, so every jump is about 38 units, as on the console.");
    }
    {
      // [acct2-main] 2026-11-28 waw_move_hz is the longest step now (60 by default); the old fixed grid is its own row
      const char* v[] = {"60", "125", "250", "0"};
      const char* n[] = {"At most 17 ms a step (the default)", "At most 8 ms a step", "At most 4 ms a step",
                         "The game's own (one step a frame, up to 66 ms)"};
      c.dirty |= f2::Choice("Movement steps", "waw_move_hz", v, n, 4, Applies::kAtOnce, &c.restart);
      Help("A frame longer than a step is moved in several steps, for the server and the client's prediction alike, "
           "so a walk or a jump is the same at 20 frames a second as at 60 (with the game's own, a jump at 20 fps "
           "rises about 25 units instead of 38). Frames shorter than a step move as the game does.");
      c.dirty |= f2::Check("Fixed step grid", "waw_move_hz_grid", Applies::kAtOnce, &c.restart);
      Help("Every step exactly that long at any frame rate. Above that many frames a second the view then moves "
           "once per step, not every frame.");
    }
  };
  s.options = [](PageContext& c) {
    Section("Title update 7's fixes (redone, no update needed)");
    c.dirty |= f2::Check("Rifle grenade switch fix", "waw_fix_rifle_grenade_switch", Applies::kAtOnce, &c.restart);
    Help("When a weapon change ends on the rifle grenade, the game doesn't start a second change back to the other "
         "weapon.");
    c.dirty |= f2::Check("No vehicle push while climbing", "waw_fix_vehicle_push_while_mantling", Applies::kAtOnce,
                         &c.restart);
    Help("A vehicle doesn't push a player who is climbing over something.");
    {
      const char* v[] = {"2", "1", "0"};
      const char* n[] = {"Just before landing (the update's)", "The whole time in the air", "Off"};
      c.dirty |= f2::Choice("Legs that look crouched", "waw_fix_standing_but_looks_crouched", v, n, 3,
                            Applies::kAtOnce, &c.restart);
      Help("A player who is standing but whose legs still look crouched or prone gets the right legs again while in "
           "the air.");
    }
    c.dirty |= f2::Check("No firing d-pad items by holding fire", "waw_fix_dpad_item_firing", Applies::kAtOnce,
                         &c.restart);
    Help("Holding fire doesn't fire a weapon the game treats as a d-pad item.");
  };
  s.game_settings = {"waw_fov", "waw_move_snap_hz", "waw_move_hz", "waw_move_hz_grid", "waw_fix_rifle_grenade_switch",
                     "waw_fix_vehicle_push_while_mantling", "waw_fix_standing_but_looks_crouched",
                     "waw_fix_dpad_item_firing"};
  // ---------------------------------------------------------------------------------------------- CONTROLS
  // [acct2-main] 2026-11-28 the game's own mouse look is CONTROLS > Mouse's "Mouse aim" now (f2_mouse_aim.h), as Call
  // of Duty 3's; these rows show with it.
  s.mouse_look_setting = "waw_mouse_look";
  s.mouse = [](PageContext& c) {
    Help("World at War's own PC mouse code: its look sensitivity in Options (and sensitivity, m_yaw, m_pitch, "
         "m_filter, cl_mouseAccel in the console), as on the PC.");
    // [menus-native] 2026-12-08 waw_mouse_resample has no row (owner: "the f2 menu shouldn't even mention
    // it"): always on, its default; Reset keeps it on.
    // [acct2-main] 2026-11-28 input-port's ADS turn (waw_ads.cpp) had no row
    f2::DrawAdsRows(c, "waw_ads_model", "waw_ads_coefficient", "waw_ads_percent");
  };
  // [acct2-main] 2026-11-28 input-port's waw_rumble_with_keys (waw_rumble.cpp) had no row: Call of Duty 3's row
  s.controller = [](PageContext& c) {
    f2::DrawRumbleWithKeysRow(c, "waw_rumble_with_keys");
    // [acct2-main] 2026-11-28 waw_stick_turn_subms (waw_hooks.cpp): the stick's turn by each frame's real time
    c.dirty |= f2::Check("Even stick turning at high frame rates", "waw_stick_turn_subms", Applies::kAtOnce,
                         &c.restart);
    Help("On (the default): the right stick turns the view, and the aim assist pulls it, by each frame's real "
         "time, so it turns evenly at any frame rate. Off: by the game's whole milliseconds, which make the turn "
         "jolt from frame to frame (a seventh at 144 fps, a third at 300). Every player's stick in split screen. "
         "Applies at once.");
  };
  s.keys = [](PageContext& c) {
    // [f2-menus] 2026-11-11 ctl 14:50 (owner 14:29: "Check all control options and make sure they work."): the PC
    // keys (waw_keys.cpp, on by default) had no row.
    Section("The PC copy's keys");
    c.dirty |= f2::Check("The PC copy's keys in a level", "waw_pc_keys", Applies::kAtOnce, &c.restart);  // [f2-menus]
    Help("While a level plays, a key the game has a bind for runs that bind, as on the PC: W A S D, Space, C, Ctrl, "  // [f2-menus]
         "Shift (sprint, hold breath), the mouse buttons, R, F, V, G, 4, 1 / 2 and the wheel, Q / E lean, Tab. The "  // [f2-menus]
         "first time a level starts, keys without a bind get these (a key you bound yourself keeps yours); change one "  // [f2-menus]
         "with bind in the CONSOLE page (bind f +activate). Off: every key presses a controller button, as in the "  // [f2-menus]
         "menus.");  // [f2-menus]
  };
  s.pad_keys_help = kPadKeysHelp;
  s.controls_settings = {"waw_mouse_look", "waw_mouse_resample", "waw_pc_keys", "waw_ads_model",
                         "waw_ads_coefficient", "waw_ads_percent", "waw_rumble_with_keys",
                         "waw_stick_turn_subms"};  // [acct2-main] 2026-11-28
  // ---------------------------------------------------------------------------------------------- INTERFACE
  // [menus-native] 2026-11-24 Call of Duty 3's "Skip cutscenes automatically", as Call of Duty 2's and 4's start rows.
  s.prompts = [](PageContext& c) {
    Section("Cutscene skipping");
    c.dirty |= f2::Check("Skip the start-up film", "waw_skip_intro_movies", Applies::kAfterRestart, &c.restart);
    Help("Treyarch's film at start is left out, so the main menu comes at once. Applies at the next start.");
  };
  s.interface_settings = {"waw_skip_intro_movies"};
  // ---------------------------------------------------------------------------------------------- CONSOLE
  // [menus-native] 2026-11-25 sub-tabs Console, Problems and Logs, as Call of Duty 3's CONSOLE (f2_console.h)
  s.console_page = &g_console_page;
  s.run_command = [](const std::string& command) {
    REXLOG_INFO("f2: console command: {}", command);
    QueueCommand(command);
  };
  return s;
}

// ------------------------------------------------------------------------------------------------- once a UI frame
// Settings that follow a change made anywhere (F2, the console, the command line, the setup tool), and the test
// script.
void OnUiFrame(f2::Overlay& overlay) {
  // The frame rate counter: the game's cg_drawFPS follows waw_show_fps ("set", so it works before the game has
  // registered it). Only a change is sent, so a test's own cg_drawFPS stays.
  static bool shown_fps = false;
  if (REXCVAR_GET(waw_show_fps) != shown_fps) {
    shown_fps = REXCVAR_GET(waw_show_fps);
    QueueCommand(shown_fps ? "set cg_drawFPS 1" : "set cg_drawFPS 0");
  }
  // [f2-function] 2026-12-08 waw-framelimit: the game's own frame wait (Com_Frame 0x8223C200) holds three frames to
  // 3 x com_maxfps, and com_maxfps is 85 in this program (dev/agents/f2-menus/dvars/WAW_SP_DVARS.md, asked on its
  // console). So a limit of the port's above 85 (waw_max_fps, waw_hooks.cpp waw_frame_start) gave 85, and before this
  // the game's was turned off only when the F2 row crossed 255, never for a saved value or the setup tool's
  // --waw_max_fps. Now: whenever the port's limit is set (> 0), the port paces alone and com_maxfps is 0, sent again
  // every few seconds as the forced game options are (the game puts archived values back when it loads the player's
  // profile); set back to 0 (the game's own), it is reset to the game's own value once.
  {
    static bool port_paces = false;  // the game starts with its own com_maxfps
    static std::chrono::steady_clock::time_point next_send{};
    const bool wanted = REXCVAR_GET(waw_max_fps) > 0;
    const auto now = std::chrono::steady_clock::now();
    if (wanted != port_paces || (wanted && now >= next_send)) {
      if (wanted)
        QueueCommand("set com_maxfps 0");
      else
        QueueCommand("reset com_maxfps");
      port_paces = wanted;
      next_send = now + std::chrono::seconds(3);
    }
  }

  f2::crosshair::Draw();  // the custom crosshair, window open or not
  // [f2-menus] 2026-11-11 00:50 a row given back at a menu is reset once more when a level starts (f2_common.h);
  // here the three aim assist dvars are the ones the game registers only then (run menu0011).
  f2::SetLevelRuns(waw::mouse::InGameplay(), [](std::string command) { QueueCommand(std::move(command)); });
  f2::SendGameOptions(kGameOptionRows, kGameOptionRowCount, [](std::string command) { QueueCommand(std::move(command)); });
  f2::SendGameNumbers([](std::string command) { QueueCommand(std::move(command)); });

  // waw_f2_test_script ([acct2-main] 2026-11-28: the shared f2::TestScript, as Call of Duty 4, Call of Duty 2 and Black
  // Ops run it, instead of this file's own copy of it, which had drifted: its "page" step didn't take the page names
  // from before the one layout (f2_layout.h), so a test asking for SYSTEM found no page here and did in Call of Duty 4).
  // The steps it types go into this file's own queue (QueueCommand), the one the game's frame hook reads.
  static f2::TestScript script(REXCVAR_GET(waw_f2_test_script));
  static f2::CommandQueue script_commands;
  script.Run(overlay, script_commands);
  if (script_commands.Has()) {
    std::vector<std::string> typed;
    script_commands.Take(typed);
    for (std::string& command : typed) QueueCommand(std::move(command));
  }
}

}  // namespace

void ConfigureFonts(ImFontAtlas* atlas) {
  f2::LookSettings look;
  look.theme_name = "waw_ui_theme";
  look.theme = &FLAGS_waw_ui_theme_storage_;
  look.text_size_name = "waw_ui_text_size";
  look.text_size = &FLAGS_waw_ui_text_size_storage_;
  look.opacity_name = "waw_ui_opacity";
  look.opacity = &FLAGS_waw_ui_opacity_storage_;
  look.own = {"waw", "World at War", "World at War's own menu colors: dark steel panels, amber highlights.",
              &kWawColors};
  f2::SetLook(look);
  f2::version::SetManifest("waw.json");  // [menus-native] 2026-11-25 INTERFACE's "Show the version number"
  f2::InstallProblemLog();  // [menus-native] 2026-11-25 CONSOLE > Problems: this session's warnings and errors
  f2::ConfigureFonts(atlas);
  REXLOG_INFO("f2: look {} (text {} px, opacity {:.2f})", f2::CurrentTheme().id, REXCVAR_GET(waw_ui_text_size),
              REXCVAR_GET(waw_ui_opacity));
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
  options.spec.title = "CALL OF DUTY: WORLD AT WAR";
  options.spec.id = "waw_settings";
  options.spec.config_path = std::move(config_path);
  options.spec.pages = f2::PortPages(Spec());  // [acct2-main] 2026-11-28 Call of Duty 3's layout (f2_layout.h)
  options.pad_shortcut_setting = "waw_f2_pad_shortcut";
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

bool HasCommands() { return g_has_commands.load(std::memory_order_acquire); }

void TakeCommands(std::vector<std::string>& out) {
  std::lock_guard<std::mutex> lock(g_commands_mutex);
  out.swap(g_commands);
  g_commands.clear();
  g_has_commands.store(false, std::memory_order_release);
}

}  // namespace waw::f2ui

// ------------------------------------------------------------------------------------------------- crosshair
// [f2-menus] 2026-11-10 The custom crosshair (f2/f2_common.h, f2::crosshair). CG_DrawCrosshair (0x82105D30, names
// from dev/waw-decomp/x360_sp) draws the hip-fire crosshair, after every check of its own, with two calls: the
// center piece 0x821058D0 and CG_DrawReticleSides 0x82105AE8, both (x f1, y f2, scale f3, local client, weapon,
// color): the local client in r3, the weapon in r4, the color in r5 (World at War, run xh2). With the custom
// crosshair on, the center piece is skipped and the sides' function still runs, so the game
// works out its spread; its four pieces go through ScrPlace_ApplyRect and CG_DrawRotatedPicPhysical, whose hooks
// measure them and leave them undrawn (f2::crosshair's capture). The overlay gets the game's color and spread. The color is looked for in r5 first, then r8, r6, r7: the first that points at four
// numbers between 0 and 1 that aren't all 0. f2_debug_crosshair logs the
// registers once a second.
namespace {
// [acct2-ocr] 2026-11-14 Special crosshairs (owner 17:06: "vehicle crosshairs, and unique ones like the WAW
// flamethrower"; 17:19: "default should be the game's own"; f2_common.h). CG_DrawCrosshair (names from
// dev/waw-decomp/x360_sp) takes one of three ways: a turret (the player's flags 0x300) gets the turret weapon's scope
// overlay (CG_DrawAdsOverlay 0x82104F38) or CG_DrawTurretCrossHair 0x82105490; a vehicle (flag 0x4000) gets
// CG_DrawReticleCenter 0x82105668; on foot, the scope's overlay while aiming (CG_DrawWeapReticle calls
// CG_DrawAdsOverlay), else the center piece and the sides, drawn with the weapon's own pictures (the weapon in r4,
// its center picture at +0x29C, the side one at +0x2A0). The HUD's vehicle reticle (CG_DrawVehicleReticle 0x82128788,
// from CG_OwnerDraw: the pip on a stick and the bouncing diamond) is a vehicle's too. A weapon whose two pictures
// aren't the pair most of the level's weapons share (the weapon table bg_weaponDefs 0x824CE208, its last index at
// 0x824CEC48) has a crosshair of its own: the flamethrower. Each kind is the game's own unless player 1 chose Mine,
// Both or None for it on the CROSSHAIR page; an ordinary weapon's hip-fire crosshair is the custom one, as before.
constexpr f2::crosshair::WeaponTable kWeapons{0x824CE208, 0x824CEC48, 0x29C, 0x2A0};
[[maybe_unused]] const bool kSpecialOffered =
    (f2::crosshair::OfferSpecial((1u << f2::xhair::kSpecialOwnCross) | (1u << f2::xhair::kSpecialTurret) |
                                 (1u << f2::xhair::kSpecialVehicle) | (1u << f2::xhair::kSpecialScope)),
     true);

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
}  // namespace
REX_EXTERN(__imp__sub_821058D0);
REX_HOOK_RAW(sub_821058D0) {
  if (!HipPlan(base, ctx.r4.u32).game) return;  // the center piece: the custom crosshair has its own
  __imp__sub_821058D0(ctx, base);
}
REX_EXTERN(__imp__sub_82105AE8);
REX_HOOK_RAW(sub_82105AE8) {
  const f2::xhair::Plan plan = HipPlan(base, ctx.r4.u32);
  if (plan.mine || !plan.game) {  // [acct2-ocr] None also goes through the capture, so the game's spread still runs
    CrosshairSides(ctx, base, [&] { __imp__sub_82105AE8(ctx, base); }, plan.game, plan.mine);
    return;
  }
  __imp__sub_82105AE8(ctx, base);
}
REX_EXTERN(__imp__sub_82146A00);
REX_HOOK_RAW(sub_82146A00) {  // ScrPlace_ApplyRect(place r3, &x r4, &y r5, &width r6, &height r7, ...)
  if (f2::crosshair::Capturing()) f2::crosshair::CaptureRect(base, ctx.r4.u32, ctx.r6.u32);
  __imp__sub_82146A00(ctx, base);
}
REX_EXTERN(__imp__sub_82106170);
REX_HOOK_RAW(sub_82106170) {  // CG_DrawRotatedPicPhysical: the side piece itself
  if (f2::crosshair::Hiding()) return;  // [acct2-ocr] 2026-11-14 was Capturing(): Both keeps it drawn
  __imp__sub_82106170(ctx, base);
}
// [acct2-ocr] 2026-11-14 the special crosshairs' own functions, each the game's own unless player 1 chose otherwise.
REX_EXTERN(__imp__sub_82105490);
REX_HOOK_RAW(sub_82105490) {  // CG_DrawTurretCrossHair(local client r3)
  f2::crosshair::RunSpecial(f2::xhair::kSpecialTurret, [&] { __imp__sub_82105490(ctx, base); });
}
REX_EXTERN(__imp__sub_82105668);
REX_HOOK_RAW(sub_82105668) {  // CG_DrawReticleCenter(local client r3): a vehicle's crosshair
  f2::crosshair::RunSpecial(f2::xhair::kSpecialVehicle, [&] { __imp__sub_82105668(ctx, base); });
}
REX_EXTERN(__imp__sub_82128788);
REX_HOOK_RAW(sub_82128788) {  // CG_DrawVehicleReticle: the HUD's vehicle reticle (an owner draw)
  f2::crosshair::RunSpecial(f2::xhair::kSpecialVehicle, [&] { __imp__sub_82128788(ctx, base); });
}
REX_EXTERN(__imp__sub_82104F38);
REX_HOOK_RAW(sub_82104F38) {  // CG_DrawAdsOverlay: a scope's overlay, also a scoped turret's
  f2::crosshair::RunSpecial(f2::xhair::kSpecialScope, [&] { __imp__sub_82104F38(ctx, base); });
}

// [menus-native] 2026-11-24 The campaign's start-up film, left out with waw_skip_intro_movies (default off, as Call of
// Duty 3's cod3_skip_movies, Call of Duty 2's and Call of Duty 4's cod*_skip_intro_movies). World at War has no
// COM_PlayIntroMovies of its own: Com_Init 0x8223CC68 queues "cinematic treyarch\n" (0x82030C34, referenced only at
// 0x8223D2B0) through Cbuf_AddText 0x82238978 when neither launch byte is set (0x8363F9D0, 0x8363F64C), the game
// isn't dedicated, com_introPlayed (dvar at 0x831B9080) is false and one more switch is on (dev/waw-decomp/x360_sp,
// 82230000.c). The hook drops only that one text, by its address, so the launch-data path and every other command
// stay the game's. The multiplayer program has no start-up film (no "cinematic treyarch" in its image).
REXCVAR_DEFINE_BOOL(waw_skip_intro_movies, false, "waw",
                    "Campaign: skip the start-up film (Treyarch's), so the main menu comes at once");
REX_EXTERN(__imp__sub_82238978);
REX_HOOK_RAW(sub_82238978) {  // Cbuf_AddText(local client r3, text r4)
  constexpr uint32_t kIntroFilm = 0x82030C34u;  // "cinematic treyarch\n"
  if (ctx.r4.u32 == kIntroFilm && REXCVAR_GET(waw_skip_intro_movies)) {
    REXLOG_INFO("waw: start-up film skipped (waw_skip_intro_movies)");
    return;
  }
  __imp__sub_82238978(ctx, base);
}
