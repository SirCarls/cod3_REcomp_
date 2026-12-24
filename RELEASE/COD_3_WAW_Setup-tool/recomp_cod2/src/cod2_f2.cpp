// cod2 / cod2mp - Call of Duty 2's F2 settings window (see cod2_f2.h). [f2-menus]
//
// Rows edit settings the port or the SDK already has, or one of the game's own dvars through its console (the
// PC copy's Game options: crosshair, subtitles, blood; read from the PC copy's ui/options_game.menu, see
// claude/sprint-cod2-bro-classic-design.md). New here: the window's own look, the controller shortcut's switch, the
// field of view (the game's cg_fov) and a test script. SOUND, INTERFACE, EMULATION and most of CONTROLS are the
// shared pages (../recomp/src/f2/f2_common.h).
//
// CONTROLS has the PC copy's Look options (sensitivity, invert, smoothing; free look is always on), the switch for
// its keys (cod2_pc_input.h) and a row for each action of the PC copy's controls menus: click the row's button, then
// press the key or mouse button for it (the rows edit the one setting cod2_pc_binds). CROSSHAIR is the shared custom
// crosshair ([menus-native] 2026-11-24), with its hooks at the end of this file.

#include "cod2_f2.h"

#include <cctype>
#include <atomic>  // [menus-native] the crosshair hooks' log clock
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <imgui.h>

#include <rex/cvar.h>
#include <rex/hook.h>  // [menus-native] the crosshair hooks at the end of this file
#include <rex/logging.h>
#include <rex/ui/style.h>

#include "cod2_pc_input.h"
#include "f2/f2_common.h"
#include "f2/f2_console.h"
#include "f2/f2_rows.h"
#include "f2/f2_theme.h"
#include "f2/f2_window.h"

REXCVAR_DEFINE_STRING(cod2_ui_theme, "cod2", "cod2/Interface",
                      "Colors of the F2 settings window: cod2 (Call of Duty 2's), cod3 (Call of Duty 3's), olive, "
                      "parchment or contrast");
REXCVAR_DEFINE_INT32(cod2_ui_text_size, 16, "cod2/Interface", "Text size of the F2 settings window, in pixels (14-24)")
    .range(14, 24);
REXCVAR_DEFINE_DOUBLE(cod2_ui_opacity, 0.94, "cod2/Interface",
                      "How solid the F2 settings window is (0.6 = see the game through it, 1 = solid)")
    .range(0.6, 1.0);
REXCVAR_DEFINE_BOOL(cod2_f2_pad_shortcut, true, "cod2/Interface",
                    "Back + Start held for a second on a controller opens and closes the F2 settings window");
REXCVAR_DEFINE_INT32(cod2_fov, 0, "cod2/Display",
                     "Field of view in degrees, through the game's own cg_fov (0 = leave the game's own alone)")
    .range(0, 160);
// [f2-menus] 2026-11-10 21:40 as Call of Duty 4's and World at War's row (FEATURES.md gap 2)
REXCVAR_DEFINE_BOOL(cod2_show_fps, false, "cod2/Display",
                    "Show the game's own frame rate counter (sets the game's cg_drawFPS)");
REXCVAR_DEFINE_STRING(cod2_f2_test_script, "", "cod2/Debug",
                      "Debug: F2 window steps for test runs, \"<seconds>:<step>|...\" from the first drawn frame; a "
                      "step is open, close, page <LABEL>, set <setting> <value> (as a row would, then unsaved), "
                      "save, or console <command> (as typed on the CONSOLE page)");

namespace cod2::f2ui {

namespace {

// Call of Duty 2's look: dark olive-brown panels, off-white text and the menus' gold for headings. NOT counted from
// the game's own menus yet (Call of Duty 4's and World at War's were, with tools/ff_colors.py); chosen by eye from
// the game's palette, to be replaced by counted colors.
constexpr ImVec4 Rgb(int r, int g, int b, float a = 1.0f) {
  return ImVec4(r / 255.0f, g / 255.0f, b / 255.0f, a);
}
const f2::ThemeColors kCod2Colors = {
    Rgb(18, 17, 13),         // window
    Rgb(24, 23, 18, 0.98f),  // popup
    Rgb(40, 38, 30),         // frame
    Rgb(64, 60, 46),         //   hovered
    Rgb(86, 80, 60),         //   pressed
    Rgb(48, 45, 35),         // button
    Rgb(70, 65, 49),
    Rgb(104, 94, 62),        //   pressed
    Rgb(10, 10, 8),          // title
    Rgb(28, 26, 20),
    Rgb(82, 76, 58, 0.8f),   // border
    Rgb(236, 232, 218),      // text
    Rgb(170, 164, 146),      // descriptions
    Rgb(214, 180, 96),       // accent: gold
    Rgb(228, 196, 112),      // headings and check marks
    Rgb(236, 232, 218, 0.05f),  // every other row
    Rgb(132, 200, 110),      // good
    Rgb(228, 196, 112),      // warn
    Rgb(230, 72, 56),        // bad
};

std::unique_ptr<f2::Overlay> g_overlay;
f2::ConsolePage g_console_page;
f2::CommandQueue g_commands;

using f2::Applies;
using f2::Help;
using f2::PageContext;
using f2::Section;

// [f2-menus] 2026-11-11 07:35 (moved up: the VIDEO page draws the picture switches of this list)
// The game's own options (indices into f2::kGameOptions): the PC copy's Game options (crosshair, subtitles, blood)
// and the Xbox 360's aim assist. Both programs have all seven dvars (dev/waw-decomp/cod2_360/{sp,mp}/globals.tsv).
#ifdef COD2_MP
// [f2-menus] 2026-11-10 22:25: multiplayer's dvar list is made (dev/agents/f2-menus/dvars/COD2_MP_DVARS.md): it has
// the dvars of 11 to 16 too, and cg_drawCrosshairNames (8), which the campaign lacks. Not 10: cg_drawHUD is the
// campaign's only.
// [menus-native] 2026-12-07 portcheat: not 1, 4, 5, 6, 9 (cheat protected:
// cg_crosshairEnemyColor, aim assist, cg_drawGun).
const int kGameOptionRows[] = {0, 2, 3, 8, 11, 12, 13, 14, 15, 16,
                               23, 24, 25, 26};  // [f2-menus] 2026-11-11 07:50 the picture switches (VIDEO page)
#else
// [f2-menus] 2026-11-10 20:30: 11 to 16 (controller, hints and small effects), all in the campaign's dvar list
// (dev/agents/f2-menus/dvars/COD2_SP_DVARS.md).
// [menus-native] 2026-12-07 portcheat: not 1, 4, 5, 6, 9 (cheat protected:
// cg_crosshairEnemyColor, aim assist, cg_drawGun).
const int kGameOptionRows[] = {0, 2, 3, 10,  // 10: the HUD
                               11, 12, 13, 14, 15, 16,
                               23, 24, 25, 26};  // [f2-menus] 2026-11-11 07:35 the picture switches (VIDEO page)
#endif
// [acct2-main] 2026-11-28 each row is shown and reset where its place says (f2::kGameOptions); the picture switches
// (23 to 26) are VIDEO > Quality's.
constexpr int kGameOptionRowCount = int(sizeof(kGameOptionRows) / sizeof(kGameOptionRows[0]));

// ------------------------------------------------------------------------------------------------- CONTROLS
// The keys of cod2_pc_keys, a row an action. The actions are the PC copy's controls menus (ui/options_move.menu,
// options_shoot.menu, options_look.menu, options_misc.menu, read with dev/agents/f2-menus/tools/cod2_pc_options.py);
// what each command does was checked by pressing it in a level and reading the usercmd (runs cod2pc1, cod2bd2:
// +speed aims only while held, +movedown and +prone hold the stance, lowerstance goes stand, crouch, prone a press,
// +melee_breath is melee and hold breath in one). Left out: the PC menus' +moveup (the same as +gostand), the
// keyboard look and turn commands, and the screenshot.
struct KeyAction {
  const char* label;
  const char* command;
};
const KeyAction kMoveActions[] = {
    {"Forward", "+forward"},          {"Backwards", "+back"},           {"Left", "+moveleft"},
    {"Right", "+moveright"},          {"Lean left", "+leanleft"},       {"Lean right", "+leanright"},
    {"Stand up / jump", "+gostand"},  {"Crouch", "gocrouch"},           {"Go prone", "goprone"},
    {"Crouch (toggle)", "togglecrouch"}, {"Prone (toggle)", "toggleprone"},
    {"Crouch (while held)", "+movedown"}, {"Prone (while held)", "+prone"},
    {"Lower stance", "lowerstance"},  {"Raise stance", "raisestance"},
};
const KeyAction kFightActions[] = {
    {"Fire", "+attack"},              {"Aim down the sight (toggle)", "toggleads"},
    {"Aim down the sight (while held)", "+speed"},
    {"Next weapon", "weapnext"},      {"Reload", "+reload"},            {"Use", "+activate"},
    {"Frag grenade", "+frag"},        {"Smoke grenade", "+smoke"},      {"Melee", "+melee"},
    {"Hold breath", "+holdbreath"},   {"Melee and hold breath (the PC's Shift)", "+melee_breath"},
    {"Binoculars", "+binoculars"},    {"Objectives", "+scores"},
};

struct KeyBind {
  std::string key;
  std::string command;
};

std::vector<KeyBind> ParseBinds(const std::string& text) {
  std::vector<KeyBind> binds;
  size_t at = 0;
  while (at < text.size()) {
    size_t end = text.find(';', at);
    if (end == std::string::npos) end = text.size();
    const std::string item = text.substr(at, end - at);
    at = end + 1;
    const size_t eq = item.find('=');
    if (eq == std::string::npos || eq == 0 || eq + 1 >= item.size()) continue;
    binds.push_back({item.substr(0, eq), item.substr(eq + 1)});
  }
  return binds;
}

std::string JoinBinds(const std::vector<KeyBind>& binds) {
  std::string text;
  for (const KeyBind& b : binds) text += (text.empty() ? "" : ";") + b.key + "=" + b.command;
  return text;
}

bool SameKey(const std::string& a, const std::string& b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i)
    if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) return false;
  return true;
}

// The name cod2_pc_binds has for a key Dear ImGui reports ("" for one that can't be bound: Escape, F2, the rest).
std::string BindKeyName(ImGuiKey key) {
  if (key >= ImGuiKey_A && key <= ImGuiKey_Z) return std::string(1, char('A' + (key - ImGuiKey_A)));
  if (key >= ImGuiKey_0 && key <= ImGuiKey_9) return std::string(1, char('0' + (key - ImGuiKey_0)));
  if (key >= ImGuiKey_F1 && key <= ImGuiKey_F12) {
    const int f = 1 + (key - ImGuiKey_F1);
    return f == 2 ? std::string() : "F" + std::to_string(f);
  }
  switch (key) {
    case ImGuiKey_LeftShift:
    case ImGuiKey_RightShift: return "Shift";
    case ImGuiKey_LeftCtrl:
    case ImGuiKey_RightCtrl: return "Ctrl";
    case ImGuiKey_LeftAlt:
    case ImGuiKey_RightAlt: return "Alt";
    case ImGuiKey_Space: return "Space";
    case ImGuiKey_Tab: return "Tab";
    case ImGuiKey_Enter: return "Enter";
    case ImGuiKey_CapsLock: return "CapsLock";
    case ImGuiKey_Backspace: return "Backspace";
    case ImGuiKey_LeftArrow: return "Left";
    case ImGuiKey_RightArrow: return "Right";
    case ImGuiKey_UpArrow: return "Up";
    case ImGuiKey_DownArrow: return "Down";
    case ImGuiKey_Insert: return "Ins";
    case ImGuiKey_Delete: return "Del";
    case ImGuiKey_Home: return "Home";
    case ImGuiKey_End: return "End";
    case ImGuiKey_PageUp: return "PgUp";
    case ImGuiKey_PageDown: return "PgDn";
    case ImGuiKey_MouseLeft: return "Mouse1";
    case ImGuiKey_MouseRight: return "Mouse2";
    case ImGuiKey_MouseMiddle: return "Mouse3";
    case ImGuiKey_MouseX1: return "Mouse4";
    case ImGuiKey_MouseX2: return "Mouse5";
    default: return std::string();
  }
}

// The row that waits for a key, if any: its command, whether the key is added to the action's keys or replaces
// them, and the frames that keep one click from counting twice.
std::string g_listen_command;
bool g_listen_add = false;
bool g_listen_armed = false;  // every mouse button was up once since the row's button was clicked
int g_listen_frame = -1;      // the last frame the rows were drawn while one waited
int g_listen_done_frame = -1;  // the frame a key was taken (the same press mustn't click a button too)

// Once a frame, before the rows: the key or mouse button pressed for the row that waits. True when the keys changed.
bool TakeListenedKey(std::vector<KeyBind>& binds) {
  const int frame = ImGui::GetFrameCount();
  if (g_listen_command.empty()) return false;
  if (g_listen_frame >= 0 && frame > g_listen_frame + 1) {  // the page wasn't drawn: the window or page changed
    g_listen_command.clear();
    g_listen_frame = -1;
    return false;
  }
  g_listen_frame = frame;
  if (!g_listen_armed) {
    if (!ImGui::IsAnyMouseDown()) g_listen_armed = true;
    return false;
  }
  if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
    g_listen_command.clear();
    g_listen_frame = -1;
    g_listen_done_frame = frame;
    return false;
  }
  std::string name;
  for (int k = ImGuiKey_NamedKey_BEGIN; k < ImGuiKey_NamedKey_END && name.empty(); ++k) {
    const ImGuiKey key = static_cast<ImGuiKey>(k);
    if (ImGui::IsKeyPressed(key, false)) name = BindKeyName(key);
  }
  if (name.empty()) {
    const float wheel = ImGui::GetIO().MouseWheel;
    if (wheel > 0.0f) name = "MWheelUp";
    if (wheel < 0.0f) name = "MWheelDown";
  }
  if (name.empty()) return false;
  // A key has one action: it leaves the one it was on. Without "+", it replaces the action's other keys.
  for (size_t i = binds.size(); i-- > 0;)
    if (SameKey(binds[i].key, name) || (!g_listen_add && binds[i].command == g_listen_command))
      binds.erase(binds.begin() + static_cast<std::ptrdiff_t>(i));
  binds.push_back({name, g_listen_command});
  REXLOG_INFO("f2: key {} = {}", name, g_listen_command);
  g_listen_command.clear();
  g_listen_frame = -1;
  g_listen_done_frame = frame;
  return true;
}

// One action's row: a button with its keys (click, then press the new key), "+" to add a second key, "x" for none.
bool KeyRow(const KeyAction& action, std::vector<KeyBind>& binds) {
  bool changed = false;
  std::string keys;
  for (const KeyBind& b : binds)
    if (b.command == action.command) keys += (keys.empty() ? "" : ", ") + b.key;
  const bool listening = g_listen_command == action.command;
  const bool clickable = ImGui::GetFrameCount() > g_listen_done_frame + 1;
  ImGui::PushID(action.command);
  const std::string text =
      listening ? std::string("Press a key or mouse button (Esc: leave it)") : (keys.empty() ? "(no key)" : keys);
  const float width = ImGui::CalcItemWidth();
  const float small = ImGui::GetFrameHeight();
  const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
  if (ImGui::Button((text + "##key").c_str(), ImVec2(width - 2.0f * (small + spacing), 0.0f)) && clickable) {
    g_listen_command = action.command;
    g_listen_add = false;
    g_listen_armed = false;
    g_listen_frame = -1;
  }
  ImGui::SameLine(0.0f, spacing);
  if (ImGui::Button("+", ImVec2(small, 0.0f)) && clickable) {
    g_listen_command = action.command;
    g_listen_add = true;
    g_listen_armed = false;
    g_listen_frame = -1;
  }
  if (ImGui::IsItemHovered()) ImGui::SetTooltip("Add another key for this");
  ImGui::SameLine(0.0f, spacing);
  if (ImGui::Button("x", ImVec2(small, 0.0f)) && clickable && !keys.empty()) {
    for (size_t i = binds.size(); i-- > 0;)
      if (binds[i].command == action.command) binds.erase(binds.begin() + static_cast<std::ptrdiff_t>(i));
    changed = true;
  }
  if (ImGui::IsItemHovered()) ImGui::SetTooltip("No key for this");
  ImGui::SameLine(0.0f, spacing);
  ImGui::TextUnformatted(action.label);
  ImGui::PopID();
  return changed;
}

void DrawKeyRows(PageContext& g) {
  std::vector<KeyBind> binds = ParseBinds(f2::Get("cod2_pc_binds"));
  bool changed = TakeListenedKey(binds);
  Section("Keys in a level: moving");
  for (const KeyAction& action : kMoveActions) changed |= KeyRow(action, binds);
  Section("Keys in a level: fighting");
  for (const KeyAction& action : kFightActions) changed |= KeyRow(action, binds);
  Help("Click an action's button, then press the key or mouse button for it (a wheel notch counts too). + adds a "
       "second key, x leaves the action without one. A key does one thing: giving it to an action takes it from "
       "the one it had. Escape, F2 and the console key can't be used.");
#ifndef COD2_MP
  Help("Sprint is Left Shift, or the left stick pressed in, and can't be moved yet.");
#endif
  if (changed) {
    rex::cvar::SetFlagByName("cod2_pc_binds", JoinBinds(binds));
    g.dirty = true;
  }
}

// [acct2-main] 2026-11-28 The pages are the shared ones (f2::PortPages, Call of Duty 3's layout; owner 09:01:
// "Consider Cod3 the "MASTER""); this game gives only its own rows, each where it goes. Moved, not changed, unless
// said: V-Sync is the shared present-mode row (the old "V-Sync" row set the SDK's vsync, the emulated console's VBlank,
// which this port runs at 1000 Hz: VIDEO > Frame rate, under its own name), the native renderer VIDEO > Renderer,
// field of view GAME > View, sprint and movement GAME > Movement, the PC keys CONTROLS > Key bindings, the start-up
// films INTERFACE > Prompts, PERFORMANCE's rows VIDEO > Frame rate, EMULATION's VIDEO > Renderer, GPU speed-ups and
// SOUND > Audio engine.
f2::PortSpec Spec() {
  f2::PortSpec s;
  s.graphics_api_setting = "cod2_graphics_api";
  s.pad_shortcut_setting = "cod2_f2_pad_shortcut";
  s.game_options = kGameOptionRows;
  s.game_option_count = kGameOptionRowCount;
  // [f2-function] 2026-12-08 shared-gamerows: cod2_pc_input.cpp sets the game's sensitivity from this port's own
  // cod2_mouse_sensitivity row, so the shared one would be put back at once.
  s.game_mouse_sensitivity = false;
#ifdef COD2_MP
  s.game_corpses = false;  // no ai_corpseCount in multiplayer (COD2_MP_DVARS.md)
#endif
  s.game_brightness = false;  // r_gamma only: the campaign has no r_brightness
  s.console_vsync_note = "This port runs that signal itself, so the frame rate limit is the one that counts.";
  // ---------------------------------------------------------------------------------------------- VIDEO
  // [waw-decomp] 2026-12-07 Graphics API row dropped: Vulkan only (2026-12-01); the setup tool passes it on Windows.
  s.frame_rate = [](PageContext& c) {
    if (f2::Has("cod2_max_fps")) {
      {  // [menus-native] 2026-12-07 portlayout: Call of Duty 3's list, in this port's numbers
        const char* v[] = {"60", "0", "30", "75", "85", "120", "144", "165", "200", "240", "300", "360", "500"};
        const char* n[] = {"The game's own (60)", "No limit", "30", "75", "85", "120", "144", "165", "200", "240",
                           "300", "360", "500"};
        if (f2::Choice("Frame rate limit", "cod2_max_fps", v, n, 13, Applies::kAtOnce, &c.restart)) {
          c.dirty = true;
        }
      }
      Help("The most frames a second the game draws. The player's "
           "movement keeps its own fixed steps, so jumps and speeds don't change with it.");
    }
    c.dirty |= f2::Check("Show FPS", "cod2_show_fps", Applies::kAtOnce, &c.restart);  // [f2-menus] 21:40
    Help("The game's own frame rate counter in the corner (its cg_drawFPS).");
  };
  // [f2-menus] 2026-11-11 13:35 waw-decomp's cod2_native_vulkan (their 13:17), as Call of Duty 3's row.
  s.renderer = [](PageContext& c) {
    if (!f2::Has("cod2_native_vulkan")) return;  // [f2-menus]
    Section("Renderer");
    if (f2::Check("Native renderer (Vulkan)", "cod2_native_vulkan", Applies::kAfterRestart, &c.restart)) {  // [f2-menus]
      c.dirty = true;  // [f2-menus]
#ifdef _WIN32
      if (f2::GetBool("cod2_native_vulkan") && f2::Has("cod2_graphics_api") &&  // [f2-menus]
          f2::Get("cod2_graphics_api") == "d3d12")  // [f2-menus]
        rex::cvar::SetFlagByName("cod2_graphics_api", "vulkan");  // [f2-menus] it draws through Vulkan
#endif
    }  // [f2-menus]
    Help("On: the port's own Vulkan renderer draws the game, and the Xbox 360 GPU emulation is off. Off (the "  // [f2-menus]
         "default): the emulated Xbox 360 GPU draws it, as the game always has. The Vulkan renderer is still being "  // [f2-menus]
         "finished (no model shadows or glow yet), so a few things look different. Applies after a restart.");  // [f2-menus]
  };
  s.video_settings = {"cod2_max_fps", "cod2_show_fps", "cod2_native_vulkan"};
  // ---------------------------------------------------------------------------------------------- GAME
  s.view = [](PageContext& c) {
    Section("Field of view");
    bool own = f2::GetInt("cod2_fov") > 0;
    if (ImGui::Checkbox("Use my own field of view", &own)) {
      rex::cvar::SetFlagByName("cod2_fov", own ? "80" : "0");
      c.dirty = true;
    }
    if (own) c.dirty |= f2::SliderInt("Field of view", "cod2_fov", 65, 120, "%d", Applies::kAtOnce, &c.restart);
    Help("Off: the game's own. On: your field of view in degrees, set through the game's cg_fov and sent again every "
         "few seconds, so a level's start doesn't put it back. Aiming down the sights still zooms from it.");
  };
#ifndef COD2_MP
  s.movement = [](PageContext& c) {
    if (f2::Has("cod2_sprint")) {
      Section("Sprint");
      c.dirty |= f2::Check("Sprint", "cod2_sprint", Applies::kAtOnce, &c.restart);
      Help("Hold Left Shift, or press the left stick in, while moving: you run faster until you tire. Call of Duty 2 "
           "has no sprint of its own (on the Xbox 360 or the PC); this follows United Offensive's: not while "
           "crouched, prone, aiming or firing, and the gun stays up for now.");
      c.dirty |= f2::SliderDouble("Sprint speed", "cod2_sprint_speed", 1.0, 2.0, "%.2f x", Applies::kAtOnce,
                                  &c.restart);
      Help("How many times the running speed. United Offensive's is 1.6.");
      c.dirty |= f2::SliderDouble("Sprint time", "cod2_sprint_time", 0.0, 15.0, "%.1f s", Applies::kAtOnce,
                                  &c.restart);
      Help("Seconds of sprint from fresh. United Offensive's is 3. 0 = you never tire.");
      c.dirty |= f2::SliderDouble("Recovery time", "cod2_sprint_recover", 1.0, 20.0, "%.1f s", Applies::kAtOnce,
                                  &c.restart);
      Help("Seconds to be fresh again. It starts a second after the sprint, with the sprint key let go. United "
           "Offensive's is 7.");
    }
    if (f2::Has("cod2_pc_movement") || f2::Has("cod2_move_hz")) Section("Movement");
    if (f2::Has("cod2_pc_movement")) {
      c.dirty |= f2::Check("Move as in the PC copy", "cod2_pc_movement", Applies::kAtOnce, &c.restart);
      Help("The PC copy's numbers where the Xbox 360 program's differ: sideways at 0.8 and backwards at 0.7 of the "
           "forward speed, the view up and down to 85 degrees instead of 70, and binoculars stay up after a press. "
           "Off: the Xbox 360's own (full speed in every direction, 70 degrees, binoculars while held).");
    }
    if (f2::Has("cod2_move_hz")) {
      const char* v[] = {"60", "125", "0"};
      const char* n[] = {"The Xbox 360's (60 steps a second, the same at any frame rate)", "125 steps a second",
                         "The game's own (one step a frame: jumps change with the frame rate)"};
      c.dirty |= f2::Choice("Movement steps", "cod2_move_hz", v, n, 3, Applies::kAtOnce, &c.restart);
      Help("The game moves the player once a frame, so jump heights and speeds change with the frame rate. Fixed "
           "steps keep them the same at any frame rate.");
    }
  };
  s.game_settings = {"cod2_fov", "cod2_move_hz", "cod2_sprint", "cod2_sprint_speed", "cod2_sprint_time",
                     "cod2_sprint_recover", "cod2_pc_movement"};
  s.prompts = [](PageContext& c) {
    if (!f2::Has("cod2_skip_intro_movies")) return;
    Section("Cutscene skipping");
    c.dirty |= f2::Check("Skip the start-up films", "cod2_skip_intro_movies", Applies::kAfterRestart, &c.restart);
    Help("The publisher's and studio's films are left out, so the Press START screen comes at once. Applies at the "
         "next start.");
  };
  s.interface_settings = {"cod2_skip_intro_movies"};
#else
  s.game_settings = {"cod2_fov"};
#endif
  // ---------------------------------------------------------------------------------------------- CONTROLS
  // [acct2-main] 2026-11-28 the game's own mouse look is CONTROLS > Mouse's "Mouse aim" now (f2_mouse_aim.h), as Call
  // of Duty 3's; these rows show with it.
  s.mouse_look_setting = "cod2_mouse_look";
  s.mouse = [](PageContext& c) {
    if (!f2::Has("cod2_mouse_look")) return;
    c.dirty |= f2::SliderDouble("Mouse sensitivity (game)", "cod2_mouse_sensitivity", 1.0, 30.0, "%.1f",
                                Applies::kAtOnce, &c.restart);
    Help("The game's own sensitivity, for its mouse look. The PC copy's default is 5.");
    c.dirty |= f2::Check("Turn as far as the PC copy", "cod2_mouse_match_pc", Applies::kAtOnce, &c.restart);
    Help("The same sensitivity turns the view as far as in the PC copy. Off: the Xbox 360 program's own turn, "
         "about a quarter more, because its wide picture counts as a wider view.");
    c.dirty |= f2::Check("Invert mouse", "cod2_mouse_invert", Applies::kAtOnce, &c.restart);
    Help("Pushing the mouse away looks down.");
    c.dirty |= f2::Check("Smooth mouse", "cod2_mouse_smooth", Applies::kAtOnce, &c.restart);
    Help("Each turn is the average of the last two reads of the mouse: smoother, and a little later.");
    // [menus-native] 2026-12-08 cod2_mouse_resample has no row (owner: "the f2 menu shouldn't even mention
    // it"): always on, its default; Reset keeps it on.
    // [acct2-main] 2026-11-28 input-port's ADS turn (game/ads.cpp) had no row
    f2::DrawAdsRows(c, "cod2_ads_model", "cod2_ads_coefficient", "cod2_ads_percent");
  };
  // [acct2-main] 2026-11-28 input-port's cod2_rumble_with_keys (game/rumble.cpp) had no row: Call of Duty 3's row
  s.controller = [](PageContext& c) {
    f2::DrawRumbleWithKeysRow(c, "cod2_rumble_with_keys");
    // [acct2-main] 2026-11-28 cod2_stick_turn_subms (frame_rate.cpp): the stick's turn by each frame's real time
    c.dirty |= f2::Check("Even stick turning at high frame rates", "cod2_stick_turn_subms", Applies::kAtOnce,
                         &c.restart);
    Help("On (the default): the right stick turns the view, and the aim assist pulls it, by each frame's real "
         "time, so it turns evenly at any frame rate. Off: by the game's whole milliseconds, which make the turn "
         "jolt from frame to frame (a seventh at 144 fps, a third at 300). Every player's stick in split screen. "
         "Applies at once.");
  };
  s.keys = [](PageContext& c) {
    if (!f2::Has("cod2_pc_keys")) return;
    Section("The PC copy's keys");
    c.dirty |= f2::Check("The PC copy's keys", "cod2_pc_keys", Applies::kAtOnce, &c.restart);
    Help("While a level plays, the keys do what they do in the PC copy: W A S D, lean on Q and E, Space to "
         "stand or jump, C to crouch, Ctrl to go prone, the right mouse button toggles aiming, 1 or 2 switch "
         "weapons, R reloads, F uses, G or the middle button throws a grenade, 4 smoke, B binoculars, Tab the "
         "objectives. Shift holds your breath (and sprints, in the campaign), V is melee (the PC copy has melee on "
         "Shift). In "
         "menus the keys are the controller's, as before. Off: every key presses a controller button.");
    if (f2::GetBool("cod2_pc_keys")) DrawKeyRows(c);
  };
  s.controls_settings = {"cod2_mouse_look", "cod2_mouse_sensitivity", "cod2_mouse_match_pc", "cod2_mouse_invert",
                         "cod2_mouse_smooth", "cod2_mouse_resample", "cod2_pc_keys", "cod2_pc_binds",
                         "cod2_ads_model", "cod2_ads_coefficient", "cod2_ads_percent", "cod2_rumble_with_keys",
                         "cod2_stick_turn_subms"};  // [acct2-main] 2026-11-28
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
  f2::crosshair::Draw();  // [menus-native] 2026-11-24 the custom crosshair, window open or not
  // The field of view: the game's cg_fov follows cod2_fov while it is above 0, on a change and every three seconds
  // (a level's start sets the game's own again). Back at 0, cg_fov is reset once.
  using Clock = std::chrono::steady_clock;
  static int fov = 0;
  static Clock::time_point next_fov{};
  const int wanted = REXCVAR_GET(cod2_fov);
  const auto now = Clock::now();
  if (wanted != fov || (wanted > 0 && now >= next_fov)) {
    if (wanted > 0)
      g_commands.Push("set cg_fov " + std::to_string(wanted));
    else if (fov > 0) {
      g_commands.Push("reset cg_fov");
      f2::ResetAgainAtLevelStart("cg_fov");  // [f2-menus] 2026-11-11 00:15
    }
    fov = wanted;
    next_fov = now + std::chrono::seconds(3);
  }
  // [f2-menus] 21:40 the frame rate counter: the game's cg_drawFPS follows cod2_show_fps; only a change is sent.
  static bool shown_fps = false;
  if (REXCVAR_GET(cod2_show_fps) != shown_fps) {
    shown_fps = REXCVAR_GET(cod2_show_fps);
    g_commands.Push(shown_fps ? "set cg_drawFPS 1" : "set cg_drawFPS 0");
  }
  // [f2-menus] 2026-11-11 00:15 a row given back at a menu is reset once more when a level starts (f2_common.h)
  f2::SetLevelRuns(cod2::pc_input::LevelRuns(), [](std::string command) { g_commands.Push(std::move(command)); });
  f2::SendGameOptions(kGameOptionRows, kGameOptionRowCount,
                      [](std::string command) { g_commands.Push(std::move(command)); });
  f2::SendGameNumbers([](std::string command) { g_commands.Push(std::move(command)); });
  static f2::TestScript script(REXCVAR_GET(cod2_f2_test_script));
  script.Run(overlay, g_commands);
}

}  // namespace

void ConfigureFonts(ImFontAtlas* atlas) {
  f2::LookSettings look;
  look.theme_name = "cod2_ui_theme";
  look.theme = &FLAGS_cod2_ui_theme_storage_;
  look.text_size_name = "cod2_ui_text_size";
  look.text_size = &FLAGS_cod2_ui_text_size_storage_;
  look.opacity_name = "cod2_ui_opacity";
  look.opacity = &FLAGS_cod2_ui_opacity_storage_;
  look.own = {"cod2", "Call of Duty 2", "Dark olive panels, off-white text and gold headings.", &kCod2Colors};
  f2::SetLook(look);
  f2::version::SetManifest("cod2.json");  // [menus-native] 2026-11-25 INTERFACE's "Show the version number"
  f2::InstallProblemLog();  // [menus-native] 2026-11-25 CONSOLE > Problems: this session's warnings and errors
  f2::ConfigureFonts(atlas);
  REXLOG_INFO("f2: look {} (text {} px, opacity {:.2f})", f2::CurrentTheme().id, REXCVAR_GET(cod2_ui_text_size),
              REXCVAR_GET(cod2_ui_opacity));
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
  options.spec.title = "CALL OF DUTY 2";
#ifdef COD2_MP
  options.spec.id = "cod2mp_settings";
#else
  options.spec.id = "cod2_settings";
#endif
  options.spec.pages = f2::PortPages(Spec());  // [acct2-main] 2026-11-28 Call of Duty 3's layout (f2_layout.h)
  options.spec.config_path = std::move(config_path);
  options.pad_shortcut_setting = "cod2_f2_pad_shortcut";
  options.defer = std::move(defer);
  options.on_frame = OnUiFrame;
  g_overlay = std::make_unique<f2::Overlay>(drawer, window, std::move(options));
  f2::accel::SetSupported(true);  // [f2-menus] 2026-11-11 cod2_pc_input.cpp applies it (the game's own mouse look)
  // [f2-menus] 03:20 sensitivity scales: with "as the PC copy" a count turns 0.022 degrees x the sensitivity.
  f2::accel::SetGameSensitivity("cod2_mouse_sensitivity", "cod2_mouse_match_pc", 0.022, 0.01, 100.0);
  REXLOG_INFO("f2: ready (F2, or Back + Start held 1 s on a controller)");
}

void Detach() { g_overlay.reset(); }

bool GameGetsInput() { return !g_overlay || g_overlay->GameGetsInput(); }

void NoteConsoleLine(int channel, std::string_view line) { f2::ConsoleLog::Get().Add(channel, line); }

bool HasCommands() { return g_commands.Has(); }

void TakeCommands(std::vector<std::string>& out) { g_commands.Take(out); }

}  // namespace cod2::f2ui

// ------------------------------------------------------------------------------------------------- crosshair
// [menus-native] 2026-11-24 The custom crosshair (f2/f2_common.h, f2::crosshair), as Call of Duty 4's (cod4_f2.cpp),
// whose crosshair code is Call of Duty 2's. Found in dev/waw-decomp/cod2_360 by reading the code:
// CG_DrawCrosshair, the only reader of cg_crosshairDynamic (campaign 0x8245B370, multiplayer 0x8244B900), takes one
// of three ways. A turret (the player's flags 0x300) gets the turret crosshair (0x82458CC0 / 0x82449470). A vehicle
// (campaign only: flag 0x20000 without 0x80000) gets 0x8245B248. On foot, the weapon's (weapon table: campaign
// 0x826F51D8, multiplayer 0x82722E98) center piece (0x82457AA8 / 0x82449240) and sides (0x8245B0A8 / 0x8244B428).
// Both take (x f1, y f2, scale f3, the weapon's data r3, its index r4, the color r5). The sides draw their four
// pieces, top, right, bottom and left, with CG_DrawRotatedPicPhysical (0x82456AE8 / 0x824471A0). That function puts
// each rectangle through CalcScreenPlacement(&x r3, &y r4, &w r5, &h r6) (0x824217E8 / 0x8240BAB0) before the
// picture is drawn (0x82456930 / 0x82446E58). The pieces' x are the same as Call of Duty 4's, x right - x left =
// 2 spread + w + w / 8 (the side picture's offset, w x 0.125), so f2::crosshair's spread formula holds as it is.
// The weapon's crosshair pictures aren't in its weapon data here (the center piece's is in the game's per-weapon
// table at 0x826FBBFC + 0x1B8 x index), so "a weapon with a crosshair of its own" isn't offered for Call of Duty 2.
// The ADS fade (0x82457BB8 / 0x824493A8: the center piece shrinking in while aiming with cg_drawGun off) stays the
// game's.
namespace {
[[maybe_unused]] const bool kSpecialOffered =
    (f2::crosshair::OfferSpecial((1u << f2::xhair::kSpecialTurret)
#ifndef COD2_MP
                                 | (1u << f2::xhair::kSpecialVehicle)
#endif
                                     ),
     true);

f2::xhair::Plan HipPlan() {
  if (!f2::crosshair::Enabled()) return {};
  return f2::crosshair::PlanFor(f2::xhair::kHipFire);
}

// `game` runs the game's own sides: with the capture on it works out its spread and asks for its four pieces, which
// the two hooks below measure and leave undrawn (or, with `keep`, drawn). `notify`: the custom crosshair is drawn.
template <typename Ctx, typename Game>
void CrosshairSides(Ctx& ctx, uint8_t* base, Game game, bool keep, bool notify) {
  float rgba[4] = {1.0f, 1.0f, 1.0f, 1.0f};
  const bool colored = f2::crosshair::ReadGuestColor(base, ctx.r5.u32, rgba);  // the color is r5 (read above)
  f2::crosshair::CaptureBegin(keep);
  game();
  float spread = 0.0f;
  const int rects = f2::crosshair::CaptureEnd(&spread);
  if (rects > 0 && notify) f2::crosshair::Notify(0, rgba, spread);
  static std::atomic<int64_t> logged{0};
  const int64_t now = std::chrono::duration_cast<std::chrono::seconds>(
                          std::chrono::steady_clock::now().time_since_epoch())
                          .count();
  if (f2::GetBool("f2_debug_crosshair") && logged.exchange(now) != now)
    REXLOG_INFO("f2: crosshair hook: r3 {:08X} r4 {:08X} r5 {:08X}, color {} = {:.2f} {:.2f} {:.2f} {:.2f}, {} "
                "rectangles, spread {:.2f}, the game's kept {}, the custom one {}",
                ctx.r3.u32, ctx.r4.u32, ctx.r5.u32, colored ? "read" : "not read", rgba[0], rgba[1], rgba[2],
                rgba[3], rects, spread, keep, notify);
}

template <typename Game>
void CenterPiece(Game game) {
  if (HipPlan().game) game();
}
template <typename Ctx, typename Game>
void Sides(Ctx& ctx, uint8_t* base, Game game) {
  const f2::xhair::Plan plan = HipPlan();
  if (plan.mine || !plan.game)  // None also goes through the capture, so the game's spread still runs
    CrosshairSides(ctx, base, game, plan.game, plan.mine);
  else
    game();
}
}  // namespace

#ifdef COD2_MP
REX_EXTERN(__imp__sub_82449240);
REX_HOOK_RAW(sub_82449240) {  // the center piece
  CenterPiece([&] { __imp__sub_82449240(ctx, base); });
}
REX_EXTERN(__imp__sub_8244B428);
REX_HOOK_RAW(sub_8244B428) {  // the sides
  Sides(ctx, base, [&] { __imp__sub_8244B428(ctx, base); });
}
REX_EXTERN(__imp__sub_8240BAB0);
REX_HOOK_RAW(sub_8240BAB0) {  // CalcScreenPlacement(&x r3, &y r4, &w r5, &h r6)
  if (f2::crosshair::Capturing()) f2::crosshair::CaptureRect(base, ctx.r3.u32, ctx.r5.u32);
  __imp__sub_8240BAB0(ctx, base);
}
REX_EXTERN(__imp__sub_82446E58);
REX_HOOK_RAW(sub_82446E58) {  // a side piece's picture, after its placement
  if (f2::crosshair::Hiding()) return;
  __imp__sub_82446E58(ctx, base);
}
REX_EXTERN(__imp__sub_82449470);
REX_HOOK_RAW(sub_82449470) {  // the turret crosshair
  f2::crosshair::RunSpecial(f2::xhair::kSpecialTurret, [&] { __imp__sub_82449470(ctx, base); });
}
#else
REX_EXTERN(__imp__sub_82457AA8);
REX_HOOK_RAW(sub_82457AA8) {  // the center piece
  CenterPiece([&] { __imp__sub_82457AA8(ctx, base); });
}
REX_EXTERN(__imp__sub_8245B0A8);
REX_HOOK_RAW(sub_8245B0A8) {  // the sides
  Sides(ctx, base, [&] { __imp__sub_8245B0A8(ctx, base); });
}
REX_EXTERN(__imp__sub_824217E8);
REX_HOOK_RAW(sub_824217E8) {  // CalcScreenPlacement(&x r3, &y r4, &w r5, &h r6)
  if (f2::crosshair::Capturing()) f2::crosshair::CaptureRect(base, ctx.r3.u32, ctx.r5.u32);
  __imp__sub_824217E8(ctx, base);
}
REX_EXTERN(__imp__sub_82456930);
REX_HOOK_RAW(sub_82456930) {  // a side piece's picture, after its placement
  if (f2::crosshair::Hiding()) return;
  __imp__sub_82456930(ctx, base);
}
REX_EXTERN(__imp__sub_82458CC0);
REX_HOOK_RAW(sub_82458CC0) {  // the turret crosshair
  f2::crosshair::RunSpecial(f2::xhair::kSpecialTurret, [&] { __imp__sub_82458CC0(ctx, base); });
}
REX_EXTERN(__imp__sub_8245B248);
REX_HOOK_RAW(sub_8245B248) {  // a vehicle's crosshair
  f2::crosshair::RunSpecial(f2::xhair::kSpecialVehicle, [&] { __imp__sub_8245B248(ctx, base); });
}
#endif
