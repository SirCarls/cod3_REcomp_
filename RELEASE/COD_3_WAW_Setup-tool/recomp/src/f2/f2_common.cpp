// f2 - pages and helpers every game's F2 window shares (see f2_common.h). [f2-menus]

#include "f2/f2_common.h"

#include <algorithm>
#include <atomic>
#include <cfloat>
#include <chrono>
#include <cstdio>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>  // [menus-native] version::Text
#include <fstream>
#include <iterator>
#include <memory>  // [acct2-main] 2026-11-28 PortPages
#include <mutex>
#include <random>
#include <thread>
#include <utility>
#include <vector>

#include <imgui.h>

#include <rex/audio/output_device.h>
#include <rex/cvar.h>
#include <rex/filesystem.h>  // [menus-native] GetExecutableFolder, version::Text
#include <rex/logging.h>
#include <rex/ui/window.h>

#include "f2/f2_console.h"  // [menus-native] 2026-11-25 the test scripts' "shot" step
#include "f2/f2_crosshair_cs2.h"  // [acct2-ocr] 2026-11-14 CS2's crosshair, every option, one per split-screen player
#include "f2/f2_mouse_aim.h"  // [acct2-main] 2026-11-28 CONTROLS > Mouse's Mouse aim
#include "f2/f2_player_order.h"  // [acct2-main] 2026-11-28 CONTROLS > Controller's Controllers
#include "f2/f2_rows.h"
#include "f2/f2_theme.h"
#include "f2/f2_window.h"

// [f2-menus] 2026-11-11 02:10 the GPU emulation's running totals (SDK patch 0012), as Call of Duty 3's
// game/perf_stats.cpp reads them; a build whose SDK lacks the header says so in the log and shows nothing.
#if __has_include(<rex/ui/hdr_output.h>)
#include <rex/ui/hdr_output.h>  // SDK patch 0044: whether the HDR10 picture is on now
#define F2_HAVE_HDR_OUTPUT 1
#endif
#if __has_include(<rex/graphics/gpu_stats.h>)
#include <rex/graphics/gpu_stats.h>
#define F2_HAS_GPU_STATS 1
#else
#define F2_HAS_GPU_STATS 0
#endif

// [f2-menus] 2026-11-11 03:45 the settings of the mouse acceleration, the sensitivity randomizer and the sensitivity
// scales (f2_accel*, f2_sens_*) are in f2_accel.cpp with their code, which Call of Duty 3 builds too.

// [f2-menus] 2026-11-11 02:40 (owner 02:15: "also resolution options aren't on par with cod3"; 02:33: "keep going
// with settings from our cod3 menu and adding it to the other games."). Call of Duty 3's Render resolution list
// and its Display and Refresh rate rows, for the ports that share this window.
REXCVAR_DEFINE_STRING(f2_render_resolution, "", "f2/Display",
                      "The resolution to draw at, by name, as Call of Duty 3's list: auto (match the screen), 720p, "
                      "1080p, 1440p, 2160p, 4320p, original (the console's own size) or WIDTHxHEIGHT. It picks "
                      "resolution_scale (and game_draw_size where the game has it); \"\" leaves those as they are");
REXCVAR_DEFINE_DOUBLE(f2_refresh_rate, 0.0, "f2/Display",
                      "Fullscreen refresh rate in Hz (0 = the desktop's own, borderless fullscreen)")
    .range(0.0, 1000.0);

REXCVAR_DEFINE_BOOL(f2_frame_cost, false, "f2/Performance",
                    "Show what each frame costs in the top left corner: the frame rate and time, and the Xbox 360 GPU "
                    "emulation's draws, resolves, transfers and waits a frame");
REXCVAR_DEFINE_INT32(f2_frame_cost_log, 0, "f2/Performance",
                     "Write the frame cost line to the log every N seconds, averaged over them (0 = never)")
    .range(0, 3600);
// [menus-native] 2026-11-25 Call of Duty 3's cod3_show_version, for every port (version::SetManifest)
REXCVAR_DEFINE_BOOL(f2_show_version, true, "f2/Interface",
                    "Show the setup tool version this game was built with, small and faint in the top left corner");

REXCVAR_DEFINE_STRING(f2_game_show_crosshair, "", "f2/Game",
                      "The game's own crosshair (its cg_drawCrosshair): \"\" the game's own setting, 1 on, 0 off");
REXCVAR_DEFINE_STRING(f2_game_enemy_crosshair, "", "f2/Game",
                      "Red crosshair over an enemy (the game's cg_crosshairEnemyColor): \"\" the game's own, 1, 0");
REXCVAR_DEFINE_STRING(f2_game_subtitles, "", "f2/Game", "Subtitles (the game's cg_subtitles): \"\" the game's own, 1, 0");
REXCVAR_DEFINE_STRING(f2_game_blood, "", "f2/Game", "Blood (the game's cg_blood): \"\" the game's own, 1, 0");
REXCVAR_DEFINE_STRING(f2_game_aim_autoaim, "", "f2/Game",
                      "Aim assist, snap to a target when the sights go up (the game's aim_autoaim_enabled): \"\" the "
                      "game's own, 1, 0");
REXCVAR_DEFINE_STRING(f2_game_aim_lockon, "", "f2/Game",
                      "Aim assist, follow a moving target (the game's aim_lockon_enabled): \"\" the game's own, 1, 0");
REXCVAR_DEFINE_STRING(f2_game_aim_slowdown, "", "f2/Game",
                      "Aim assist, slow the turn over a target (the game's aim_slowdown_enabled): \"\" the game's own, "
                      "1, 0");
REXCVAR_DEFINE_STRING(f2_game_friendly_names, "", "f2/Game",
                      "Names over friendly soldiers (the game's cg_drawFriendlyNames): \"\" the game's own, 1, 0");
REXCVAR_DEFINE_STRING(f2_game_crosshair_names, "", "f2/Game",
                      "The name of who is under the crosshair (the game's cg_drawCrosshairNames): \"\" the game's own, "
                      "1, 0");

// [f2-menus] 2026-11-10 17:40 more of the game's own options (owner 17:16: "f2 menus", "keep going."): the weapon
// in view and the HUD on or off, the weapon's place on screen and the game crosshair's opacity. Run cheat1: Call of
// Duty 4's and World at War's consoles take all of them in a level started with `map` (cheats off).
REXCVAR_DEFINE_STRING(f2_game_draw_gun, "", "f2/Game",
                      "Your weapon in view (the game's cg_drawGun): \"\" the game's own, 1, 0");
REXCVAR_DEFINE_STRING(f2_game_draw_hud, "", "f2/Game",
                      "The HUD (the game's cg_drawHUD): \"\" the game's own, 1, 0");
// [f2-menus] 2026-11-10 20:30 rows the three titles' dvar lists have in common (dev/agents/f2-menus/FEATURES.md;
// owner 18:28: "getting the features aligned between tiltes"). Run t2022: Call of Duty 4's and World at War's
// consoles take every one of them in a level started with `map` (cheats off). 17 to 21 are IW3's (Call of Duty 2
// has none of them).
REXCVAR_DEFINE_STRING(f2_game_invert_pitch, "", "f2/Game",
                      "Invert the controller's look up / down (the game's input_invertPitch): \"\" the game's own, "
                      "1, 0");
REXCVAR_DEFINE_STRING(f2_game_rumble, "", "f2/Game",
                      "Controller rumble (the game's gpad_rumble): \"\" the game's own, 1, 0");
REXCVAR_DEFINE_STRING(f2_game_brass, "", "f2/Game",
                      "Shell casings thrown by weapons (the game's cg_brass): \"\" the game's own, 1, 0");
REXCVAR_DEFINE_STRING(f2_game_breath_hint, "", "f2/Game",
                      "The hold-breath hint in a scope (the game's cg_drawBreathHint): \"\" the game's own, 1, 0");
REXCVAR_DEFINE_STRING(f2_game_mantle_hint, "", "f2/Game",
                      "The climb-over hint (the game's cg_drawMantleHint): \"\" the game's own, 1, 0");
REXCVAR_DEFINE_STRING(f2_game_turret_crosshair, "", "f2/Game",
                      "The crosshair on a mounted gun (the game's cg_drawTurretCrosshair): \"\" the game's own, 1, 0");
REXCVAR_DEFINE_STRING(f2_game_sun_shadows, "", "f2/Game",
                      "Shadows cast by the sun (the game's sm_sunEnable): \"\" the game's own, 1, 0");
REXCVAR_DEFINE_STRING(f2_game_dof, "", "f2/Game",
                      "Depth of field (the game's r_dof_enable): \"\" the game's own, 1, 0");
REXCVAR_DEFINE_STRING(f2_game_glow, "", "f2/Game", "Glow (the game's r_glow_allowed): \"\" the game's own, 1, 0");
REXCVAR_DEFINE_STRING(f2_game_specular, "", "f2/Game",
                      "Specular highlights (the game's r_specular): \"\" the game's own, 1, 0");
REXCVAR_DEFINE_STRING(f2_game_distortion, "", "f2/Game",
                      "Heat and water distortion (the game's r_distortion): \"\" the game's own, 1, 0");
// [f2-menus] 2026-11-10 21:00 the game's own look numbers (FEATURES.md gaps 1 and 3). Run t2022: Call of Duty 4's
// and World at War's consoles take input_viewSensitivity, sensitivity and m_filter with cheats off.
REXCVAR_DEFINE_STRING(f2_game_mouse_filter, "", "f2/Game",
                      "Smooth mouse in the game's own mouse look (the game's m_filter): \"\" the game's own, 1, 0");
REXCVAR_DEFINE_BOOL(f2_stick_sens_own, false, "f2/Game",
                    "Use f2_stick_sens for the right stick's look speed (the game's input_viewSensitivity)");
REXCVAR_DEFINE_DOUBLE(f2_stick_sens, 1.0, "f2/Game",
                      "The right stick's look speed as a multiple of the game's own, with f2_stick_sens_own")
    .range(0.2, 5.0);
REXCVAR_DEFINE_BOOL(f2_mouse_sens_own, false, "f2/Game",
                    "Use f2_mouse_sens for the game's own mouse look (the game's sensitivity)");
REXCVAR_DEFINE_DOUBLE(f2_mouse_sens, 5.0, "f2/Game",
                      "The game's own mouse sensitivity (its default is 5), with f2_mouse_sens_own")
    .range(0.01, 100.0);  // [f2-menus] 03:20 wider than its slider: a sensitivity typed on another game's scale
// [f2-menus] 2026-11-10 22:30 the game's own gamma and brightness. Run g2214 (tools/f2_runs_gamma.sh): with cheats off
// a frame's mean brightness in Call of Duty 4's port went 58 -> 120 at r_gamma 2, 24 at 0.6 and 139 at r_brightness
// 0.3, and back to 58 each time the dvar was given back; World at War 88 -> 147, 49 and 168 (FEATURES.md, section 0).
// [f2-menus] 2026-11-11 07:35 Call of Duty 2's picture switches (its PC copy's Graphics menu; the 360 campaign has
// these dvars, found by asking the running game: dvars/COD2_SP_DVARS.md, last section; each one taken by the console
// in a level, run take0732).
REXCVAR_DEFINE_STRING(f2_game_model_shadows, "", "f2/Game",
                      "Model shadows (the game's sc_enable): \"\" the game's own, 1, 0");
REXCVAR_DEFINE_STRING(f2_game_soft_smoke, "", "f2/Game", "Soft smoke (the game's r_zfeather): \"\" the game's own, 1, 0");
REXCVAR_DEFINE_STRING(f2_game_cod2_glow, "", "f2/Game", "Glow (the game's r_glow): \"\" the game's own, 1, 0");
REXCVAR_DEFINE_STRING(f2_game_marks, "", "f2/Game",
                      "Bullet holes and scorch marks (the game's cg_marks): \"\" the game's own, 1, 0");
REXCVAR_DEFINE_BOOL(f2_dlights_own, false, "f2/Game",
                    "Use f2_dlights for the most dynamic lights at once (the game's r_dlightLimit)");
REXCVAR_DEFINE_DOUBLE(f2_dlights, 4.0, "f2/Game", "The most dynamic lights at once (0 to 4), with f2_dlights_own")
    .range(0.0, 4.0);
// [f2-menus] 2026-11-11 07:52 the PC copy's "Number of corpses" (ai_corpseCount: int, the 360 campaign's default 5,
// 0 to 64; taken by the console in a level, run take0750: 5 -> 12). Multiplayer's list has no ai_corpseCount.
REXCVAR_DEFINE_BOOL(f2_corpses_own, false, "f2/Game",
                    "Use f2_corpses for the most bodies left lying at once (the game's ai_corpseCount)");
REXCVAR_DEFINE_DOUBLE(f2_corpses, 5.0, "f2/Game", "The most bodies left lying at once (0 to 64), with f2_corpses_own")
    .range(0.0, 64.0);
REXCVAR_DEFINE_BOOL(f2_gamma_own, false, "f2/Game", "Use f2_gamma for the picture's gamma (the game's r_gamma)");
REXCVAR_DEFINE_DOUBLE(f2_gamma, 1.0, "f2/Game",
                      "The game's gamma (its own is 1; larger is brighter), with f2_gamma_own")
    .range(0.5, 3.0);
REXCVAR_DEFINE_BOOL(f2_brightness_own, false, "f2/Game",
                    "Use f2_brightness for the picture's brightness (the game's r_brightness)");
REXCVAR_DEFINE_DOUBLE(f2_brightness, 0.0, "f2/Game",
                      "Brightness added to the game's picture (its own is 0; the game takes -1 to 1), with "
                      "f2_brightness_own")
    .range(-0.5, 0.5);
REXCVAR_DEFINE_BOOL(f2_gun_own, false, "f2/Game",
                    "Use f2_gun_x / _y / _z for the weapon's place on screen (the game's cg_gun_x / _y / _z)");
REXCVAR_DEFINE_DOUBLE(f2_gun_x, 0.0, "f2/Game", "The weapon forward (+) or back (-), with f2_gun_own")
    .range(-10.0, 10.0);
REXCVAR_DEFINE_DOUBLE(f2_gun_y, 0.0, "f2/Game", "The weapon left (+) or right (-), with f2_gun_own")
    .range(-10.0, 10.0);
REXCVAR_DEFINE_DOUBLE(f2_gun_z, 0.0, "f2/Game", "The weapon up (+) or down (-), with f2_gun_own")
    .range(-10.0, 10.0);
REXCVAR_DEFINE_BOOL(f2_crosshair_alpha_own, false, "f2/Game",
                    "Use f2_crosshair_alpha for the game crosshair's opacity (the game's cg_crosshairAlpha)");
REXCVAR_DEFINE_DOUBLE(f2_crosshair_alpha, 1.0, "f2/Game",
                      "The game crosshair's opacity, 0 to 1, with f2_crosshair_alpha_own")
    .range(0.0, 1.0);

REXCVAR_DEFINE_BOOL(f2_crosshair, false, "f2/Crosshair", "Replace the game's hip-fire crosshair with a customizable one");
REXCVAR_DEFINE_INT32(f2_crosshair_style, 0, "f2/Crosshair",
                     "Custom crosshair shape: 0 cross, 1 cross with dot, 2 dot, 3 circle, 4 T (no top line)")
    .range(0, 4);
REXCVAR_DEFINE_DOUBLE(f2_crosshair_size, 6.0, "f2/Crosshair", "Custom crosshair arm length (px at 1080 lines)")
    .range(0.0, 60.0);
REXCVAR_DEFINE_DOUBLE(f2_crosshair_thickness, 2.0, "f2/Crosshair", "Custom crosshair line thickness (px at 1080 lines)")
    .range(1.0, 12.0);
REXCVAR_DEFINE_DOUBLE(f2_crosshair_gap, 4.0, "f2/Crosshair", "Custom crosshair gap from the center (px at 1080 lines)")
    .range(0.0, 40.0);
REXCVAR_DEFINE_BOOL(f2_crosshair_outline, true, "f2/Crosshair", "Custom crosshair: black outline");
REXCVAR_DEFINE_DOUBLE(f2_crosshair_outline_thickness, 1.0, "f2/Crosshair",
                      "Custom crosshair outline thickness (px at 1080 lines)")
    .range(0.5, 4.0);
REXCVAR_DEFINE_BOOL(f2_crosshair_dot, false, "f2/Crosshair", "Custom crosshair: center dot");
REXCVAR_DEFINE_BOOL(f2_crosshair_constant_color, false, "f2/Crosshair",
                    "Always draw the custom crosshair in f2_crosshair_color. Off: the game's own color for the "
                    "moment (white, red over an enemy, green over a friendly)");
REXCVAR_DEFINE_STRING(f2_crosshair_color, "0 255 0 255", "f2/Crosshair",
                      "Custom crosshair color when constant: \"red green blue alpha\", 0-255 each");
REXCVAR_DEFINE_INT32(f2_crosshair_dynamic, 1, "f2/Crosshair",
                     "How the custom crosshair moves: 0 static (CS2's Classic Static), 1 dynamic: the gap follows the "
                     "game's own spread (as the game's crosshair and CS2's Classic Dynamic), 2 dynamic split (CS2's "
                     "Classic: past the split distance the inner part of each line stays and the outer part goes on)")
    .range(0, 2);
REXCVAR_DEFINE_DOUBLE(f2_crosshair_dynamic_scale, 1.0, "f2/Crosshair",
                      "Dynamic custom crosshair: how far it opens (1 = exactly the game's spread)")
    .range(0.0, 3.0);
REXCVAR_DEFINE_DOUBLE(f2_crosshair_split_distance, 7.0, "f2/Crosshair",
                      "Dynamic split: the spread (px at 1080 lines) past which each line splits "
                      "(CS2's cl_crosshair_dynamic_splitdist)")
    .range(0.0, 40.0);
REXCVAR_DEFINE_DOUBLE(f2_crosshair_split_ratio, 0.35, "f2/Crosshair",
                      "Dynamic split: the share of each line that goes on outward "
                      "(CS2's cl_crosshair_dynamic_maxdist_splitratio)")
    .range(0.0, 1.0);
REXCVAR_DEFINE_DOUBLE(f2_crosshair_split_alpha_inner, 1.0, "f2/Crosshair",
                      "Dynamic split: opacity of the inner part (CS2's cl_crosshair_dynamic_splitalpha_innermod)")
    .range(0.0, 1.0);
REXCVAR_DEFINE_DOUBLE(f2_crosshair_split_alpha_outer, 0.5, "f2/Crosshair",
                      "Dynamic split: opacity of the outer part (CS2's cl_crosshair_dynamic_splitalpha_outermod)")
    .range(0.3, 1.0);
REXCVAR_DEFINE_BOOL(f2_crosshair_own_colors, false, "f2/Crosshair",
                    "Use f2_crosshair_color_normal / _enemy / _friendly in place of the game's white, red and green "
                    "(the crosshair still changes when the game's does)");
REXCVAR_DEFINE_STRING(f2_crosshair_color_normal, "255 255 255 255", "f2/Crosshair",
                      "Own crosshair color over nothing: \"red green blue alpha\", 0-255 each");
REXCVAR_DEFINE_STRING(f2_crosshair_color_enemy, "255 0 0 255", "f2/Crosshair",
                      "Own crosshair color over an enemy: \"red green blue alpha\", 0-255 each");
REXCVAR_DEFINE_STRING(f2_crosshair_color_friendly, "64 255 64 255", "f2/Crosshair",
                      "Own crosshair color over a friendly: \"red green blue alpha\", 0-255 each");
// [acct2-ocr] 2026-11-14 (owner 15:22: "Please copy EVERY option from CS2's crosshair settings and start transfering
// it to all the f2 menus"; 15:24: "each individual splitscreen player should be able to have their own custom
// crosshair"): each player's whole crosshair, every CS2 option, as key=value text (f2/f2_crosshair_cs2.h). Player 1's
// starts from the f2_crosshair_* settings above and is written back to them; players 2 to 4 use player 1's until
// given their own.
REXCVAR_DEFINE_STRING(f2_crosshair_p1, "", "f2/Crosshair",
                      "Player 1's crosshair, every CS2 option (F2 > CROSSHAIR); empty: the f2_crosshair_* settings");
REXCVAR_DEFINE_STRING(f2_crosshair_p2, "", "f2/Crosshair",
                      "Split-screen player 2's crosshair, every CS2 option (F2 > CROSSHAIR); empty: player 1's");
REXCVAR_DEFINE_STRING(f2_crosshair_p3, "", "f2/Crosshair",
                      "Split-screen player 3's crosshair, every CS2 option (F2 > CROSSHAIR); empty: player 1's");
REXCVAR_DEFINE_STRING(f2_crosshair_p4, "", "f2/Crosshair",
                      "Split-screen player 4's crosshair, every CS2 option (F2 > CROSSHAIR); empty: player 1's");
REXCVAR_DEFINE_BOOL(f2_debug_crosshair, false, "f2",
                    "Debug: log once a second where the custom crosshair is drawn, its color and alpha (tests)");

namespace f2 {

// ------------------------------------------------------------------------------------------------- commands
void CommandQueue::Push(std::string command) {
  std::lock_guard<std::mutex> lock(mutex_);
  commands_.push_back(std::move(command));
  has_.store(true, std::memory_order_release);
}

void CommandQueue::Take(std::vector<std::string>& out) {
  std::lock_guard<std::mutex> lock(mutex_);
  out.swap(commands_);
  commands_.clear();
  has_.store(false, std::memory_order_release);
}

// ------------------------------------------------------------------------------------------------- display
// [f2-menus] 2026-11-11 02:40 The render resolution by name. The emulated GPU can only draw a whole number of times
// the game's own 1280 x 720 (resolution_scale), so a name picks the smallest scale that reaches it and the
// presenter fits that picture to the window: 1080p is drawn as 2560 x 1440 and shown at the window's size. (Call of
// Duty 3 goes further and has the game itself draw 1920 x 1080; the IW games' video memory layout doesn't allow
// that yet: dev/agents/f2-menus/FEATURES.md section 7.) "original" is the console's own: scale 1, and in Call of
// Duty 4 and World at War the 3D scene at the console's 1024 x 600 (game_draw_size).
namespace display {
namespace {

rex::ui::Window* g_window = nullptr;
bool g_first_tick = true;
std::string g_applied = "\x01";  // the f2_render_resolution last applied (no setting has this value)
std::string g_note;              // what the last choice came to, for the row

struct NamedSize {
  const char* value;  // f2_render_resolution
  const char* name;   // the row; Call of Duty 3's names and order (game/render_resolution.h kResolutionChoices)
  uint32_t width, height;
};
constexpr NamedSize kSizes[] = {
    {"auto", "Match the screen", 0, 0},
    {"720p", "720p (1280x720)", 1280, 720},
    {"1080p", "1080p (1920x1080)", 1920, 1080},
    {"1440p", "1440p (2560x1440)", 2560, 1440},
    {"2160p", "2160p / 4K (3840x2160)", 3840, 2160},
    {"4320p", "4320p / 8K (7680x4320)", 7680, 4320},
    {"original", "Xbox 360 original (the console's size, stretched)", 0, 0},
};
constexpr uint32_t kGameWidth = 1280, kGameHeight = 720;
constexpr uint32_t kMaxScale = 6;  // the Render scale row's largest (7680 x 4320)

// A name from the list, "4k" / "8k", or "WIDTHxHEIGHT" within Call of Duty 3's custom limits (640 x 360 to
// 15360 x 4320); false for auto, original, "" and anything else.
bool ParseSize(std::string choice, uint32_t* width, uint32_t* height) {
  choice.erase(std::remove(choice.begin(), choice.end(), ' '), choice.end());
  for (char& ch : choice)
    if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
  if (choice == "4k") choice = "2160p";
  if (choice == "8k") choice = "4320p";
  for (const NamedSize& s : kSizes) {
    if (s.width && choice == s.value) {
      *width = s.width;
      *height = s.height;
      return true;
    }
  }
  unsigned w = 0, h = 0;
  char x = 0, rest = 0;
  if (std::sscanf(choice.c_str(), "%u%c%u%c", &w, &x, &h, &rest) != 3 || x != 'x') return false;
  if (w < 640 || h < 360 || w > 15360 || h > 4320) return false;
  *width = w;
  *height = h;
  return true;
}

// The screen the game is on, in pixels; the main screen when the window can't say.
bool ScreenSize(uint32_t* width, uint32_t* height) {
  if (g_window && g_window->GetCurrentDisplaySize(width, height) && *width && *height) return true;
  for (const rex::ui::Window::DisplayInfo& d : rex::ui::Window::ListDisplays()) {
    if (d.primary && d.width && d.height) {
      *width = d.width;
      *height = d.height;
      return true;
    }
  }
  return false;
}

// Sets resolution_scale (and game_draw_size) for `choice`. True when a setting changed (it applies after a restart).
bool Apply(const std::string& choice) {
  g_note.clear();
  if (choice.empty() || !Has("resolution_scale")) return false;
  const bool original = choice == "original";
  uint32_t w = kGameWidth, h = kGameHeight, scale = 1;
  std::string why;
  if (choice == "auto") {
    if (!ScreenSize(&w, &h)) {
      w = kGameWidth;
      h = kGameHeight;
      why = "; the screen's size isn't known, so 1x";
    }
  } else if (!original && !ParseSize(choice, &w, &h)) {
    g_note = "\"" + choice + "\" isn't a resolution (a name from the list, or WIDTHxHEIGHT)";
    REXLOG_WARN("f2: render resolution: {}", g_note);
    return false;
  }
  if (!original) {
    scale = std::max((w + kGameWidth - 1) / kGameWidth, (h + kGameHeight - 1) / kGameHeight);
    if (scale > kMaxScale) why += "; more than the largest scale, so " + std::to_string(kMaxScale) + "x";
    scale = std::clamp(scale, 1u, kMaxScale);
  }
  bool changed = false;
  if (GetInt("resolution_scale", 1) != static_cast<int>(scale)) {
    rex::cvar::SetFlagByName("resolution_scale", std::to_string(scale));
    changed = true;
  }
  for (const char* axis : {"draw_resolution_scale_x", "draw_resolution_scale_y"}) {  // an axis of its own wins
    if (Has(axis) && GetInt(axis, 1) != 1) {
      rex::cvar::SetFlagByName(axis, "1");
      changed = true;
    }
  }
  if (Has("game_draw_size")) {
    const char* size = original ? "console" : "screen";
    if (Get("game_draw_size") != size) {
      rex::cvar::SetFlagByName("game_draw_size", size);
      changed = true;
    }
  }
  char text[200];
  if (original) {
    std::snprintf(text, sizeof(text), "the console's own size, drawn once (1x) and stretched to the window");
  } else if (w == kGameWidth * scale && h == kGameHeight * scale) {
    std::snprintf(text, sizeof(text), "%u x %u, drawn at exactly that size (%ux the game's 1280 x 720)", w, h, scale);
  } else {
    std::snprintf(text, sizeof(text), "%u x %u is drawn as %u x %u (%ux the game's 1280 x 720) and fitted to the window",
                  w, h, kGameWidth * scale, kGameHeight * scale, scale);
  }
  g_note = std::string(text) + why;
  REXLOG_INFO("f2: render resolution \"{}\": {}{}", choice, g_note, changed ? " (a setting changed: after a restart)" : "");
  return changed;
}

// A pick in the window, or the Render scale row moved by hand ("" = custom).
bool Pick(const std::string& choice) {
  rex::cvar::SetFlagByName("f2_render_resolution", choice);
  g_applied = choice;
  return Apply(choice);
}

}  // namespace

void SetGameWindow(rex::ui::Window* window) {
  g_window = window;
  const double hz = REXCVAR_GET(f2_refresh_rate);
  if (window && hz > 0.0) {
    window->SetFullscreenRefreshRate(hz);
    REXLOG_INFO("f2: fullscreen refresh rate {} Hz (f2_refresh_rate)", hz);
  }
}

bool Tick() {
  const bool first = g_first_tick;
  g_first_tick = false;
  const std::string choice = REXCVAR_GET(f2_render_resolution);
  if (choice == g_applied) return false;
  g_applied = choice;
  // "Match the screen" follows the screen the game starts on: when that changed the scale, the settings are saved
  // so the next start draws at it. Any other change waits for the window's Save, as every row does.
  return Apply(choice) && first && choice == "auto";
}

}  // namespace display

void DrawDisplayRows(PageContext& c) {
  using Window = rex::ui::Window;
  Window* window = display::g_window;
  if (Has("monitor") && Has("monitor_name")) {
    const std::vector<Window::DisplayInfo> displays = Window::ListDisplays();
    Window::DisplayChoice choice;
    if (window) {
      choice = window->GetDisplayChoice();
    } else {
      choice.name = Get("monitor_name");
      choice.index = GetInt("monitor", 0);
    }
    auto label = [&](size_t i) {
      const Window::DisplayInfo& d = displays[i];
      char text[192];
      std::snprintf(text, sizeof(text), "%zu: %s (%ux%u, %.0f Hz%s)", i + 1, d.name.c_str(), d.width, d.height,
                    d.refresh_rate, d.primary ? ", main screen" : "");
      return std::string(text);
    };
    const int32_t chosen = Window::FindDisplay(choice, displays);
    std::string preview = "Automatic";
    if (chosen > 0 && static_cast<size_t>(chosen) <= displays.size())
      preview = label(static_cast<size_t>(chosen - 1));
    else if (!choice.IsAutomatic())
      preview = (choice.name.empty() ? "Screen " + std::to_string(choice.index) : choice.name) + " (not connected)";
    auto pick = [&](const Window::DisplayChoice& picked) {
      rex::cvar::SetFlagByName("monitor_name", picked.name);
      rex::cvar::SetFlagByName("monitor", std::to_string(picked.index));
      if (window) window->SetDisplayChoice(picked);
      REXLOG_INFO("f2: display \"{}\" ({})", picked.name, picked.index);
      c.dirty = true;
      c.save_now = true;  // at once, as Call of Duty 3's
    };
    if (ImGui::BeginCombo("Display", preview.c_str())) {
      if (ImGui::Selectable("Automatic (the system's choice)", choice.IsAutomatic())) pick({});
      for (size_t i = 0; i < displays.size(); ++i) {
        if (ImGui::Selectable(label(i).c_str(), chosen == static_cast<int32_t>(i + 1)))
          pick({displays[i].name, static_cast<int32_t>(i + 1)});
      }
      ImGui::EndCombo();
    }
    if (window) {
      const int32_t now = window->GetCurrentDisplay();
      if (now > 0 && static_cast<size_t>(now) <= displays.size())
        ImGui::TextDisabled("The game is on %s.", label(static_cast<size_t>(now - 1)).c_str());
    }
    Help("Which screen the game plays on. It's kept by the screen's name, so it stays the same when other screens "
         "are plugged in or out; if that screen isn't connected, the system picks one. Applies at once (fullscreen "
         "moves along) and is kept for the next start.");
  }
  {
    const double cur = REXCVAR_GET(f2_refresh_rate);
    std::vector<double> rates;
    if (window) rates = window->GetDisplayRefreshRates();
    {
      static bool logged = false;  // once, for test runs: what the SDK's window reports here
      if (!logged) {
        logged = true;
        REXLOG_INFO("f2: display rows: {} display(s), {} refresh rate(s), the monitor at {} Hz, the game on display {}",
                    rex::ui::Window::ListDisplays().size(), rates.size(),
                    window ? window->GetDisplayRefreshRate() : 0.0, window ? window->GetCurrentDisplay() : 0);
      }
    }
    auto label = [](double hz) {
      char text[32];
      if (std::abs(hz - std::round(hz)) < 0.005)
        std::snprintf(text, sizeof(text), "%.0f Hz", hz);
      else
        std::snprintf(text, sizeof(text), "%.2f Hz", hz);
      return std::string(text);
    };
    auto pick = [&](double hz) {
      char text[32];
      std::snprintf(text, sizeof(text), "%.3f", hz);
      rex::cvar::SetFlagByName("f2_refresh_rate", text);
      if (window) window->SetFullscreenRefreshRate(hz);
      REXLOG_INFO("f2: fullscreen refresh rate {} Hz", hz);
      c.dirty = true;
    };
    const std::string preview = cur <= 0.0 ? std::string("Desktop's own (borderless)") : label(cur);
    if (ImGui::BeginCombo("Refresh rate (fullscreen)", preview.c_str())) {
      if (ImGui::Selectable("Desktop's own (borderless)", cur <= 0.0) && cur > 0.0) pick(0.0);
      for (double hz : rates) {
        const bool current = std::abs(hz - cur) < 0.01;
        if (ImGui::Selectable(label(hz).c_str(), current) && !current) pick(hz);
      }
      ImGui::EndCombo();
    }
    if (window) {
      const double now = window->GetDisplayRefreshRate();
      if (now > 0.0) ImGui::TextDisabled("The monitor is running at %s.", label(now).c_str());
    }
    Help("How many times a second the monitor refreshes in fullscreen. Pick your monitor's highest rate to see every "
         "frame the game draws (with V-Sync on, the game shows at most this many frames a second). \"Desktop's own\" "
         "keeps whatever the desktop uses, in borderless fullscreen. Applies at once when fullscreen; windowed play "
         "always uses the desktop's rate.");
  }
}

// ------------------------------------------------------------------------------------------------- resolution
// [f2-menus] 2026-11-11 04:12 the render resolution by name and the refresh rate are reset with the rest (the page's
// Reset left them standing).
const char* const kResolutionSettings[8] = {"f2_render_resolution", "f2_refresh_rate",
                                            "resolution_scale", "draw_resolution_scale_x", "draw_resolution_scale_y",
                                            "present_letterbox", "window_width",           "window_height"};

void DrawResolutionSection(PageContext& c) {
  // [menus-native] 2026-12-07 portlayout: no "Resolution" heading (Call of Duty 3 draws none)
  if (Has("resolution_scale")) {
    // [f2-menus] 2026-11-11 02:40 Call of Duty 3's Render resolution row: the same names in the same order, and a
    // size typed as WIDTHxHEIGHT. Each picks the Render scale below (display::Apply).
    const std::string cur = REXCVAR_GET(f2_render_resolution);
    std::string preview = cur.empty() ? "Custom (the render scale below)" : cur;
    for (const display::NamedSize& s : display::kSizes)
      if (cur == s.value) preview = s.name;
    auto pick = [&](const std::string& value) {
      if (display::Pick(value)) c.restart = true;
      c.dirty = true;
    };
    if (ImGui::BeginCombo("Render resolution", preview.c_str())) {
      for (const display::NamedSize& s : display::kSizes)
        if (ImGui::Selectable(s.name, cur == s.value) && cur != s.value) pick(s.value);
      if (ImGui::Selectable("Custom (the render scale below)", cur.empty()) && !cur.empty()) pick("");
      ImGui::EndCombo();
    }
    static char typed[24] = "";
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.0f);
    const bool entered = ImGui::InputTextWithHint("##f2_typed_resolution", "1920x1080", typed, sizeof(typed),
                                                  ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine();
    if ((ImGui::Button("Use this size") || entered) && typed[0]) {
      uint32_t w = 0, h = 0;
      if (display::ParseSize(typed, &w, &h)) {
        pick(std::to_string(w) + "x" + std::to_string(h));
        typed[0] = 0;
      } else {
        display::g_note = std::string("\"") + typed + "\" isn't a size: type WIDTHxHEIGHT, 640x360 to 15360x4320";
      }
    }
    if (!display::g_note.empty()) ImGui::TextDisabled("%s", display::g_note.c_str());
    Help("The resolution the game is drawn at, by name. The Xbox 360 GPU emulation draws a whole number of times "
         "the game's own 1280 x 720, so a name picks the smallest multiple that reaches it and that picture is "
         "fitted to the window: 1440p, 4K and 8K are drawn at exactly their size, 1080p as 2560 x 1440 made smaller "
         "(smoother edges, slower than a true 1080p would be). \"Match the screen\" does this for the monitor the "
         "game starts on. \"Xbox 360 original\" is what the console drew. Applies after a restart.");
  }
  {
    // The SDK takes resolution_scale for both axes unless an axis has its own (draw_resolution_scale_x/_y), so a
    // choice here clears those.
    // [f2-menus] 2026-11-10 (owner 16:08: "We also need to get native 8k rendering theoretically working."): 5x and
    // 6x. The games draw a 1280 x 720 screen, so 6x is 7680 x 4320; the SDK takes up to 7 an axis. Measured on the
    // owner's 10 GB card (f2-menus/cod2k8a, k8iw3c, k8iw3e): Call of Duty 2 hands over a 7680 x 4320 picture at 6x
    // with no errors; Call of Duty 4 and World at War draw 4x (5120 x 2880) cleanly, and above that the card's
    // memory is full (8967 of 10240 MB in use with Call of Duty 4 at 4x) and the GPU emulation's draws fail.
    const char* v[] = {"1", "2", "3", "4", "5", "6"};
    const char* n[] = {"1x (the console's size, 1280 x 720)", "2x (2560 x 1440)", "3x (3840 x 2160, 4K)",
                       "4x (5120 x 2880, 5K)",                "5x (6400 x 3600)", "6x (7680 x 4320, 8K)"};
    if (Choice("Render scale", "resolution_scale", v, n, 6, Applies::kAfterRestart, &c.restart)) {
      rex::cvar::SetFlagByName("draw_resolution_scale_x", "1");
      rex::cvar::SetFlagByName("draw_resolution_scale_y", "1");
      display::Pick("");  // [f2-menus] moved by hand: the Render resolution row shows Custom
      c.dirty = true;
    }
    Help("Everything the game draws, drawn this many times larger in each direction: sharper edges, text and distant "
         "detail at the same frame rate on a fast graphics card. Each step costs the square in graphics memory and "
         "time (4x is 16 times the pixels, 6x is 36 times). 5x and 6x need a graphics card with a lot of memory: "
         "when it runs out the picture stops drawing properly, and a lower scale brings it back. Applies after a "
         "restart.");
  }
  // [acct2-main] 2026-11-28 "Picture shape" (present_letterbox) is Call of Duty 3's "Black bars instead of stretching"
  // on VIDEO > Display now (DrawPresentRows): one setting, one label, in every game.
  if (Has("window_width") && Has("window_height")) {
    static const struct {
      const char* w;
      const char* h;
      const char* name;
    } kSizes[] = {{"0", "0", "The game's default"}, {"1280", "720", "1280 x 720"},  {"1600", "900", "1600 x 900"},
                  {"1920", "1080", "1920 x 1080"},   {"2560", "1440", "2560 x 1440"}, {"3840", "2160", "3840 x 2160"},
                  {"5120", "2880", "5120 x 2880"},   {"7680", "4320", "7680 x 4320 (8K)"}};
    constexpr int kSizeCount = int(sizeof(kSizes) / sizeof(kSizes[0]));
    const std::string w = Get("window_width"), h = Get("window_height");
    int current = -1;
    for (int i = 0; i < kSizeCount; ++i)
      if (w == kSizes[i].w && h == kSizes[i].h) current = i;
    const std::string preview = current >= 0 ? kSizes[current].name : w + " x " + h;
    if (ImGui::BeginCombo("Window size", preview.c_str())) {
      for (int i = 0; i < kSizeCount; ++i) {
        if (ImGui::Selectable(kSizes[i].name, i == current) && i != current) {
          rex::cvar::SetFlagByName("window_width", kSizes[i].w);
          rex::cvar::SetFlagByName("window_height", kSizes[i].h);
          c.dirty = true;
          c.restart = true;
        }
      }
      ImGui::EndCombo();
    }
    Help("The window's size when the game starts (full screen fills the monitor whatever this is). Applies after a "
         "restart.");
  }
}

// ------------------------------------------------------------------------------------------------- picture
const char* const kPictureSettings[8] = {"swap_post_effect", "present_effect", "present_fsr_sharpness_reduction",
                                         "present_cas_additional_sharpness", "anisotropic_override",
                                         "display_hdr", "display_hdr_paper_white", "display_hdr_peak"};

namespace {

// A 0-100% slider over a setting kept as another number (to_setting turns the percent into the setting's text).
bool PercentSlider(const char* label, const char* name, float percent, double (*to_setting)(double)) {
  if (!ImGui::SliderFloat(label, &percent, 0.0f, 100.0f, "%.0f%%")) return false;
  char text[32];
  std::snprintf(text, sizeof text, "%.3f", to_setting(std::clamp(percent, 0.0f, 100.0f)));
  rex::cvar::SetFlagByName(name, text);
  return true;
}

}  // namespace

void DrawPictureSection(PageContext& c) {
  if (Has("swap_post_effect")) {
    const char* v[] = {"none", "fxaa", "fxaa_extreme"};
    const char* n[] = {"Off", "FXAA", "FXAA (extreme)"};
    c.dirty |= Choice("Post-process AA", "swap_post_effect", v, n, 3, Applies::kAfterRestart, &c.restart);
    Help("Smooths jagged edges after the picture is drawn. Costs very little; Extreme smooths more and softens the "
         "picture a bit more. Applies after a restart.");
  }
  if (Has("present_effect")) {
    const char* v[] = {"bilinear", "cas", "fsr"};
    const char* n[] = {"Bilinear", "AMD CAS (sharpen)", "AMD FSR 1 (spatial)"};
    c.dirty |= Choice("Output scaling", "present_effect", v, n, 3, Applies::kAfterRestart, &c.restart);
    Help("How the finished picture is fitted to the window. Bilinear is plain and soft. AMD CAS sharpens it. AMD FSR "
         "1 upscales with sharper edges when the game draws fewer pixels than the window shows; at the window's own "
         "size it sharpens like CAS. Applies after a restart.");
    // The sharpness as a slider, as Call of Duty 3's: FSR 1's RCAS takes a reduction in stops (0 = sharpest, 2 =
    // softest), CAS an extra sharpness (0-1); both shown as 0-100%. The SDK reads them when the window's output starts.
    const std::string effect = Get("present_effect");
    if (effect == "fsr" && Has("present_fsr_sharpness_reduction")) {
      const float percent = static_cast<float>((1.0 - GetDouble("present_fsr_sharpness_reduction", 0.2) / 2.0) * 100.0);
      if (PercentSlider("FSR sharpness", "present_fsr_sharpness_reduction", percent,
                        [](double p) { return (1.0 - p / 100.0) * 2.0; }))
        c.dirty = c.restart = true;
      Help("How much FSR 1 sharpens the picture: 100% the most, 0% none. 90% is AMD's default. Applies after a "
           "restart.");
    } else if (effect == "cas" && Has("present_cas_additional_sharpness")) {
      const float percent = static_cast<float>(GetDouble("present_cas_additional_sharpness", 0.0) * 100.0);
      if (PercentSlider("CAS sharpness", "present_cas_additional_sharpness", percent,
                        [](double p) { return p / 100.0; }))
        c.dirty = c.restart = true;
      Help("Extra sharpening on top of AMD CAS's own: 0% its default, 100% the most. Applies after a restart.");
    } else if (Has("present_fsr_sharpness_reduction") || Has("present_cas_additional_sharpness")) {
      ImGui::TextDisabled("Sharpness: pick AMD CAS or AMD FSR 1 above.");
    }
  }
  if (Has("anisotropic_override")) {
    const char* v[] = {"-1", "0", "1", "2", "3", "4", "5"};
    const char* n[] = {"Game default", "Off", "1x", "2x", "4x", "8x", "16x"};
    c.dirty |= Choice("Anisotropic filtering", "anisotropic_override", v, n, 7, Applies::kAtOnce, &c.restart);
    Help("Keeps floors, roads and walls sharp when you look along them at a distance. 16x costs almost nothing on a "
         "modern GPU.");
  }
}

// [acct2-main] 2026-11-28 VIDEO > Colors (were the end of the picture section; Call of Duty 3 has them on Colors).
void DrawHdrRows(PageContext& c) {
  // [menus-native] 2026-11-24 Call of Duty 3's Video > Colors HDR rows (owner 15:55: "Start working all of what can
  // be ported from our cod3 f2 menu to the other games"). SDK patch 0044 (rex/ui/hdr_output.h): an HDR10 picture
  // (BT.2020, PQ) that keeps the game's look at the white level and lifts only its highlights. Live.
  if (Has("display_hdr")) {
    c.dirty |= Check("HDR output (HDR10, BT.2020)", "display_hdr", Applies::kAtOnce, &c.restart);
    Help("For an HDR display. The game keeps its look at the white level below; only its brightest highlights (sky, "
         "sun, lamps, fire, muzzle flashes) get brighter, up to the highlight level. This window and the console stay "
         "at the white level. Needs HDR turned on in your system's display settings (on Linux a Wayland desktop with "
         "HDR on, such as KDE Plasma or GNOME) and the Vulkan graphics API. Applies at once.");
    if (GetBool("display_hdr")) {
#if defined(F2_HAVE_HDR_OUTPUT)
      switch (rex::ui::GetHdrOutput()) {
        case rex::ui::HdrOutput::kActive:
          Help("Now: HDR10 picture.");
          break;
        case rex::ui::HdrOutput::kNotOffered:
          Help("Now: normal (SDR) picture: the display doesn't offer HDR to this window. Turn on HDR in your "
               "system's display settings, then switch this off and on again.");
          break;
        case rex::ui::HdrOutput::kNotSupported:
          Help("Now: normal (SDR) picture: HDR output needs the Vulkan graphics API.");
          break;
        default:
          break;
      }
#endif
      // Whole nits, as Call of Duty 3's rows keep them.
      auto nits = [&](const char* label, const char* name, float lo, float hi, double fallback) {
        if (!Has(name)) return;
        float value = static_cast<float>(GetDouble(name, fallback));
        if (ImGui::SliderFloat(label, &value, lo, hi, "%.0f nits", ImGuiSliderFlags_AlwaysClamp)) {
          rex::cvar::SetFlagByName(name, std::to_string(static_cast<int>(std::clamp(value, lo, hi) + 0.5f)));
          c.dirty = true;
        }
      };
      nits("HDR white level", "display_hdr_paper_white", 80.0f, 500.0f, 203.0);
      Help("How bright the game's white is (and this window's). Match your desktop's brightness for normal content "
           "(KDE: SDR brightness; Windows: SDR content brightness). 203 is the standard.");
      nits("HDR highlight level", "display_hdr_peak", 200.0f, 4000.0f, 1000.0);
      Help("The brightest the highlights get. At or below your display's peak brightness (its HDR rating: HDR400 = "
           "400, HDR600 = 600, HDR1000 = 1000). The game's own pure white text counts as a highlight too: lower this "
           "if it's too bright. Equal to the white level: no brighter highlights.");
    }
  }
}

// [acct2-main] 2026-11-28 VIDEO > Display: Call of Duty 3's V-Sync and black bars rows (ui/hud_overlay.cpp
// DrawVideoDisplay), the same settings, labels and help. The ports' old "V-Sync" row set the SDK's `vsync`, which is
// the emulated console's VBlank, not the present mode (graphics_system.cpp, the vsync worker), so it never stopped
// tearing; that row is DrawConsoleVsyncRow now, under its own name.
const char* const kPresentSettings[3] = {"vulkan_allow_present_mode_immediate",
                                         "d3d12_allow_variable_refresh_rate_and_tearing", "present_letterbox"};

void DrawPresentRows(PageContext& c, const char* graphics_api_setting) {
  const bool vk = Has("vulkan_allow_present_mode_immediate");
  const bool dx = Has("d3d12_allow_variable_refresh_rate_and_tearing");
  if (vk || dx) {
    // The flag of the graphics API the game starts with; both are written, so a later switch keeps the choice.
    const bool show_dx = dx && (!vk || (graphics_api_setting && graphics_api_setting[0] && Has(graphics_api_setting) &&
                                        Get(graphics_api_setting) == "d3d12"));
    bool on = show_dx ? !GetBool("d3d12_allow_variable_refresh_rate_and_tearing")
                      : !GetBool("vulkan_allow_present_mode_immediate");
    if (ImGui::Checkbox("V-Sync (no tearing)", &on)) {
      if (vk) rex::cvar::SetFlagByName("vulkan_allow_present_mode_immediate", on ? "false" : "true");
      if (dx) rex::cvar::SetFlagByName("d3d12_allow_variable_refresh_rate_and_tearing", on ? "false" : "true");
      c.restart = true;  // both are read when the window's swap chain is made
      c.dirty = true;
    }
    // [acct2-main] 2026-11-28 checked against ui/vulkan/vulkan_presenter.cpp (immediate, else mailbox, else FIFO
    // relaxed, else FIFO) and ui/d3d12/d3d12_presenter.cpp (Present with sync interval 0, tearing only when allowed)
    Help("Shows each new picture only when the monitor starts a new refresh, so there is no tearing (a horizontal "
         "split while turning). The game still draws as fast as it can with Direct3D 12, and with Vulkan where the "
         "graphics card offers mailbox mode (a newer picture replaces one still waiting); without it, Vulkan holds "
         "the frame rate to the monitor's refresh rate. Use the frame rate limit to cap it. Applies after a "
         "restart.");
  }
  if (Has("present_letterbox")) {
    c.dirty |= Check("Black bars instead of stretching", "present_letterbox", Applies::kAtOnce, &c.restart);
    Help("Keeps the picture's shape with black bars when the window has another shape (for example 16:9 on an "
         "ultrawide monitor, or 4:3 on a 16:9 one), instead of stretching it to the window. Applies at once.");
  }
}

// [acct2-main] 2026-11-28 The SDK's `vsync`: the emulated Xbox 360's own display signal (its VBlank), which the games
// wait on between frames (graphics_system.cpp, the vsync worker; read every millisecond). On: it comes at
// guest_vblank_rate, or at the video mode's rate (video_mode_refresh_rate, 60 Hz) when that is 0; off: every
// millisecond, and the GPU emulation's waits only yield instead of sleeping (command_processor.cpp). It has nothing to
// do with tearing. `note` adds what it means in this game (empty: nothing).
void DrawConsoleVsyncRow(PageContext& c, const char* note) {
  if (!Has("vsync")) return;
  double hz = Has("guest_vblank_rate") ? GetDouble("guest_vblank_rate", 0.0) : 0.0;
  if (hz <= 0.0) hz = Has("video_mode_refresh_rate") ? GetDouble("video_mode_refresh_rate", 60.0) : 60.0;
  hz = std::clamp(hz, 1.0, 1000.0);
  char label[96];
  std::snprintf(label, sizeof(label), "Hold the game to the console's display signal (%.0f Hz)###console_vsync", hz);
  c.dirty |= Check(label, "vsync", Applies::kAtOnce, &c.restart);
  char text[640];
  std::snprintf(text, sizeof(text),
                "The emulated Xbox 360's own display signal, which the game waits for between frames. On: it comes "
                "%.0f times a second, so the game draws at most %.0f frames a second%s. Off: it comes every "
                "millisecond, and the frame rate limit is the only limit. It doesn't change tearing: that is VIDEO > "
                "Display > V-Sync.%s%s",
                hz, hz, hz >= 999.0 ? " (no limit you'd notice)" : "", note && note[0] ? " " : "", note ? note : "");
  Help(text);
}

// ------------------------------------------------------------------------------------------------- EMULATION
namespace {

struct EmulationCheck {
  const char* name;
  const char* label;
  const char* help;
  // [acct2-main] 2026-11-28 kAtOnce: as the SDK declares the setting (f2_rows.cpp NeedsRestart), for the ones read
  // where they're used; kAfterRestart where the SDK reads it once while setting up, whatever it declares.
  Applies applies = Applies::kAfterRestart;
};

// Call of Duty 3's wording (recomp/src/ui/hud_overlay.cpp, EMULATION), for the settings that are the SDK's.
const EmulationCheck kReadbackChecks[] = {
    // [acct2-main] 2026-11-28 the SDK reads these three at each copy (graphics/command_processor.cpp
    // IsPresentedFrontbuffer, UnwatchResolveRangeQuietly): no restart, except that full_deferred doesn't declare it
    {"readback_resolve_cpu_reads_only", "Only the results the game reads",
     "Copies back only the results the game's own code reads, not every one. Off copies them all, as the emulator "
     "first did (slower, the same picture).",
     Applies::kAtOnce},
    {"readback_resolve_cpu_pages_only", "Only the parts the game reads",
     "Of those, copies only the pieces of memory the game reads. Off copies each result whole.", Applies::kAtOnce},
    {"readback_resolve_full_deferred", "Full readback without waiting",
     "With Full, the GPU emulation doesn't stop at each copy to wait for the graphics card. Off waits there, as "
     "before (slower).",
     Applies::kAtOnce},
};
const EmulationCheck kSpeedupChecks[] = {
    {"vulkan_reuse_draw_state", "Reuse the last draw's state when nothing changed",
     "A draw that changes no setting reuses everything the previous draw set up, instead of setting it all up "
     "again."},
    {"vulkan_skip_unchanged_fetch_constants", "Skip slots the game rewrote unchanged",
     "When the game writes a texture or geometry slot with the value it already had, nothing is looked up again."},
    {"vulkan_sampler_cache", "Cache texture samplers",
     "Keeps each texture filter setting once it's worked out, instead of working it out for every draw."},
    {"vulkan_reuse_texture_descriptors", "Reuse texture sets",
     "A draw that uses the same textures as an earlier one in the frame reuses that one's set."},
    {"vulkan_dynamic_constant_offsets", "Draw constants without copying",
     "Points the graphics card at each draw's constants with an offset instead of setting up a new binding for "
     "every draw."},
    {"vulkan_resolve_into_textures", "Copy resolved pictures straight into textures",
     "When the game turns a finished picture into a texture, it's copied there directly instead of through the "
     "emulated memory."},
    {"vulkan_vertex_refetch", "Re-check rewritten geometry",
     "Sends geometry to the graphics card again when the game rewrote it in place, even at the same address."},
    {"vulkan_texture_memo", "Remember each draw's textures",
     "When a draw's textures haven't changed since the last draw, the same textures and filters are used without "
     "looking them up again."},
};
const EmulationCheck kSoundChecks[] = {
    {"xma_restart_without_reopen", "Reuse the sound decoder on a restart",
     "When a sound starts again, the emulated sound chip's decoder is reset instead of built again. Much less work "
     "for the sound thread."},
    {"audio_pace_callbacks", "Steady sound timing",
     "Hands sound to your speakers in evenly spaced pieces instead of bursts. Off can make sounds repeat."},
};
}  // namespace

// [acct2-main] 2026-11-28 EMULATION's settings by where their rows are now (VIDEO > Renderer and GPU speed-ups,
// SOUND > Audio engine), each page's reset taking its own, as in Call of Duty 3 since 11-21.
const char* const kRendererSettings[kRendererSettingCount] = {
    "render_target_path_vulkan", "render_target_path_d3d12", "native_2x_msaa", "readback_resolve",
    "readback_resolve_cpu_reads_only", "readback_resolve_cpu_pages_only", "readback_resolve_full_deferred",
    "clear_memory_page_state", "vulkan_pipeline_creation_threads", "d3d12_pipeline_creation_threads",
    "async_shader_compilation", "store_shaders",
};
const char* const kSpeedupSettings[kSpeedupSettingCount] = {
    "vulkan_reuse_draw_state", "vulkan_skip_unchanged_fetch_constants", "vulkan_sampler_cache",
    "vulkan_reuse_texture_descriptors", "vulkan_dynamic_constant_offsets", "vulkan_resolve_into_textures",
    "vulkan_vertex_refetch", "vulkan_texture_memo",
};
const char* const kSoundChipSettings[kSoundChipSettingCount] = {"xma_restart_without_reopen", "audio_pace_callbacks"};

namespace {

template <size_t N>
bool AnyOf(const EmulationCheck (&checks)[N]) {
  for (const EmulationCheck& k : checks)
    if (Has(k.name)) return true;
  return false;
}

template <size_t N>
void DrawChecks(PageContext& c, const EmulationCheck (&checks)[N]) {
  for (const EmulationCheck& k : checks) {
    if (!Has(k.name)) continue;
    c.dirty |= Check(k.label, k.name, k.applies, &c.restart);
    Help(k.help);
  }
}

}  // namespace

// [acct2-main] 2026-11-28 VIDEO > Renderer: the GPU emulation's own rows (were EMULATION's; owner 09:01, SYSTEM's and
// EMULATION's rows under VIDEO as Call of Duty 3 has them since 11-21). A port draws its native renderer row first.
void DrawRendererRows(PageContext& c) {
  {
    static bool logged = false;  // once, for test runs: which of the SDK's settings this build has
    if (!logged) {
      logged = true;
      std::string missing;
      int have = 0, all = 0;
      auto count = [&](const char* const* list, int n) {
        for (int k = 0; k < n; ++k) {
          ++all;
          if (Has(list[k])) ++have;
          else missing += std::string(" ") + list[k];
        }
      };
      count(kRendererSettings, kRendererSettingCount);
      count(kSpeedupSettings, kSpeedupSettingCount);
      count(kSoundChipSettings, kSoundChipSettingCount);
      REXLOG_INFO("f2: emulation rows: {} of {} SDK settings in this build{}{}", have, all,
                  missing.empty() ? "" : "; missing:", missing);
    }
  }
  Help("How the Xbox 360's graphics are emulated. The defaults are the tested ones: change a row to compare, or when "
       "something in the picture is wrong. Most apply after a restart.");
  if (Has("render_target_path_vulkan") || Has("render_target_path_d3d12") || Has("native_2x_msaa")) {
    Section("Video memory");
    if (Has("render_target_path_vulkan")) {
      const char* v[] = {"", "fbo", "fsi"};
      const char* n[] = {"Automatic (host render targets)", "Host render targets",
                         "Pixel shader interlock (experimental)"};
      c.dirty |= Choice("Render target emulation (Vulkan)", "render_target_path_vulkan", v, n, 3,
                        Applies::kAfterRestart, &c.restart);
    }
    if (Has("render_target_path_d3d12")) {
      const char* v[] = {"", "rtv", "rov"};
      const char* n[] = {"Automatic", "Host render targets", "Rasterizer-ordered views"};
      c.dirty |= Choice("Render target emulation (Direct3D 12)", "render_target_path_d3d12", v, n, 3,
                        Applies::kAfterRestart, &c.restart);
    }
    if (Has("render_target_path_vulkan") || Has("render_target_path_d3d12"))
      Help("How the Xbox 360's own render memory is emulated. Host render targets draw with the graphics card's own "
           "blending, but copy pictures between render targets whenever the game reuses its video memory. Pixel "
           "shader interlock emulates that memory exactly and never copies, but every pixel does more work. Applies "
           "after a restart.");
    if (Has("native_2x_msaa")) {
      c.dirty |= Check("Draw the game's 2x MSAA as real 2x (faster)", "native_2x_msaa", Applies::kAfterRestart,
                       &c.restart);
      Help("On: your GPU's 2x MSAA. Off: 4x MSAA keeping two of the samples, which places them exactly like the "
           "Xbox 360 but is about twice the work for the GPU. Applies after a restart.");
    }
  }

  if (Has("readback_resolve")) {
    Section("Resolve readback");
    const char* v[] = {"none", "fast", "some", "full"};
    const char* n[] = {"Off", "Fast", "On cache miss", "Full (accurate, slow)"};
    // [acct2-main] 2026-11-28 read at each copy (graphics/command_processor.cpp GetReadbackResolveMode): at once
    c.dirty |= Choice("Resolve readback", "readback_resolve", v, n, 4, Applies::kAtOnce, &c.restart);
    Help("Copies some of the emulated GPU's results back so the game can read them (in Call of Duty 3 lens flares "
         "and the sun shine through walls without it). Fast copies every frame and the game reads the previous "
         "frame's copy; On cache miss copies only when the game asks for one it doesn't have yet; Full is exact but "
         "stops the GPU emulation at each copy. "
         "Applies at once.");
    DrawChecks(c, kReadbackChecks);
  }

  if (Has("clear_memory_page_state")) {
    Section("Memory");
    // [acct2-main] 2026-11-28 read at the end of each frame (graphics/vulkan/command_processor.cpp EndSubmission,
    // d3d12 the same): at once
    c.dirty |= Check("Re-send all memory the game wrote, every frame", "clear_memory_page_state", Applies::kAtOnce,
                     &c.restart);
    Help("Off: only memory the game changed since the last frame is sent to the emulated GPU again. On: everything "
         "the game's code ever wrote is sent again every frame. Slower; for when something in the world goes "
         "missing or stops updating. Applies at once.");
  }

  Section("Shaders");
  {
    const unsigned cpus = std::max(1u, std::thread::hardware_concurrency());
    for (const char* name : {"vulkan_pipeline_creation_threads", "d3d12_pipeline_creation_threads"}) {
      if (!Has(name)) continue;
      int threads = GetInt(name, -1);
      ImGui::PushID(name);
      const bool changed =
          ImGui::SliderInt(name[0] == 'v' ? "Shader build threads (Vulkan)" : "Shader build threads (Direct3D 12)",
                           &threads, -1, static_cast<int>(cpus), threads < 0 ? "auto (CPUs - 1)" : "%d");
      ImGui::PopID();
      if (changed) {
        rex::cvar::SetFlagByName(name, std::to_string(threads));
        c.dirty = c.restart = true;
      }
      Help("CPU threads that turn the Xbox 360's shaders into your graphics card's the first time a new effect "
           "appears. Auto uses all but one. Applies after a restart.");
    }
  }
  if (Has("async_shader_compilation")) {
    c.dirty |= Check("Asynchronous shader compilation", "async_shader_compilation", Applies::kAtOnce, &c.restart);
    Help("While a new effect's shader is still being built, keep playing and draw it a moment later, instead of "
         "pausing the game until it's ready.");
  }
  if (Has("store_shaders")) {
    c.dirty |= Check("Store shader cache on disk", "store_shaders", Applies::kAfterRestart, &c.restart);
    Help("Saves built shaders, so the next session doesn't stutter on effects you've already seen.");
  }

}

// [acct2-main] 2026-11-28 VIDEO > GPU speed-ups (were EMULATION's).
bool HasSpeedupRows() { return AnyOf(kSpeedupChecks); }
void DrawSpeedupRows(PageContext& c) {
  if (!AnyOf(kSpeedupChecks)) return;
  Section("GPU speed-ups (Vulkan)");
  Help("Shortcuts in the GPU emulation. Each was checked to draw the same picture in Call of Duty 3; turning "
       "one off is for comparing, or for a picture problem. Applies after a restart.");
  DrawChecks(c, kSpeedupChecks);
}

// [acct2-main] 2026-11-28 SOUND > Audio engine (was EMULATION's Sound chip; Call of Duty 3's SOUND has it).
void DrawSoundChipRows(PageContext& c) {
  if (!AnyOf(kSoundChecks)) return;
  Section("Audio engine");
  Help("How the Xbox 360's sound chip is emulated. Applies after a restart.");
  DrawChecks(c, kSoundChecks);
}

// ------------------------------------------------------------------------------------------------- SOUND
void DrawSoundPage(PageContext& c) {
  if (ResetButton("reset_sound", "sound settings")) {
    c.restart |= ResetSettings({"audio_device", "audio_mute", "audio_output_layout"});
    for (const char* name : kSoundChipSettings)  // [acct2-main] 2026-11-28 the Audio engine rows (were EMULATION's)
      if (Has(name)) c.restart |= ResetSettings({name});
    c.dirty = true;
  }
  Section("Output");
  if (Has("audio_device")) {
    static std::vector<std::string> outputs;  // refreshed when the list opens
    const std::string chosen = Get("audio_device");
    const std::string preview = chosen.empty() ? std::string("System default") : chosen;
    std::string pick;
    bool picked = false;
    if (ImGui::BeginCombo("Sound output", preview.c_str())) {
      if (ImGui::IsWindowAppearing()) outputs = rex::audio::ListOutputDevices();
      if (ImGui::Selectable("System default", chosen.empty())) picked = true;
      bool chosen_listed = chosen.empty();
      for (const std::string& name : outputs) {
        chosen_listed |= name == chosen;
        if (ImGui::Selectable(name.c_str(), name == chosen)) {
          pick = name;
          picked = true;
        }
      }
      if (!chosen_listed) {
        const std::string missing = chosen + " (not connected)";
        ImGui::Selectable(missing.c_str(), true);
      }
      ImGui::EndCombo();
    }
    if (picked && pick != chosen) {
      rex::cvar::SetFlagByName("audio_device", pick);
      c.save_now = true;  // at once, as Call of Duty 3's
    }
    const std::string playing = rex::audio::CurrentOutputDevice();
    if (!playing.empty()) ImGui::TextDisabled("Playing on: %s", playing.c_str());
    Help("Where the game's sound plays, saved at once.");
  }
  DrawSpeakersRow(c);
  c.dirty |= Check("Mute all sound", "audio_mute", Applies::kAtOnce, &c.restart);
  Help("The game's own volume sliders are in its Options.");
}

// Call of Duty 3's Speakers row (ui/hud_overlay.cpp DrawSpeakerLayout), for every game.
void DrawSpeakersRow(PageContext& c) {
  if (!Has("audio_output_layout")) return;
  using rex::audio::OutputLayout;
  static constexpr struct {
    OutputLayout layout;
    const char* label;
  } kLayouts[] = {
      {OutputLayout::kAuto, "Automatic (the device's own)"},
      {OutputLayout::kStereo, "Stereo speakers"},
      {OutputLayout::kHeadphones, "Headphones (virtual surround)"},
      {OutputLayout::kSurround51, "5.1 surround"},
      {OutputLayout::kSurround71, "7.1 surround"},
  };
  const OutputLayout chosen = rex::audio::ParseOutputLayout(Get("audio_output_layout"));
  const char* preview = kLayouts[0].label;
  for (const auto& l : kLayouts) {
    if (l.layout == chosen) preview = l.label;
  }
  if (ImGui::BeginCombo("Speakers", preview)) {
    for (const auto& l : kLayouts) {
      if (ImGui::Selectable(l.label, l.layout == chosen) && l.layout != chosen) {
        rex::cvar::SetFlagByName("audio_output_layout", rex::audio::OutputLayoutName(l.layout));
        c.save_now = true;  // at once, as the sound output is
      }
    }
    ImGui::EndCombo();
  }
  const std::string mixing = rex::audio::CurrentOutputLayout();
  if (!mixing.empty()) ImGui::TextDisabled("Mixing for: %s", mixing.c_str());
  Help("What the game's 5.1 sound is mixed for. Automatic follows the output: stereo for two channels, 5.1 or 7.1 "
       "for a surround system. Headphones places the five speakers around your head, for headphones on a stereo "
       "output. 7.1 plays each surround on the side and the back speaker. A change takes effect at once, with a "
       "moment of silence.");
}

// ------------------------------------------------------------------------------------------------- player
const char* const kPlayerSettings[6] = {"user_name", "user_name_2", "user_name_3", "user_name_4",
                                        "input_player_order", "user_language"};

namespace {

// A name the game can take: at most `max` bytes, no control characters and none of the characters its console
// reads as something else (quotes, \, %, ;). The SDK applies its own rule again when the game asks for the name.
std::string SafeName(const char* text, size_t max) {
  std::string out;
  for (const char* p = text; *p && out.size() < max; ++p) {
    const unsigned char ch = static_cast<unsigned char>(*p);
    if (ch < 0x20 || ch == 0x7F || ch == '"' || ch == '\\' || ch == '%' || ch == ';') continue;
    out += static_cast<char>(ch);
  }
  while (!out.empty() && out.back() == ' ') out.pop_back();
  return out;
}

// One name row: a text box that keeps what is being typed until Enter or the box is left.
bool NameRow(const char* label, const char* hint, const char* setting, size_t max, char* buffer, size_t size,
             bool* editing) {
  if (!*editing) std::snprintf(buffer, size, "%s", Get(setting).c_str());
  ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12.0f);
  const bool entered =
      ImGui::InputTextWithHint(label, hint, buffer, max + 1, ImGuiInputTextFlags_EnterReturnsTrue);
  *editing = ImGui::IsItemActive();
  if (!entered && !ImGui::IsItemDeactivatedAfterEdit()) return false;
  *editing = false;
  const std::string name = SafeName(buffer, max);
  if (name == Get(setting)) return false;
  rex::cvar::SetFlagByName(setting, name);
  return true;
}

}  // namespace

void DrawPlayerSection(PageContext& c) {
  // [acct2-main] 2026-11-28 the names only: the controller order is CONTROLS > Controller (DrawControllerOrderRows),
  // the console language LANGUAGE (DrawConsoleLanguageRows), as Call of Duty 3 has them.
  const bool names = Has("user_name");
  if (!names) return;
  Section("Player");
  if (names) {
    static char name[32] = "";
    static bool editing = false;
    if (NameRow("Player name", "User", "user_name", 15, name, sizeof(name), &editing)) {
      c.restart = true;
      c.dirty = true;
    }
    Help("Your name in the game, up to 15 characters (the gamertag's room): the name others see in multiplayer. "
         "Empty: \"User\". The game reads it when it starts. Quotes, \\, % and ; are left out.");
    if (Has("user_name_2")) {
      static char others[3][32] = {};
      static bool other_editing[3] = {};
      static const char* const kNames[] = {"user_name_2", "user_name_3", "user_name_4"};
      static const char* const kLabels[] = {"Player 2 name", "Player 3 name", "Player 4 name"};
      static const char* const kHints[] = {"Player 2", "Player 3", "Player 4"};
      for (int i = 0; i < 3; ++i) {
        if (!Has(kNames[i])) continue;
        if (NameRow(kLabels[i], kHints[i], kNames[i], 14, others[i], sizeof(others[i]), &other_editing[i])) {
          c.restart = true;
          c.dirty = true;
        }
      }
      Help("The names of split-screen players 2 to 4, up to 14 characters each. Empty: the game's own. The game "
           "reads them when it starts.");
    }
  }
}

// [acct2-main] 2026-11-28 CONTROLS > Controller: which player each controller plays as (was GAME's Player section).
void DrawControllerOrderRows(PageContext& c) {
  const bool order_row = Has("input_player_order");
  if (!order_row) return;
  Section("Controllers");
  {
    // [acct2-main] 2026-11-28 f2_player_order.h: the same parser and swap as Call of Duty 3's (were two copies)
    namespace po = player_order;
    int order[po::kPads];  // the player (0-3) of each controller, in connection order
    const std::string text = Get("input_player_order");
    if (!po::Parse(text, order))
      ImGui::TextDisabled("\"%s\" isn't an order of players 1 to 4: a choice below replaces it.", text.c_str());
    static const char* const kPlayers[] = {"Player 1", "Player 2", "Player 3", "Player 4"};
    static const char* const kPads[] = {"First controller to connect", "Second controller", "Third controller",
                                        "Fourth controller"};
    bool changed = false;
    for (int i = 0; i < po::kPads; ++i) {
      int player = order[i];
      ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8.0f);
      if (ImGui::Combo(kPads[i], &player, kPlayers, 4)) changed |= po::Give(order, i, player);
    }
    if (ImGui::Button("Reset to connection order")) {
      for (int i = 0; i < po::kPads; ++i) order[i] = i;
      changed = true;
    }
    if (changed) {
      rex::cvar::SetFlagByName("input_player_order", po::Text(order));
      c.dirty = true;
    }
    Help("Which player each controller plays as, by the order the controllers connected. It applies at once. The "
         "keyboard and mouse always play as player 1, together with the controller that is player 1.");
  }
}

// [acct2-main] 2026-11-28 LANGUAGE > Console language (was GAME's Player section's "Language").
void DrawConsoleLanguageRows(PageContext& c) {
  const bool language = Has("user_language");
  if (language) {
    // [menus-native] 2026-11-24 Call of Duty 3's LANGUAGE > Console language (the SDK's user_language, what
    // XGetLanguage answers; the setup tool's "Console language", the same setting). Xbox 360 language numbers.
    static const char* const kValues[] = {"1", "3", "4", "5", "6", "2", "7", "9", "11", "12"};
    static const char* const kNames[] = {"English", "German",   "French",     "Spanish", "Italian",
                                         "Japanese", "Korean", "Portuguese", "Polish",  "Russian"};
    constexpr int kCount = static_cast<int>(std::size(kValues));
    const std::string now = Get("user_language");
    if (std::find_if(std::begin(kValues), std::end(kValues), [&](const char* v) { return now == v; }) ==
        std::end(kValues))
      ImGui::TextDisabled("Console language now: %s (set outside this list)", now.c_str());
    c.dirty |= Choice("Console language", "user_language", kValues, kNames, kCount, Applies::kAfterRestart,
                      &c.restart);
    Help("The console's language, the setup tool's Console language (the same setting). The game reads it when it "
         "starts and takes its text and voices in it when the disc has them; a disc without that language keeps its "
         "own. Applies after a restart.");
  }
}

// ------------------------------------------------------------------------------------------------- INTERFACE
// [acct2-main] 2026-11-28 INTERFACE > This window: theme, text size, opacity (the settings the game named in SetLook),
// and the controller shortcut that opens the window (was CONTROLS' "Controller" section).
void DrawThisWindowRows(PageContext& c, const char* pad_shortcut_setting) {
  const LookSettings& look = Look();
  Section("Look");
  size_t count = 0;
  const Theme* themes = Themes(&count);
  const Theme& chosen = CurrentTheme();
  if (ImGui::BeginCombo("Theme", chosen.label)) {
    for (size_t i = 0; i < count; ++i) {
      const bool selected = &themes[i] == &chosen;
      if (ImGui::Selectable(themes[i].label, selected) && !selected) {
        rex::cvar::SetFlagByName(look.theme_name, themes[i].id);
        c.dirty = true;
      }
      if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", themes[i].description);
      if (selected) ImGui::SetItemDefaultFocus();
    }
    ImGui::EndCombo();
  }
  Help(chosen.description);
  {
    const char* v[] = {"14", "16", "18", "20", "24"};
    const char* n[] = {"Small", "Normal", "Large", "Larger", "Largest"};
    c.dirty |= Choice("Text size", look.text_size_name, v, n, 5, Applies::kAtOnce, &c.restart);
    Help("The size of the text in this window. The game's own menus are not changed.");
  }
  {  // [menus-native] 2026-12-07 portlayout: Call of Duty 3's row, in % from 60 to 100
    float opacity = static_cast<float>(GetDouble(look.opacity_name)) * 100.0f;
    if (ImGui::SliderFloat("Window opacity", &opacity, 60.0f, 100.0f, "%.0f%%", ImGuiSliderFlags_AlwaysClamp)) {
      rex::cvar::SetFlagByName(look.opacity_name, std::to_string(opacity / 100.0f));
      c.dirty = true;
    }
  }
  Help("Lower it to see the game behind this window while you change settings.");
  // [menus-native] 2026-12-07 portlayout: no "Opening it" row: no controller hold, as in Call of Duty 3
  (void)pad_shortcut_setting;
}

// [acct2-main] 2026-11-28 INTERFACE > On screen: the version number (was the end of the INTERFACE page)
void DrawOnScreenRows(PageContext& c) {
  // [menus-native] 2026-11-25 Call of Duty 3's row (owner 2026-10-27 18:31 "the version in the top right corner, with
  // a toggle"); in the other games the top right is the game's own frame rate counter, so the top left
  if (version::Offered()) {
    c.dirty |= Check("Show the version number (top left)", "f2_show_version", Applies::kAtOnce, &c.restart);
    ImGui::TextDisabled("This game: %s.", version::Text().c_str());
    Help("The setup tool version this game was built with, small and faint in the top left corner, so a problem "
         "can be matched to its version.");
  }
}

// ------------------------------------------------------------------------------------------------- CONTROLS
// [acct2-main] 2026-11-28 CONTROLS > Key bindings: the SDK's keyboard pad, a key for each controller button (was the
// end of the CONTROLS page). Shown while the keyboard and mouse play.
const char* const kPadKeySettings[kPadKeyCount][2] = {
    {"keybind_a", "A"}, {"keybind_b", "B"}, {"keybind_x", "X"}, {"keybind_y", "Y"},
    {"keybind_left_trigger", "Left trigger (aim)"}, {"keybind_right_trigger", "Right trigger (fire)"},
    {"keybind_left_shoulder", "Left shoulder"}, {"keybind_right_shoulder", "Right shoulder"},
    {"keybind_lstick_up", "Move forward"}, {"keybind_lstick_down", "Move back"},
    {"keybind_lstick_left", "Move left"}, {"keybind_lstick_right", "Move right"},
    {"keybind_lstick_press", "Left stick press (sprint)"}, {"keybind_rstick_up", "Look up"},
    {"keybind_rstick_down", "Look down"}, {"keybind_rstick_left", "Look left"},
    {"keybind_rstick_right", "Look right"}, {"keybind_rstick_press", "Right stick press (melee)"},
    {"keybind_dpad_up", "D-pad up"}, {"keybind_dpad_down", "D-pad down"}, {"keybind_dpad_left", "D-pad left"},
    {"keybind_dpad_right", "D-pad right"}, {"keybind_back", "Back"}, {"keybind_start", "Start"},
};

void DrawPadKeyRows(PageContext& c, const char* help) {
  if (!GetBool("mnk_mode")) {
    ImGui::TextDisabled("Keyboard & mouse is off (CONTROLS > Mouse): the keys below apply once it's on.");
    ImGui::BeginDisabled();
  }
  Section("Keys for the controller's buttons");
  Help(help && help[0] ? help
                       : "A key for each controller button. Several keys go with commas (Semicolon,Space). Names: "
                         "letters and digits, Space, Return, Tab, Backspace, Up, Down, Left, Right, Shift+Up, LMB, "
                         "RMB. Type, then press Enter.");
  for (const auto& bind : kPadKeySettings) c.dirty |= TextRow(bind[1], bind[0], &c.restart);
  if (!GetBool("mnk_mode")) ImGui::EndDisabled();
}

// [acct2-main] 2026-11-28 CONTROLS > Mouse's first rows, as Call of Duty 3's Mouse tab starts: the keyboard and mouse
// on or off, then how the mouse aims. A port's own mouse rows follow (`game_rows`), then the acceleration.
void DrawKeyboardMouseRows(PageContext& c, const char* mouse_look,
                           const std::function<void(PageContext&)>& game_rows) {
  c.dirty |= Check("Keyboard & mouse", "mnk_mode", Applies::kAtOnce, &c.restart);
  Help("Play with the keyboard and mouse. A controller keeps working either way. In the menus each key of Key "
       "bindings presses a controller button; in a level too, unless the game's own PC keys are on (where a port has "
       "them).");
  const bool mnk = GetBool("mnk_mode");
  if (!mnk) ImGui::TextDisabled("Keyboard & mouse is off: the rows below apply once it's on.");
  ImGui::BeginDisabled(!mnk);
  // [acct2-main] 2026-11-28 Call of Duty 3's "Mouse aim" (f2_mouse_aim.h), in place of the two boxes "The mouse turns
  // the view" and the port's own "Aim with the game's own mouse look"
  const bool has_look = mouse_look && mouse_look[0] && Has(mouse_look);
  int mode = mouse_aim::kOff;
  if (has_look || Has("mnk_mouse")) {
    const mouse_aim::Switches now{has_look && GetBool(mouse_look), GetBool("mnk_mouse")};
    mode = mouse_aim::ModeOf(has_look, now.look, now.stick);
    static const char* const kModes[] = {"The game's own mouse look (as on the PC)", "Right-stick emulation", "Off"};
    const int first = mouse_aim::FirstShown(has_look);
    int shown = mode - first;
    if (ImGui::Combo("Mouse aim", &shown, kModes + first, 3 - first)) {
      mode = shown + first;
      const mouse_aim::Switches to = mouse_aim::SwitchesFor(static_cast<mouse_aim::Mode>(mode), has_look, now);
      if (has_look && to.look != now.look) {
        rex::cvar::SetFlagByName(mouse_look, to.look ? "true" : "false");
        Changed(mouse_look, Applies::kAtOnce, &c.restart);
      }
      if (Has("mnk_mouse") && to.stick != now.stick) {
        rex::cvar::SetFlagByName("mnk_mouse", to.stick ? "true" : "false");
        Changed("mnk_mouse", Applies::kAtOnce, &c.restart);
      }
      c.dirty = true;
    }
    Help(has_look
             ? "The game's own mouse look turns the view as the PC copy does, at any frame rate, with the pointer held "
               "while you play (the motion is the game's alone: the view never turns twice). Right-stick emulation "
               "turns mouse movement into a push of the right stick, so it has a top speed. Off: the mouse doesn't "
               "aim. Applies at once."
             : "Right-stick emulation turns mouse movement into a push of the right stick, so it has a top speed. Off: "
               "the mouse doesn't aim. Applies at once.");
  }
  if (!has_look || mode == mouse_aim::kGameLook) {
    if (game_rows) game_rows(c);
    accel::DrawRows(c);  // [f2-menus] 2026-11-11 mouse acceleration inside the game (a port that applies it says so)
  } else if (mode == mouse_aim::kStick) {
    ImGui::TextDisabled("Its speed: Stick sensitivity, on the Controller tab.");
  }
  ImGui::EndDisabled();
}

// [acct2-main] 2026-11-28 CONTROLS > Controller: Call of Duty 3's "Stick sensitivity" (the SDK's mnk_sensitivity, the
// mouse-to-stick emulation's speed; was "Mouse sensitivity" on the ports' Mouse tab), with its note when not in use.
void DrawStickSensitivityRow(PageContext& c, const char* mouse_look) {
  if (!Has("mnk_sensitivity")) return;
  c.dirty |= SliderDouble("Stick sensitivity", "mnk_sensitivity", 0.05, 10.0, "%.2f", Applies::kAtOnce, &c.restart);
  Help("How far a mouse movement pushes the emulated right stick: only with Mouse aim set to Right-stick emulation "
       "(Mouse tab).");
  const bool has_look = mouse_look && mouse_look[0] && Has(mouse_look);
  if (mouse_aim::ModeOf(has_look, has_look && GetBool(mouse_look), GetBool("mnk_mouse")) != mouse_aim::kStick)
    ImGui::TextDisabled("Not in use now: Mouse aim isn't Right-stick emulation.");
}

// [acct2-main] 2026-11-28 Rows the ports had each written out (or not at all), once for all of them.
void DrawGraphicsApiRow(PageContext& c, const char* setting) {
#ifdef _WIN32
  if (!setting || !Has(setting)) return;
  const char* v[] = {"auto", "vulkan", "d3d12"};
  const char* n[] = {"Automatic (Vulkan, else Direct3D 12)", "Vulkan", "Direct3D 12"};
  c.dirty |= Choice("Graphics API", setting, v, n, 3, Applies::kAfterRestart, &c.restart);
  Help("Which graphics API draws the game. Automatic uses Vulkan, as on Linux, and Direct3D 12 when Vulkan can't "
       "start. Applies after a restart.");
#else
  (void)c;
  (void)setting;
#endif
}

// CONTROLS > Mouse: input-port's turn while aiming down the sights (<game>_ads_model, _coefficient, _percent;
// inputkit::sensscale::AdsScale on the game's own zoom ratio, which the game's CL_MouseMove multiplies the mouse turn
// by). So they count with the game's own mouse look, not with the mouse-to-stick rows.
void DrawAdsRows(PageContext& c, const char* model, const char* coefficient, const char* percent) {
  if (!model || !Has(model)) return;
  Section("Aiming down the sights");
  const char* v[] = {"0", "1"};
  const char* n[] = {"The game's own", "Monitor distance"};
  c.dirty |= Choice("Zoomed mouse turn", model, v, n, 2, Applies::kAtOnce, &c.restart);
  Help("How much slower the mouse turns while you aim down the sights. The game's own: by its zoom, as on the "
       "console. Monitor distance: a mouse movement turns the same point of the picture onto the crosshair whether "
       "zoomed or not, at the distance below (modern Call of Duty's and Battlefield's way). With the game's own mouse "
       "look only. Applies at once.");
  if (GetInt(model, 0) == 1 && coefficient && Has(coefficient)) {
    c.dirty |= SliderDouble("Monitor distance", coefficient, 0.0, 5.0, "%.2f", Applies::kAtOnce, &c.restart);
    Help("Where on the picture the zoomed and normal turns match, in half-heights from its center: 1.33 is the edge "
         "of a 4:3 picture (modern Call of Duty's 133%), 0 the center.");
  }
  if (percent && Has(percent)) {
    c.dirty |= SliderDouble("Zoomed mouse turn, percent", percent, 0.0, 200.0, "%.0f %%", Applies::kAtOnce,
                            &c.restart);
    Help("A last factor on the zoomed turn: 100 % as above, 50 % half as fast, 200 % twice as fast.");
  }
}

// CONTROLS > Controller: Call of Duty 3's "Vibrate while using keyboard and mouse" (input-port's
// <game>_rumble_with_keys, inputkit/rex/rumble_hold.h), the same label and help.
void DrawRumbleWithKeysRow(PageContext& c, const char* setting) {
  if (!setting || !Has(setting)) return;
  c.dirty |= Check("Vibrate while using keyboard and mouse", setting, Applies::kAtOnce, &c.restart);
  Help("Lets the first controller vibrate while you play with the keyboard and mouse. Off (the default): it stays still "
       "until one of its buttons, triggers or sticks is used. Players 2-4 on their own controllers always feel the "
       "game's vibration.");
}

// ------------------------------------------------------------------------------------------------- test script
TestScript::TestScript(const std::string& script) {
  size_t start = 0;
  while (start < script.size()) {
    size_t end = script.find('|', start);
    if (end == std::string::npos) end = script.size();
    const std::string entry = script.substr(start, end - start);
    start = end + 1;
    const size_t colon = entry.find(':');
    if (colon == std::string::npos || colon == 0 || colon + 1 >= entry.size()) continue;
    steps_.push_back({std::strtod(entry.c_str(), nullptr), entry.substr(colon + 1)});
  }
}

void TestScript::Run(Overlay& overlay, CommandQueue& commands) {
  if (next_ >= steps_.size()) return;
  const auto now = std::chrono::steady_clock::now();
  if (!started_) {
    first_ = now;
    started_ = true;
  }
  const double since = std::chrono::duration<double>(now - first_).count();
  while (next_ < steps_.size() && since >= steps_[next_].seconds) {
    const std::string& action = steps_[next_++].action;
    REXLOG_INFO("f2: test step: {}", action);
    if (action == "open" && !overlay.WindowOpen()) {
      overlay.Toggle("test step");
    } else if (action == "close" && overlay.WindowOpen()) {
      overlay.Toggle("test step");
    } else if (action.rfind("page ", 0) == 0) {
      // [acct2-main] 2026-11-28 a page's name from before the layout of every game was made one (f2_layout.h)
      const std::string asked = action.substr(5);
      const std::string label = f2::layout::CurrentPage(asked.c_str());
      if (label != asked) REXLOG_INFO("f2: test step: page {} is {} now", asked, label);
      if (auto* w = overlay.settings_window(); !w || !w->ShowPage(label))
        REXLOG_WARN("f2: test step: no page {}", label);
    } else if (action.rfind("set ", 0) == 0) {
      const std::string rest = action.substr(4);
      const size_t space = rest.find(' ');
      if (space != std::string::npos) {
        const std::string name = rest.substr(0, space);
        const bool ok = rex::cvar::SetFlagByName(name, rest.substr(space + 1));
        if (auto* w = overlay.settings_window()) w->MarkDirty();
        REXLOG_INFO("f2: test step: {} = {} ({})", name, Get(name.c_str()), ok ? "set" : "refused");
      }
    } else if (action == "save") {
      if (auto* w = overlay.settings_window()) w->Save();
    } else if (action.rfind("console ", 0) == 0) {
      commands.Push(action.substr(8));  // as if typed on the CONSOLE page
    } else if (action.rfind("pick ", 0) == 0) {
      // [waw-decomp] 2026-12-07 menus batch: as a click in a list (f2_rows.h TestPick)
      const std::string rest = action.substr(5);
      const size_t space = rest.find(' ');
      if (space != std::string::npos) TestPick(rest.substr(0, space), rest.substr(space + 1));
    } else if (action.rfind("subtab ", 0) == 0) {
      // [waw-decomp] 2026-12-07 menus batch: a page's subtab (f2_rows.h TestSubTab)
      TestSubTab(action.substr(7));
    } else if (action == "shot") {  // [menus-native] 2026-11-25 as CONSOLE > Logs > Take a screenshot
      const std::string file = TakeScreenshot();
      REXLOG_INFO("f2: test step: screenshot {}", file.empty() ? std::string("not queued") : file);
    }
  }
}

// ------------------------------------------------------------------------------------------------- frame cost
// [f2-menus] 2026-11-11 02:10 What each frame costs, as Call of Duty 3's F2 > PERFORMANCE shows it (its
// game/perf_stats.h), for the ports that share this window: the frames the game handed to the emulated GPU (not the
// window's repaints, which the SDK makes on its own too) and what the GPU emulation did in each. One line on screen
// (f2_frame_cost), refreshed every second; one in the log every f2_frame_cost_log seconds, averaged over them, for
// test runs that compare settings by numbers.
// ------------------------------------------------------------------------------------------------- version
namespace version {
namespace {
std::atomic<const char*> g_manifest{nullptr};  // set once at start (SetManifest), read on the UI thread

// "tool_version" in the manifest, found as Call of Duty 3's diag::ToolVersion finds cod3_waw.json: next to an
// AppImage, then the program's folder and the one above it (and the one above that: a port's programs can sit in a
// folder of their own under <output>/<game>).
std::string FromManifest(const char* name) {
  std::vector<std::filesystem::path> dirs;
  if (const char* appimage = std::getenv("APPIMAGE"); appimage && *appimage)
    dirs.push_back(std::filesystem::path(appimage).parent_path());
  const auto exe_dir = rex::filesystem::GetExecutableFolder();
  dirs.push_back(exe_dir);
  dirs.push_back(exe_dir.parent_path());
  dirs.push_back(exe_dir.parent_path().parent_path());
  for (const auto& dir : dirs) {
    std::ifstream in(dir / name);
    if (!in) continue;
    const std::string json((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const size_t key = json.find("\"tool_version\"");
    if (key == std::string::npos) continue;
    const size_t colon = json.find(':', key);
    const size_t open = colon == std::string::npos ? colon : json.find('"', colon + 1);
    const size_t close = open == std::string::npos ? open : json.find('"', open + 1);
    if (close == std::string::npos || close - open > 32) continue;
    std::string v = json.substr(open + 1, close - open - 1);
    if (!v.empty()) return v;
  }
  return std::string();
}
}  // namespace

void SetManifest(const char* file_name) { g_manifest.store(file_name, std::memory_order_release); }

const std::string& Text() {
  static const std::string text = [] {
    const char* name = g_manifest.load(std::memory_order_acquire);
    const std::string v = name ? FromManifest(name) : std::string();
    return v.empty() ? std::string("build ") + __DATE__ : "v" + v;
  }();
  return text;
}

bool Offered() { return g_manifest.load(std::memory_order_acquire) != nullptr; }

namespace {

// The label as Call of Duty 3's (hud_overlay.cpp DrawVersionLabel): 13 px at 1080p, white at 105/255 with a soft
// shadow. Returns where the next corner line starts (`top` when hidden).
float DrawCorner(float top) {
  if (!Offered() || !REXCVAR_GET(f2_show_version)) return top;
  const ImGuiIO& io = ImGui::GetIO();
  const std::string& text = Text();
  ImFont* font = ImGui::GetFont();
  const float size = std::max(10.0f, 13.0f * io.DisplaySize.y / 1080.0f);
  const ImVec2 ext = font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.c_str());
  const float margin = std::floor(12.0f * std::max(1.0f, io.DisplaySize.y / 1080.0f));
  const ImVec2 pos(margin, std::floor(margin * 0.5f));
  ImDrawList* dl = ImGui::GetForegroundDrawList();
  dl->AddText(font, size, ImVec2(pos.x + 1, pos.y + 1), IM_COL32(0, 0, 0, 90), text.c_str());
  dl->AddText(font, size, pos, IM_COL32(255, 255, 255, 105), text.c_str());
  return std::floor(pos.y + ext.y + 2.0f);
}
}  // namespace
}  // namespace version

namespace frame_cost {
namespace {

struct Report {
  bool valid = false;
  double frames = 0, seconds = 0;
  float fps = 0, frame_ms = 0, draws = 0, resolves = 0, transfers = 0, gpu_waits = 0, gpu_wait_ms = 0;
  float gpu_thread_ms = -1;  // the GPU emulation's own thread, busy time a frame (-1: this SDK doesn't time it)
  float host_gpu_ms = -1;    // the graphics card's time a frame on its command buffers (-1: not measured)
};
[[maybe_unused]] Report g_report;
float g_corner_bottom = 0.0f;  // where the corner lines ended this frame (0 = none drawn), for a line under them

[[maybe_unused]] std::string Describe(const Report& r) {
  char text[320];
  int n = std::snprintf(text, sizeof(text),
                        "%.1f fps, %.2f ms a frame; draws %.0f, resolves %.1f, transfers %.1f, GPU waits %.1f (%.2f ms)",
                        r.fps, r.frame_ms, r.draws, r.resolves, r.transfers, r.gpu_waits, r.gpu_wait_ms);
  if (r.gpu_thread_ms >= 0 && n > 0 && n < static_cast<int>(sizeof(text)))
    n += std::snprintf(text + n, sizeof(text) - static_cast<size_t>(n), ", GPU thread %.2f ms", r.gpu_thread_ms);
  if (r.host_gpu_ms >= 0 && n > 0 && n < static_cast<int>(sizeof(text)))
    std::snprintf(text + n, sizeof(text) - static_cast<size_t>(n), ", graphics card %.2f ms", r.host_gpu_ms);
  return text;
}

#if F2_HAS_GPU_STATS
Report Between(const rex::graphics::stats::Snapshot& prev, const rex::graphics::stats::Snapshot& cur) {
  namespace gs = rex::graphics::stats;
  Report r;
  auto delta = [&](gs::Counter c) { return double(cur[c] - prev[c]); };
  r.frames = delta(gs::Counter::kFrames);
  r.seconds = double(cur.time_us - prev.time_us) / 1e6;
  if (r.frames < 1 || r.seconds <= 0) return r;
  auto per_frame = [&](gs::Counter c) { return float(delta(c) / r.frames); };
  r.valid = true;
  r.fps = float(r.frames / r.seconds);
  r.frame_ms = float(r.seconds * 1000.0 / r.frames);
  r.draws = per_frame(gs::Counter::kDraws);
  r.resolves = per_frame(gs::Counter::kResolves);
  r.transfers = per_frame(gs::Counter::kRenderTargetTransfers);
  r.gpu_waits = per_frame(gs::Counter::kGpuWaits);
  r.gpu_wait_ms = per_frame(gs::Counter::kGpuWaitMicros) / 1000.0f;
#if defined(REX_GRAPHICS_STATS_VERSION) && REX_GRAPHICS_STATS_VERSION >= 2
  r.gpu_thread_ms = per_frame(gs::Counter::kGpuThreadMicros) / 1000.0f;
#endif
#if defined(REX_GRAPHICS_STATS_VERSION) && REX_GRAPHICS_STATS_VERSION >= 4
  if (cur[gs::Counter::kHostGpuMicros] > 0) r.host_gpu_ms = per_frame(gs::Counter::kHostGpuMicros) / 1000.0f;
#endif
  return r;
}

// The lines in the top left corner (the games' own frame rate counter is top right).
void DrawCorner() {
  const ImGuiIO& io = ImGui::GetIO();
  const Report& r = g_report;
  char lines[3][160];
  int n = 0;
  if (!r.valid) {
    std::snprintf(lines[n++], sizeof(lines[0]), "frame cost: waiting for frames");
  } else {
    std::snprintf(lines[n++], sizeof(lines[0]), "%.0f fps  %.2f ms", r.fps, r.frame_ms);
    std::snprintf(lines[n++], sizeof(lines[0]), "draws %.0f  resolves %.1f  transfers %.1f", r.draws, r.resolves,
                  r.transfers);
    if (r.gpu_thread_ms >= 0)
      std::snprintf(lines[n++], sizeof(lines[0]), "GPU waits %.1f (%.2f ms)  GPU thread %.2f ms", r.gpu_waits,
                    r.gpu_wait_ms, r.gpu_thread_ms);
    else
      std::snprintf(lines[n++], sizeof(lines[0]), "GPU waits %.1f (%.2f ms)", r.gpu_waits, r.gpu_wait_ms);
  }
  const float margin = std::floor(12.0f * std::max(1.0f, io.DisplaySize.y / 1080.0f));
  ImDrawList* dl = ImGui::GetForegroundDrawList();
  float y = std::max(margin, g_corner_bottom);  // [menus-native] under the version label (version::DrawCorner)
  for (int i = 0; i < n; ++i) {
    const ImVec2 pos(margin, std::floor(y));
    dl->AddText(ImVec2(pos.x + 1.0f, pos.y + 1.0f), IM_COL32(0, 0, 0, 200), lines[i]);
    dl->AddText(pos, IM_COL32(230, 230, 230, 255), lines[i]);
    y += ImGui::CalcTextSize(lines[i]).y + 2.0f;
  }
  g_corner_bottom = y;
  accel::SetCornerTop(y);  // [f2-menus] 03:45 the randomizer's line goes under these
}
#endif  // F2_HAS_GPU_STATS

}  // namespace

void Tick() {
  // [menus-native] 2026-11-25 the version label is the corner's first line; the others start under it
  g_corner_bottom = version::DrawCorner(0.0f);
  accel::SetCornerTop(g_corner_bottom);
  const bool show = REXCVAR_GET(f2_frame_cost);
  const int every = REXCVAR_GET(f2_frame_cost_log);
#if F2_HAS_GPU_STATS
  namespace gs = rex::graphics::stats;
  using Clock = std::chrono::steady_clock;
  static gs::Snapshot shown_from, logged_from;
  static Clock::time_point shown_time{}, logged_time{};
  if (!show && every <= 0) {  // off: the next time it's turned on starts from a fresh second
    shown_time = logged_time = Clock::time_point{};
    g_report = Report{};
    return;
  }
  const auto now = Clock::now();
  const bool second = shown_time == Clock::time_point{} || now - shown_time >= std::chrono::seconds(1);
  const bool log =
      every > 0 && (logged_time == Clock::time_point{} || now - logged_time >= std::chrono::seconds(every));
  if (second || log) {
    const gs::Snapshot cur = gs::Read();
    if (second) {
      if (shown_time != Clock::time_point{}) g_report = Between(shown_from, cur);
      shown_from = cur;
      shown_time = now;
    }
    if (log) {
      if (logged_time != Clock::time_point{}) {
        const Report r = Between(logged_from, cur);
        if (r.valid) {
          char tail[64];
          std::snprintf(tail, sizeof(tail), " (over %.1f s, %.0f frames)", r.seconds, r.frames);
          REXLOG_INFO("f2: frame cost: {}{}", Describe(r), tail);
        } else {
          REXLOG_INFO("f2: frame cost: no frames in the last {} s", every);
        }
      }
      logged_from = cur;
      logged_time = now;
    }
  }
  if (show) DrawCorner();
#else
  static bool said = false;
  if ((show || every > 0) && !said) {
    said = true;
    REXLOG_INFO("f2: frame cost: this build's SDK doesn't count frames (no rex/graphics/gpu_stats.h)");
  }
#endif
}

}  // namespace frame_cost

// ------------------------------------------------------------------------------------------------- low-end PC
// [f2-menus] 2026-11-11 13:15 Call of Duty 3's PERFORMANCE > Low-end PC in every port (FEATURES.md section 6 item 2):
// one click for a low-end PC. [lowspec-1207] 2026-12-07 (owner: "our low PC spec is EXTREMELY out of date"): the
// target is now the project's low-end PC (the same line as Call of Duty 3's: a 6-core CPU, an RX 580-era GPU with
// Vulkan 1.1 or newer in the 8 GB VRAM class, 16 GB RAM), no longer the 2-4 core integrated-graphics machine of 2026-10. The game's own 2x MSAA is never used. The SDK settings that cost the most for the least
// difference on screen (as Call of Duty 3's preset), the render resolution back to the game's own 1280 x 720, and
// the game's own picture switches this game has (sun and model shadows, depth of field, glow, distortion, soft
// smoke) off. The game's speed, the frame rate limit and V-Sync stay; a setting already cheaper is kept.
namespace low_end {

std::vector<int> g_game_rows;  // the kGameOptions rows this game sends (SendGameOptions)

// Shader build threads: half the logical CPUs minus one, at least one, so shader bursts leave the game's own
// threads their cores.
int ShaderThreads() {
  const int hw = static_cast<int>(std::max(1u, std::thread::hardware_concurrency()));
  return std::max(1, hw / 2 - 1);
}

// The game's own rows the preset turns off, where this game has them.
const char* const kGameOff[] = {"f2_game_sun_shadows",   "f2_game_dof",        "f2_game_glow",     "f2_game_distortion",
                                "f2_game_model_shadows", "f2_game_soft_smoke", "f2_game_cod2_glow"};

bool GameHasRow(const char* setting) {
  for (const int i : g_game_rows)
    if (i >= 0 && i < kGameOptionCount && std::strcmp(kGameOptions[i].setting, setting) == 0) return true;
  return false;
}

// True when a change applies only after a restart.
bool Apply() {
  const std::string threads = std::to_string(ShaderThreads());
  struct Change {
    const char* cvar;
    std::string value;
  };
  const Change changes[] = {
      // Extra full-screen passes after the game's own picture. [lowspec-1207] 2026-12-07 2x texture filtering, as
      // Call of Duty 3's low-end preset: cheap on any current GPU, sharper than the game's own (an "Off" chosen by
      // hand stays, below).
      {"swap_post_effect", "none"},
      {"present_effect", "bilinear"},
      {"anisotropic_override", "2"},
      // Don't send geometry the game hasn't changed to the emulated GPU again every frame.
      {"clear_memory_page_state", "false"},
      {"vulkan_pipeline_creation_threads", threads},
      {"d3d12_pipeline_creation_threads", threads},
      {"async_shader_compilation", "true"},
      {"store_shaders", "true"},
      // Waits sleep instead of spinning: on 2-4 cores a spinning thread takes the GPU emulation's core.
      {"global_lock_spin_us", "-1"},
      {"gpu_idle_spin_count", "-1"},
      // The GPU emulation's speed-ups (on by default; VIDEO > GPU speed-ups can turn them off for a comparison).
      {"vulkan_reuse_draw_state", "true"},
      {"vulkan_skip_unchanged_fetch_constants", "true"},
      {"vulkan_sampler_cache", "true"},
      {"vulkan_reuse_texture_descriptors", "true"},
      {"vulkan_dynamic_constant_offsets", "true"},
      {"vulkan_resolve_into_textures", "true"},
      {"vulkan_texture_memo", "true"},
      {"readback_resolve_cpu_reads_only", "true"},
      {"readback_resolve_cpu_pages_only", "true"},
      {"readback_resolve_full_deferred", "true"},
      {"texture_replacement_async", "true"},
      {"xma_restart_without_reopen", "true"},
      // Checks and counters that only tests need.
      {"vulkan_reuse_draw_state_verify", "false"},
      {"vulkan_texture_memo_verify", "false"},
      {"vulkan_log_state_reuse", "false"},
      {"f2_frame_cost", "false"},
      {"f2_frame_cost_log", "0"},
      // [lowspec-1207] 2026-12-07 never the game's own 2x MSAA (owner: "Nothing should be using the game's MSAA for
      // 2x's"); the 3D scene at the screen's size, not the console's stretched one.
      {"game_draw_msaa", "false"},
  };
  bool restart = false;
  for (const Change& ch : changes) {
    if (!Has(ch.cvar)) continue;
    const std::string before = Get(ch.cvar);
    if (before == ch.value) continue;
    const std::string name = ch.cvar;
    if (name == "anisotropic_override" && before == "0") continue;
    if (name.size() > 26 && name.compare(name.size() - 26, 26, "_pipeline_creation_threads") == 0 &&
        !before.empty() && before != "-1" && std::atoi(before.c_str()) < std::atoi(ch.value.c_str()))
      continue;
    rex::cvar::SetFlagByName(ch.cvar, ch.value);
    if (name.compare(0, 3, "f2_") != 0) restart = true;  // the SDK's: most apply after a restart
  }
  // The game's own 1280 x 720 (render scale 1); "original" (the console's own) stays.
  if (Has("f2_render_resolution") && Has("resolution_scale") && GetInt("resolution_scale", 1) > 1 &&
      Get("f2_render_resolution") != "original") {
    rex::cvar::SetFlagByName("f2_render_resolution", "720p");
    restart = true;
  }
  for (const char* row : kGameOff)
    if (Has(row) && GameHasRow(row) && Get(row) != "0") rex::cvar::SetFlagByName(row, "0");
  REXLOG_INFO("f2: low-end PC settings applied from the settings window");
  return restart;
}

// [acct2-main] 2026-11-28 on VIDEO's reset line, as Call of Duty 3's (was PERFORMANCE's "Low-end PC" section): it
// changes rows on every VIDEO subtab.
void DrawButton(PageContext& c) {
  if (ImGui::SmallButton("Low-end PC settings...")) ImGui::OpenPopup("Low-end PC settings##lowend");
  if (ImGui::IsItemHovered())
    ImGui::SetTooltip("Turns down what costs most on a slow PC, with the list shown first. If something in the world\n"
                      "then stops updating, turn on Video > Renderer > \"Re-send all memory the game wrote\".");
  if (ImGui::BeginPopupModal("Low-end PC settings##lowend", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
    ImGui::TextUnformatted("For a low-end PC (6-core CPU, RX 580-era GPU with Vulkan 1.1+, 16 GB RAM):");
    ImGui::BulletText("Render resolution: the game's own 1280 x 720 (the console's own size stays if chosen); "
                      "never the game's 2x MSAA");
    ImGui::BulletText("No FXAA, plain bilinear scaling, 2x texture filtering");
    ImGui::BulletText("Geometry the game hasn't changed isn't sent to the GPU again every frame");
    ImGui::BulletText("%d shader build thread(s), shaders kept on disk", ShaderThreads());
    ImGui::BulletText("The game's shadows, depth of field, glow and distortion off (those it has)");
    ImGui::BulletText("Waiting threads sleep instead of spinning, so the GPU emulation keeps its core");
    ImGui::BulletText("Every GPU speed-up on; test checks off; the frame cost line off");
    ImGui::TextDisabled("The game's speed, the frame rate limit and V-Sync don't change.");
    if (ImGui::Button("Apply")) {
      c.restart |= Apply();
      c.dirty = true;
      ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
  }
}

}  // namespace low_end

// [acct2-main] 2026-11-28 VIDEO's reset line (Call of Duty 3's place for it)
void DrawLowEndButton(PageContext& c) { low_end::DrawButton(c); }

// [acct2-main] 2026-11-28 VIDEO > Frame rate, under the frame rate limit and counter (was PERFORMANCE)
void DrawFrameCostRows(PageContext& c) {
  Section("Frame cost");
  c.dirty |= Check("Show what each frame costs", "f2_frame_cost", Applies::kAtOnce, &c.restart);
#if F2_HAS_GPU_STATS
  Help("In the top left corner: the frame rate and the time a frame takes, then what the Xbox 360 GPU emulation did "
       "in each frame (draws, pictures copied out of its video memory, pictures moved between render targets) and "
       "how often it stopped to wait for your graphics card. For finding what a setting costs on this PC: change "
       "it and watch the numbers.");
#else
  Help("This build can't count the game's frames, so nothing is shown.");
#endif
}

// ------------------------------------------------------------------------------------------------- mouse acceleration
// [f2-menus] 2026-11-11 03:45 (owner 03:05: "This will be needed within cod3 as well. Same goes for raw accel"): the
// acceleration, the sensitivity randomizer and the sensitivity scales are in f2_accel.{h,cpp} now, with no code of
// this window in them, so Call of Duty 3 builds the same file. Here only their rows, drawn with this window's rows.
namespace accel {
void DrawRows(PageContext& c) {
  static const Widgets widgets = {
      [](const char* title) { Section(title); },
      [](const char* label, const char* name, bool* restart) { return Check(label, name, Applies::kAtOnce, restart); },
      [](const char* label, const char* name, const char* const* values, const char* const* names, int count,
         bool* restart) { return Choice(label, name, values, names, count, Applies::kAtOnce, restart); },
      [](const char* label, const char* name, int min, int max, const char* format, bool* restart) {
        return SliderInt(label, name, min, max, format, Applies::kAtOnce, restart);
      },
      [](const char* label, const char* name, double min, double max, const char* format, bool* restart) {
        return SliderDouble(label, name, min, max, format, Applies::kAtOnce, restart);
      },
      [](const char* text) { Help(text); },
  };
  c.dirty |= DrawRows(widgets, &c.restart);
}
}  // namespace accel

// ------------------------------------------------------------------------------------------------- game options
const GameOption kGameOptions[] = {
    {"f2_game_show_crosshair", "cg_drawCrosshair", "The game's crosshair",
     "The game's own hip-fire crosshair on or off (its Options have the same switch).", Place::kOnScreen},
    {"f2_game_enemy_crosshair", "cg_crosshairEnemyColor", "Red crosshair over an enemy",
     "Whether the crosshair turns red over an enemy. The custom crosshair follows it too, since it takes the game's "
     "color.", Place::kOnScreen},
    {"f2_game_subtitles", "cg_subtitles", "Subtitles", "Spoken lines as text.", Place::kOnScreen},
    {"f2_game_blood", "cg_blood", "Blood", "Blood effects on or off.", Place::kView},
    {"f2_game_aim_autoaim", "aim_autoaim_enabled", "Aim assist: snap to a target",
     "Raising the sights near an enemy pulls the aim onto him (controller aim).", Place::kAim},
    {"f2_game_aim_lockon", "aim_lockon_enabled", "Aim assist: follow a target",
     "The aim follows an enemy who moves while he is under the crosshair (controller aim).", Place::kAim},
    {"f2_game_aim_slowdown", "aim_slowdown_enabled", "Aim assist: slow down over a target",
     "The turn slows while the crosshair is over an enemy (controller aim).", Place::kAim},
    {"f2_game_friendly_names", "cg_drawFriendlyNames", "Names over friendly soldiers", "Your squad's names.", Place::kOnScreen},
    {"f2_game_crosshair_names", "cg_drawCrosshairNames", "Name under the crosshair",
     "The name of the soldier you are looking at.", Place::kOnScreen},
    {"f2_game_draw_gun", "cg_drawGun", "Your weapon in view", "Your own weapon and hands drawn, or not.", Place::kWeapon},
    {"f2_game_draw_hud", "cg_drawHUD", "The HUD", "The compass, ammunition, stance and the rest of the HUD.", Place::kOnScreen},
    // [f2-menus] 2026-11-10 20:30: 11, 12 the controller; 13 to 16 hints and small effects; 17 to 21 the picture (IW3)
    {"f2_game_invert_pitch", "input_invertPitch", "Invert look up / down (controller)",
     "Pushing the right stick up looks down (the game's own Options have the same switch).", Place::kController},
    {"f2_game_rumble", "gpad_rumble", "Controller rumble", "The controller shakes when you fire or are hit.", Place::kController},
    {"f2_game_brass", "cg_brass", "Shell casings", "Spent casings thrown out of weapons.", Place::kQuality},
    {"f2_game_breath_hint", "cg_drawBreathHint", "Hold-breath hint",
     "The line that tells you which button steadies a scope.", Place::kOnScreen},
    {"f2_game_mantle_hint", "cg_drawMantleHint", "Climb hint",
     "The line that tells you which button climbs over what is in front of you.", Place::kOnScreen},
    {"f2_game_turret_crosshair", "cg_drawTurretCrosshair", "Crosshair on a mounted gun",
     "The crosshair shown while you are on a mounted machine gun.", Place::kOnScreen},
    {"f2_game_sun_shadows", "sm_sunEnable", "Sun shadows", "Shadows the sun casts from soldiers and objects.", Place::kQuality},
    {"f2_game_dof", "r_dof_enable", "Depth of field",
     "The blur of what is out of focus, as when aiming down sights.", Place::kQuality},
    {"f2_game_glow", "r_glow_allowed", "Glow", "The glow around bright parts of the picture.", Place::kQuality},
    {"f2_game_specular", "r_specular", "Specular highlights", "Shine on metal, wet ground and the like.", Place::kQuality},
    {"f2_game_distortion", "r_distortion", "Heat and water distortion",
     "The ripple of hot air, explosions and water in front of the picture.", Place::kQuality},
    // [f2-menus] 2026-11-10 21:00: 22 the game's own mouse look
    {"f2_game_mouse_filter", "m_filter", "Smooth mouse (the game's own mouse look)",
     "Each turn is the average of the last two reads of the mouse: smoother, and a little later. It counts while "
     "\"Aim with the game's own mouse look\" is on.", Place::kMouse},
    // [f2-menus] 2026-11-11 07:35: 23 to 26 Call of Duty 2's picture switches (its PC copy's Graphics menu has
    // shadows and soft smoke; glow and marks are its other dvars of the kind)
    {"f2_game_model_shadows", "sc_enable", "Model shadows",
     "The soft shadows soldiers and objects cast on the ground under them.", Place::kQuality},
    {"f2_game_soft_smoke", "r_zfeather", "Soft smoke",
     "Smoke and dust fade where they meet walls and the ground, instead of ending in a hard line.", Place::kQuality},
    {"f2_game_cod2_glow", "r_glow", "Glow", "The glow around bright parts of the picture.", Place::kQuality},
    {"f2_game_marks", "cg_marks", "Bullet holes and scorch marks",
     "The marks shots and explosions leave on walls and the ground.", Place::kQuality},
};
const int kGameOptionCount = int(sizeof(kGameOptions) / sizeof(kGameOptions[0]));

// [acct2-main] 2026-11-28 The rows of `indices` whose place is `place` (each row knows its place, kGameOptions).
void DrawGameRowsAt(PageContext& c, const int* indices, int count, Place place) {
  static const char* const kValues[] = {"", "1", "0"};
  static const char* const kNames[] = {"The game's own setting", "On", "Off"};
  for (int i = 0; i < count; ++i) {
    if (indices[i] < 0 || indices[i] >= kGameOptionCount) continue;
    const GameOption& o = kGameOptions[indices[i]];
    if (o.place != place || !Has(o.setting)) continue;
    c.dirty |= Choice(o.label, o.setting, kValues, kNames, 3, Applies::kAtOnce, &c.restart);
    Help(o.help);
  }
}

bool AnyGameRowAt(const int* indices, int count, Place place) {
  for (int i = 0; i < count; ++i)
    if (indices[i] >= 0 && indices[i] < kGameOptionCount && kGameOptions[indices[i]].place == place &&
        Has(kGameOptions[indices[i]].setting))
      return true;
  return false;
}

bool ResetGameRowsAt(const int* indices, int count, Place place) {
  bool restart = false;
  for (int i = 0; i < count; ++i)
    if (indices[i] >= 0 && indices[i] < kGameOptionCount && kGameOptions[indices[i]].place == place &&
        Has(kGameOptions[indices[i]].setting))
      restart |= ResetSettings({kGameOptions[indices[i]].setting});
  return restart;
}

void DrawGameOptionRows(PageContext& c, const int* indices, int count, int first, int last) {
  static const char* const kValues[] = {"", "1", "0"};
  static const char* const kNames[] = {"The game's own setting", "On", "Off"};
  for (int i = 0; i < count; ++i) {
    if (indices[i] < 0 || indices[i] >= kGameOptionCount) continue;
    if (indices[i] < first || indices[i] > last) continue;  // [f2-menus] a page draws its rows in groups
    const GameOption& o = kGameOptions[indices[i]];
    if (!Has(o.setting)) continue;
    c.dirty |= Choice(o.label, o.setting, kValues, kNames, 3, Applies::kAtOnce, &c.restart);
    Help(o.help);
  }
}

// [f2-menus] 2026-11-11 00:15 A row given back before the game has registered its dvar: "reset" then leaves the value
// the row's "set" made (run mp2224: Call of Duty 2 registers cg_drawBreathHint and the like when a level starts;
// at its menu they read "0" after the row was forced and given back), and the game takes that value over when it
// registers the dvar. A port that knows whether a level runs says so (SetLevelRuns); a dvar given back while none
// runs is reset once more two seconds into the next level, then forgotten, so the game's own Options aren't fought.
namespace {
bool g_level_known = false;
bool g_level_runs = false;
std::vector<std::string> g_reset_again;
}  // namespace

void ResetAgainAtLevelStart(const char* dvar) {
  if (!g_level_known || g_level_runs) return;
  if (std::find(g_reset_again.begin(), g_reset_again.end(), dvar) == g_reset_again.end())
    g_reset_again.emplace_back(dvar);
}

namespace {
// The row is forced again: its value is sent every few seconds, so no reset is owed any more.
void ForgetResetAgain(const char* dvar) {
  g_reset_again.erase(std::remove(g_reset_again.begin(), g_reset_again.end(), dvar), g_reset_again.end());
}
}  // namespace

void SetLevelRuns(bool runs, const std::function<void(std::string)>& push) {
  static std::chrono::steady_clock::time_point since{};
  const auto time = std::chrono::steady_clock::now();
  if (!g_level_known || runs != g_level_runs) {
    g_level_known = true;
    g_level_runs = runs;
    since = time;
  }
  if (!runs || g_reset_again.empty() || time - since < std::chrono::seconds(2)) return;
  for (const std::string& dvar : g_reset_again) {
    push("reset " + dvar);
    REXLOG_INFO("f2: {} -> the game's own (reset again: a level started)", dvar);
  }
  g_reset_again.clear();
}

void SendGameOptions(const int* indices, int count, const std::function<void(std::string)>& push) {
  low_end::g_game_rows.assign(indices, indices + count);  // [f2-menus] 2026-11-11 13:15 for Low-end PC
  static std::string sent[sizeof(kGameOptions) / sizeof(kGameOptions[0])];
  // A forced choice is sent again every few seconds: the game puts its own value back when it loads the player's
  // profile or a level (run go1: Call of Duty 4's cg_subtitles set before the level was 1 again in it).
  static std::chrono::steady_clock::time_point last_resend{};
  const auto time = std::chrono::steady_clock::now();
  const bool resend = time - last_resend > std::chrono::seconds(3);
  if (resend) last_resend = time;
  for (int i = 0; i < count; ++i) {
    if (indices[i] < 0 || indices[i] >= kGameOptionCount) continue;
    const GameOption& o = kGameOptions[indices[i]];
    std::string now = Get(o.setting);
    if (now != "1" && now != "0") now.clear();
    const bool changed = now != sent[indices[i]];
    if (!changed && !(resend && !now.empty())) continue;
    sent[indices[i]] = now;
    push(now.empty() ? std::string("reset ") + o.dvar : std::string("set ") + o.dvar + " " + now);
    if (changed && now.empty()) ResetAgainAtLevelStart(o.dvar);  // [f2-menus] 00:15
    if (changed && !now.empty()) ForgetResetAgain(o.dvar);
    if (changed) REXLOG_INFO("f2: game option {} -> {}", o.dvar, now.empty() ? "the game's own (reset)" : now.c_str());
  }
}

// The game's own numbers: the weapon's place on screen and the game crosshair's opacity. Each group has a switch
// ("use my own") and follows it: on, the dvars are set on a change and again every 3 seconds (a level's start puts
// the game's own back); switched off, they are reset once.
const char* const kGameNumberSettings[6] = {"f2_gun_own", "f2_gun_x", "f2_gun_y", "f2_gun_z", "f2_crosshair_alpha_own",
                                            "f2_crosshair_alpha"};

// [f2-menus] 2026-11-10 21:00 the game's own look numbers: the right stick's speed, and (mouse) the sensitivity of
// the game's own mouse look. A switch each, as the rows below.
const char* const kGameInputSettings[4] = {"f2_stick_sens_own", "f2_stick_sens", "f2_mouse_sens_own", "f2_mouse_sens"};

// [acct2-main] 2026-11-28 split by where they go: the stick on CONTROLS > Controller, the mouse on CONTROLS > Mouse.
void DrawGameStickRows(PageContext& c) {
  if (!Has("f2_stick_sens_own")) return;
  c.dirty |= Check("Use my own stick look speed", "f2_stick_sens_own", Applies::kAtOnce, &c.restart);
  if (GetBool("f2_stick_sens_own"))
    c.dirty |= SliderDouble("Stick look speed", "f2_stick_sens", 0.2, 5.0, "%.2f", Applies::kAtOnce, &c.restart);
  Help("How fast the right stick turns the view, as a multiple of the game's own (1). Off: the game's own.");
}

void DrawGameMouseRows(PageContext& c) {
  if (!Has("f2_mouse_sens_own")) return;
  c.dirty |= Check("Use my own mouse sensitivity in the game's mouse look", "f2_mouse_sens_own", Applies::kAtOnce,
                   &c.restart);
  if (GetBool("f2_mouse_sens_own"))
    c.dirty |= SliderDouble("Mouse sensitivity (game)", "f2_mouse_sens", 0.5, 30.0, "%.1f", Applies::kAtOnce,
                            &c.restart);
  Help("The game's own mouse sensitivity (5 unless its Options changed it), for its own mouse look. Off: the game's "
       "own.");  // [acct2-main] 2026-11-28 shown with Mouse aim on the game's own mouse look only
}

// [f2-menus] 2026-11-10 22:30 the game's own gamma and (brightness) brightness. A switch each, as the rows above.
const char* const kGamePictureSettings[4] = {"f2_gamma_own", "f2_gamma", "f2_brightness_own", "f2_brightness"};

void DrawGamePictureRows(PageContext& c, bool brightness) {
  if (!Has("f2_gamma_own")) return;
  c.dirty |= Check("Use my own gamma", "f2_gamma_own", Applies::kAtOnce, &c.restart);
  if (GetBool("f2_gamma_own"))
    c.dirty |= SliderDouble("Gamma", "f2_gamma", 0.5, 3.0, "%.2f", Applies::kAtOnce, &c.restart);
  Help("The game's own gamma: larger lifts the dark parts of the picture, smaller darkens them. Off: the game's own "
       "(1; 1.25 in Call of Duty 2).");
  if (!brightness) return;
  c.dirty |= Check("Use my own brightness", "f2_brightness_own", Applies::kAtOnce, &c.restart);
  if (GetBool("f2_brightness_own"))
    c.dirty |= SliderDouble("Brightness", "f2_brightness", -0.5, 0.5, "%.2f", Applies::kAtOnce, &c.restart);
  Help("Added to the whole picture by the game: above 0 brighter, below 0 darker. Small steps go a long way (0.3 "
       "more than doubles a dim scene's brightness). Off: the game's own (0).");
}

// [f2-menus] 2026-11-11 07:35 Call of Duty 2's dynamic lights (its PC copy's Graphics menu, r_dlightLimit).
const char* const kGameLightSettings[2] = {"f2_dlights_own", "f2_dlights"};

void DrawGameLightRows(PageContext& c) {
  if (!Has("f2_dlights_own")) return;
  c.dirty |= Check("Use my own number of dynamic lights", "f2_dlights_own", Applies::kAtOnce, &c.restart);
  if (GetBool("f2_dlights_own"))
    c.dirty |= SliderDouble("Dynamic lights", "f2_dlights", 0.0, 4.0, "%.0f", Applies::kAtOnce, &c.restart);
  Help("The most moving lights (muzzle flashes, explosions, fires) that light the world at once. Fewer costs less. "
       "Off: the game's own (4).");
}

// [f2-menus] 2026-11-11 07:52 Call of Duty 2's campaign: the PC copy's "Number of corpses" (ai_corpseCount).
const char* const kGameCorpseSettings[2] = {"f2_corpses_own", "f2_corpses"};

void DrawGameCorpseRows(PageContext& c) {
  if (!Has("f2_corpses_own")) return;
  c.dirty |= Check("Use my own number of bodies", "f2_corpses_own", Applies::kAtOnce, &c.restart);
  if (GetBool("f2_corpses_own"))
    c.dirty |= SliderDouble("Bodies left lying", "f2_corpses", 0.0, 64.0, "%.0f", Applies::kAtOnce, &c.restart);
  Help("The most fallen soldiers left lying at once; above it the oldest ones go. Fewer costs less in big fights. "
       "Off: the game's own (5).");
}

// [acct2-main] 2026-11-28 split by where they go: the weapon on GAME > Weapon, the crosshair's opacity on INTERFACE >
// On screen with the game's other crosshair rows.
void DrawGameWeaponRows(PageContext& c) {
  if (!Has("f2_gun_own")) return;
  c.dirty |= Check("Use my own weapon position", "f2_gun_own", Applies::kAtOnce, &c.restart);
  if (GetBool("f2_gun_own")) {
    c.dirty |= SliderDouble("Weapon forward / back", "f2_gun_x", -10.0, 10.0, "%.1f", Applies::kAtOnce, &c.restart);
    c.dirty |= SliderDouble("Weapon left / right", "f2_gun_y", -10.0, 10.0, "%.1f", Applies::kAtOnce, &c.restart);
    c.dirty |= SliderDouble("Weapon up / down", "f2_gun_z", -10.0, 10.0, "%.1f", Applies::kAtOnce, &c.restart);
  }
  Help("Where your weapon sits on screen, in the game's own units from its own place (0 0 0): + is forward, left "
       "and up. Off: the game's own.");
}

void DrawGameCrosshairOpacityRows(PageContext& c) {
  if (!Has("f2_crosshair_alpha_own")) return;
  c.dirty |= Check("Use my own crosshair opacity", "f2_crosshair_alpha_own", Applies::kAtOnce, &c.restart);
  if (GetBool("f2_crosshair_alpha_own"))
    c.dirty |= SliderDouble("Crosshair opacity", "f2_crosshair_alpha", 0.0, 1.0, "%.2f", Applies::kAtOnce, &c.restart);
  Help("How solid the game's own hip-fire crosshair is (1 = solid, 0 = invisible). Off: the game's own.");
}

void SendGameNumbers(const std::function<void(std::string)>& push) {
  struct Number {
    const char* own;      // the group's switch
    const char* setting;  // ours
    const char* dvar;     // the game's
    bool sent_own = false;
    double sent = 0.0;
  };
  static Number numbers[] = {
      // [menus-native] 2026-12-07 portcheat: cg_gun_x/y/z and cg_crosshairAlpha are cheat
      // protected in every port's program (CHEAT, 0x80): not sent, as Call of Duty 3's F2 sets no cheat dvar.
      {"f2_stick_sens_own", "f2_stick_sens", "input_viewSensitivity"},  // [f2-menus] 2026-11-10 21:00
      {"f2_mouse_sens_own", "f2_mouse_sens", "sensitivity"},
      {"f2_gamma_own", "f2_gamma", "r_gamma"},  // [f2-menus] 2026-11-10 22:30
      {"f2_dlights_own", "f2_dlights", "r_dlightLimit"},  // [f2-menus] 2026-11-11 07:35 Call of Duty 2
      {"f2_corpses_own", "f2_corpses", "ai_corpseCount"},  // [f2-menus] 2026-11-11 07:52 Call of Duty 2's campaign
      // [menus-native] 2026-12-07 portcheat: r_brightness (CHEAT in Call of Duty 4 and
      // World at War; Call of Duty 2 has none): not sent.
  };
  static std::chrono::steady_clock::time_point last_resend{};
  const auto time = std::chrono::steady_clock::now();
  const bool resend = time - last_resend > std::chrono::seconds(3);
  if (resend) last_resend = time;
  for (Number& n : numbers) {
    const bool own = GetBool(n.own);
    const double value = GetDouble(n.setting);
    if (!own) {
      if (n.sent_own) {
        n.sent_own = false;
        push(std::string("reset ") + n.dvar);
        REXLOG_INFO("f2: game number {} -> the game's own (reset)", n.dvar);
        ResetAgainAtLevelStart(n.dvar);  // [f2-menus] 00:15
      }
      continue;
    }
    const bool changed = !n.sent_own || value != n.sent;
    if (!changed && !resend) continue;
    if (!n.sent_own) ForgetResetAgain(n.dvar);  // [f2-menus] 00:15
    n.sent_own = true;
    n.sent = value;
    char text[64];
    std::snprintf(text, sizeof(text), "set %s %g", n.dvar, value);
    push(text);
    if (changed) REXLOG_INFO("f2: game number {} -> {:.3f}", n.dvar, value);
  }
}

// ------------------------------------------------------------------------------------------------- crosshair
// [acct2-ocr] 2026-11-14 (owner 15:22, 15:24) The custom crosshair is the shared CS2 one now (f2/f2_crosshair_cs2.h):
// every CS2 option, the game's own spread for the dynamic styles, each pixel as CS2's shader shades it. The hooks,
// the capture of the game's own side pieces and the spread are f2-menus' as before. Only player 1's view is drawn
// yet: the hooks give view 0 (the whole picture's middle); the split-screen players come with each game's view and
// local client in the hook, and the page shows one player until then.
namespace crosshair {

namespace {

// What the game's hook said last: when (0 = never) and in which color.
std::atomic<int64_t> g_asked_ns{0};
std::atomic<float> g_asked_color[4] = {1.0f, 1.0f, 1.0f, 1.0f};
std::atomic<float> g_asked_spread{0.0f};  // the game's 640 x 480 HUD units

// The capture of the game's own side pieces (the game's thread).
thread_local bool t_capturing = false;
thread_local bool t_hiding = false;  // [acct2-ocr] 2026-11-14 false: Both, the game's pieces stay drawn
thread_local int t_rects = 0;
thread_local float t_x[4] = {};
thread_local float t_width[4] = {};

float ReadGuestFloat(const uint8_t* base, uint32_t address) {
  uint32_t bits;
  std::memcpy(&bits, base + address, sizeof(bits));
  bits = __builtin_bswap32(bits);
  float value;
  std::memcpy(&value, &bits, sizeof(value));
  return value;
}
// The game calls its crosshair drawing once a frame; past this long without a call the crosshair is gone (a menu,
// a cutscene, the sights raised).
constexpr int64_t kShownNs = 150'000'000;

// [acct2-ocr] 2026-11-14 the special crosshairs this port's hooks tell apart (OfferSpecial, 1 << xhair::kSpecial*).
std::atomic<uint32_t> g_special_kinds{0};

int64_t NowNs() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

// The shared crosshair on this window's settings, once (the UI thread): the four players' text settings, player 1's
// old f2_crosshair_* names both ways, and what the hooks give (the spread; one view).
void BindOnce() {
  static bool bound = false;
  if (bound) return;
  bound = true;
  xhair::Bind(
      {"f2_crosshair_p1", "f2_crosshair_p2", "f2_crosshair_p3", "f2_crosshair_p4"},
      [] {
        xhair::Legacy l;
        l.enabled = REXCVAR_GET(f2_crosshair);
        l.shape = REXCVAR_GET(f2_crosshair_style);
        l.size = REXCVAR_GET(f2_crosshair_size);
        l.thickness = REXCVAR_GET(f2_crosshair_thickness);
        l.gap = REXCVAR_GET(f2_crosshair_gap);
        l.outline = REXCVAR_GET(f2_crosshair_outline);
        l.outline_thickness = REXCVAR_GET(f2_crosshair_outline_thickness);
        l.dot = REXCVAR_GET(f2_crosshair_dot);
        l.constant_color = REXCVAR_GET(f2_crosshair_constant_color);
        l.color = REXCVAR_GET(f2_crosshair_color);
        l.own_colors = REXCVAR_GET(f2_crosshair_own_colors);
        l.colors[xhair::kCaseNormal] = REXCVAR_GET(f2_crosshair_color_normal);
        l.colors[xhair::kCaseEnemy] = REXCVAR_GET(f2_crosshair_color_enemy);
        l.colors[xhair::kCaseFriendly] = REXCVAR_GET(f2_crosshair_color_friendly);
        l.dynamic = REXCVAR_GET(f2_crosshair_dynamic);
        l.dynamic_scale = REXCVAR_GET(f2_crosshair_dynamic_scale);
        l.split_distance = REXCVAR_GET(f2_crosshair_split_distance);
        l.split_ratio = REXCVAR_GET(f2_crosshair_split_ratio);
        l.split_alpha_inner = REXCVAR_GET(f2_crosshair_split_alpha_inner);
        l.split_alpha_outer = REXCVAR_GET(f2_crosshair_split_alpha_outer);
        return l;
      },
      [](const xhair::Legacy& l) {
        REXCVAR_SET(f2_crosshair, l.enabled);
        REXCVAR_SET(f2_crosshair_style, std::clamp(l.shape, 0, 4));
        REXCVAR_SET(f2_crosshair_size, l.size);
        REXCVAR_SET(f2_crosshair_thickness, l.thickness);
        REXCVAR_SET(f2_crosshair_gap, l.gap);
        REXCVAR_SET(f2_crosshair_outline, l.outline);
        REXCVAR_SET(f2_crosshair_outline_thickness, l.outline_thickness);
        REXCVAR_SET(f2_crosshair_dot, l.dot);
        REXCVAR_SET(f2_crosshair_constant_color, l.constant_color);
        REXCVAR_SET(f2_crosshair_color, l.color);
        REXCVAR_SET(f2_crosshair_own_colors, l.own_colors);
        REXCVAR_SET(f2_crosshair_color_normal, l.colors[xhair::kCaseNormal]);
        REXCVAR_SET(f2_crosshair_color_enemy, l.colors[xhair::kCaseEnemy]);
        REXCVAR_SET(f2_crosshair_color_friendly, l.colors[xhair::kCaseFriendly]);
        REXCVAR_SET(f2_crosshair_dynamic, std::clamp(l.dynamic, 0, 2));
        REXCVAR_SET(f2_crosshair_dynamic_scale, l.dynamic_scale);
        REXCVAR_SET(f2_crosshair_split_distance, l.split_distance);
        REXCVAR_SET(f2_crosshair_split_ratio, l.split_ratio);
        REXCVAR_SET(f2_crosshair_split_alpha_inner, l.split_alpha_inner);
        REXCVAR_SET(f2_crosshair_split_alpha_outer, l.split_alpha_outer);
      });
  xhair::Caps caps;
  caps.players = 1;     // the hooks give view 0 only, so far
  caps.spread = true;   // measured from the game's own side pieces (CaptureEnd)
  caps.special = g_special_kinds.load(std::memory_order_relaxed);  // [acct2-ocr] 2026-11-14
  xhair::SetCaps(caps);
}

// [acct2-ocr] 2026-11-14 A port that says its special crosshairs after the page was first drawn: its rows appear then.
void SyncSpecialKinds() {
  const uint32_t kinds = g_special_kinds.load(std::memory_order_relaxed);
  if (xhair::GetCaps().special == kinds) return;
  xhair::Caps caps = xhair::GetCaps();
  caps.special = kinds;
  xhair::SetCaps(caps);
}

uint32_t ReadGuestU32(const uint8_t* base, uint32_t address) {
  uint32_t v;
  std::memcpy(&v, base + address, sizeof(v));
  return __builtin_bswap32(v);
}

// A weapon pointer that can be read: in the game's data or its heap, never a small number or the top of memory.
bool PlausibleGuest(uint32_t address) { return address >= 0x10000000u && address < 0xF0000000u; }

}  // namespace

bool Enabled() { return xhair::Enabled(0); }

void Notify(int view, const float rgba[4], float spread) {
  if (view != 0) return;
  for (int i = 0; i < 4; ++i) g_asked_color[i].store(rgba[i], std::memory_order_relaxed);
  g_asked_spread.store(std::isfinite(spread) ? std::clamp(spread, 0.0f, 240.0f) : 0.0f, std::memory_order_relaxed);
  g_asked_ns.store(NowNs(), std::memory_order_relaxed);
}

void CaptureBegin(bool keep_game) {
  t_capturing = true;
  t_hiding = !keep_game;
  t_rects = 0;
}

bool Capturing() { return t_capturing; }

bool Hiding() { return t_capturing && t_hiding; }

// [acct2-ocr] 2026-11-14 the special crosshairs (f2_common.h).
void OfferSpecial(uint32_t kinds) { g_special_kinds.store(kinds, std::memory_order_relaxed); }

xhair::Plan PlanFor(int kind) { return xhair::PlanFor(0, kind); }

void NotifyPlain() {
  static constexpr float kWhite[4] = {1.0f, 1.0f, 1.0f, 1.0f};
  Notify(0, kWhite, 0.0f);
}

bool OwnCross(const uint8_t* base, const WeaponTable& t, uint32_t def) {
  if (!PlausibleGuest(def)) return false;
  const uint32_t center = ReadGuestU32(base, def + t.center), side = ReadGuestU32(base, def + t.side);
  if (center == 0 && side == 0) return false;  // no pictures: the game draws nothing there, nor does the port
  // The pair most of the level's weapons share, from its weapon table: again every 2 seconds, and at once when the
  // table's size or its first weapon changes (a new level).
  struct Common {
    bool scanned = false, known = false;
    uint32_t last = 0, first = 0, center = 0, side = 0;
    int weapons = 0, shared = 0;
    int64_t at = 0;
  };
  thread_local Common c;
  constexpr uint32_t kMaxWeapons = 1024;
  const uint32_t last = ReadGuestU32(base, t.last_index);
  const bool sane = last >= 1 && last < kMaxWeapons;
  const uint32_t first = sane ? ReadGuestU32(base, t.defs + 4) : 0;
  const int64_t now = NowNs();
  if (!c.scanned || last != c.last || first != c.first || now - c.at > 2'000'000'000) {
    const int was_weapons = c.weapons, was_shared = c.shared;
    c = Common{};
    c.scanned = true;
    c.last = last;
    c.first = first;
    c.at = now;
    if (sane) {
      std::vector<std::pair<uint64_t, int>> pairs;  // (center << 32 | side, how many weapons), in table order
      for (uint32_t i = 1; i <= last; ++i) {
        const uint32_t d = ReadGuestU32(base, t.defs + 4 * i);
        if (!PlausibleGuest(d)) continue;
        const uint64_t key = (uint64_t(ReadGuestU32(base, d + t.center)) << 32) | ReadGuestU32(base, d + t.side);
        if (key == 0) continue;
        ++c.weapons;
        auto it = std::find_if(pairs.begin(), pairs.end(), [&](const auto& p) { return p.first == key; });
        if (it == pairs.end())
          pairs.emplace_back(key, 1);
        else
          ++it->second;
      }
      for (const auto& p : pairs)
        if (p.second > c.shared) {  // the first of the most shared, on a tie
          c.shared = p.second;
          c.center = uint32_t(p.first >> 32);
          c.side = uint32_t(p.first);
        }
      c.known = c.shared > 0;
    }
    if (REXCVAR_GET(f2_debug_crosshair) && (c.weapons != was_weapons || c.shared != was_shared))
      REXLOG_INFO("f2: crosshair: the level's weapon table: {} weapons with crosshair pictures, {} of them share the "
                  "commonest pair (the table's last index {})",
                  c.weapons, c.shared, last);
  }
  const bool own = c.known && (center != c.center || side != c.side);
  thread_local uint32_t told_def = 0;
  if (def != told_def && REXCVAR_GET(f2_debug_crosshair)) {
    told_def = def;
    REXLOG_INFO("f2: crosshair: the weapon in hand changed; its crosshair is {}", own ? "its own" : "the usual one");
  }
  return own;
}

void CaptureRect(const uint8_t* base, uint32_t x_address, uint32_t width_address) {
  if (!t_capturing) return;
  if (t_rects < 4 && x_address >= 0x10000 && width_address >= 0x10000) {
    t_x[t_rects] = ReadGuestFloat(base, x_address);
    t_width[t_rects] = ReadGuestFloat(base, width_address);
  }
  ++t_rects;
}

int CaptureEnd(float* spread) {
  t_capturing = false;
  t_hiding = false;
  *spread = 0.0f;
  if (t_rects >= 4) *spread = (t_x[1] - t_x[3] - 1.125f * t_width[1]) * 0.5f;
  return t_rects;
}

bool ReadGuestColor(const uint8_t* base, uint32_t address, float rgba[4]) {
  if (address < 0x10000000) return false;  // a color is on the game's stack or in its data, never a small number
  float out[4];
  for (int i = 0; i < 4; ++i) {
    uint32_t bits;
    std::memcpy(&bits, base + address + 4 * i, sizeof(bits));
    bits = __builtin_bswap32(bits);
    std::memcpy(&out[i], &bits, sizeof(bits));
    if (!(out[i] >= 0.0f && out[i] <= 1.0f)) return false;
  }
  if (out[0] == 0.0f && out[1] == 0.0f && out[2] == 0.0f) return false;  // empty memory, not a crosshair color
  for (int i = 0; i < 4; ++i) rgba[i] = out[i];
  return true;
}

void Draw() {
  BindOnce();
  SyncSpecialKinds();  // [acct2-ocr] 2026-11-14
  xhair::Sync();
  if (!xhair::Enabled(0)) return;
  const int64_t asked = g_asked_ns.load(std::memory_order_relaxed);
  const int64_t now = NowNs();
  if (asked == 0 || now - asked > kShownNs) return;
  const ImGuiIO& io = ImGui::GetIO();
  xhair::View v;
  v.cx = std::floor(io.DisplaySize.x * 0.5f);
  v.cy = std::floor(io.DisplaySize.y * 0.5f);
  v.height = io.DisplaySize.y;
  for (int i = 0; i < 4; ++i) v.rgba[i] = g_asked_color[i].load(std::memory_order_relaxed);
  v.spread = g_asked_spread.load(std::memory_order_relaxed);  // the game's 640 x 480 HUD units
  xhair::DrawView(ImGui::GetBackgroundDrawList(), 0, v);
  if (REXCVAR_GET(f2_debug_crosshair)) {
    static int64_t logged_ns = 0;
    if (now - logged_ns > 1'000'000'000) {
      logged_ns = now;
      const xhair::Settings& s = xhair::Player(0);
      REXLOG_INFO("f2: crosshair drawn at {:.0f},{:.0f} of {:.0f}x{:.0f}, the game's color {:.2f} {:.2f} {:.2f}, alpha "
                  "{:.2f}, the game's spread {:.2f} units; player 1's: style {} ({}), length {:.1f}, thickness {:.1f}, "
                  "gap {:.1f}, outline {}, color from {}",
                  v.cx, v.cy, io.DisplaySize.x, io.DisplaySize.y, v.rgba[0], v.rgba[1], v.rgba[2], v.rgba[3],
                  v.spread, s.style, xhair::StyleName(s.style), s.length, s.thickness, s.gap, s.outline,
                  s.color_from);
    }
  }
}

void DrawPage(PageContext& c) {
  BindOnce();
  SyncSpecialKinds();  // [acct2-ocr] 2026-11-14
  static int player = 0;
  if (xhair::DrawPage(&player)) c.dirty = true;
}

}  // namespace crosshair

// ------------------------------------------------------------------------------------------------- the pages
// [acct2-main] 2026-11-28 PortPages (f2_common.h): Call of Duty 3's layout for the ports on the shared window.
namespace {

template <size_t N>
bool ResetList(const char* const (&names)[N]) {
  bool restart = false;
  for (const char* name : names)
    if (name && Has(name)) restart |= ResetSettings({name});
  return restart;
}

bool ResetVector(const std::vector<const char*>& names) {
  bool restart = false;
  for (const char* name : names)
    if (name && name[0] && Has(name)) restart |= ResetSettings({name});
  return restart;
}

bool Any(const PortSpec& s, Place place) { return AnyGameRowAt(s.game_options, s.game_option_count, place); }
void RowsAt(PageContext& c, const PortSpec& s, Place place) {
  DrawGameRowsAt(c, s.game_options, s.game_option_count, place);
}
bool ResetAt(const PortSpec& s, Place place) { return ResetGameRowsAt(s.game_options, s.game_option_count, place); }

using Rows = PortSpec::Rows;
using Spec = std::shared_ptr<const PortSpec>;

void DrawVideoPage(PageContext& c, const Spec& s) {
  DrawLowEndButton(c);  // Call of Duty 3's place for it: the reset's line (it changes rows on every subtab)
  ImGui::SameLine();
  if (ResetButton("reset_video", "video settings")) {
    c.restart |= ResetSettings({"fullscreen", "vsync", "f2_frame_cost", "f2_frame_cost_log"});
    c.restart |= ResetList(kPresentSettings);
    c.restart |= ResetList(kPictureSettings);
    c.restart |= ResetList(kResolutionSettings);
    c.restart |= ResetList(kRendererSettings);
    c.restart |= ResetList(kSpeedupSettings);
    c.restart |= ResetAt(*s, Place::kQuality);
    c.restart |= ResetList(kGamePictureSettings);
    c.restart |= ResetList(kGameLightSettings);
    c.restart |= ResetList(kGameCorpseSettings);
    c.restart |= ResetVector(s->video_settings);
    c.dirty = true;
  }
  namespace video = layout::video;
  // [f2-function] 2026-12-08 shared-gamerows: the game's gamma only where SendGameNumbers sends it
  const bool colors = Has("display_hdr") || (s->game_numbers && Has("f2_gamma_own"));
  DrawSubTabs("##video_views", c, {
      {video::kDisplay,
       [s](PageContext& c) {
         if (s->display) s->display(c);
         {
           const char* v[] = {"false", "true"};
           const char* n[] = {"Windowed", "Fullscreen (borderless)"};
           c.dirty |= Choice("Display mode", "fullscreen", v, n, 2, Applies::kAtOnce, &c.restart);
           Help("Play in a window, or fill the whole monitor without changing its resolution (borderless; a rate "
                "picked under \"Refresh rate (fullscreen)\" makes it exclusive at that rate). Applies at once and is "
                "kept for the next start.");
         }
         DrawDisplayRows(c);
         DrawPresentRows(c, s->graphics_api_setting);
       }},
      {video::kResolution,
       [s](PageContext& c) {
         DrawResolutionSection(c);
         if (s->resolution) s->resolution(c);
       }},
      {video::kFrameRate,
       [s](PageContext& c) {
         Section("Frame rate");
         if (s->frame_rate) s->frame_rate(c);
         DrawConsoleVsyncRow(c, s->console_vsync_note);
         DrawFrameCostRows(c);
       }},
      {video::kColors, colors ? Rows([s](PageContext& c) {
                         DrawHdrRows(c);
                         if (s->game_numbers && Has("f2_gamma_own")) {  // [f2-function] shared-gamerows
                           Section("The game's own picture");
                           DrawGamePictureRows(c, false);  // [menus-native] 2026-12-07 portcheat: no brightness (cheat)
                         }
                       })
                              : Rows()},
      {video::kQuality,
       [s](PageContext& c) {
         Section("Anti-aliasing & scaling");
         DrawPictureSection(c);
         // [f2-function] 2026-12-08 shared-gamerows: the number rows only where they reach the game
         const bool lights = s->game_numbers && Has("f2_dlights_own");
         const bool corpses = s->game_numbers && s->game_corpses && Has("f2_corpses_own");
         if (Any(*s, Place::kQuality) || lights || corpses || s->quality) {
           Section("The game's own picture switches");
           RowsAt(c, *s, Place::kQuality);
           if (lights) DrawGameLightRows(c);
           if (corpses) DrawGameCorpseRows(c);
           if (s->quality) s->quality(c);
         }
       }},
      {video::kRenderer,
       [s](PageContext& c) {
         if (s->renderer) s->renderer(c);
         DrawRendererRows(c);
       }},
      {video::kSpeedups, HasSpeedupRows() ? Rows(DrawSpeedupRows) : Rows()},
      {video::kNativeCode, s->native_code},
  });
}

void DrawSoundPageAll(PageContext& c) {
  DrawSoundPage(c);
  DrawSoundChipRows(c);  // SOUND > Audio engine, as Call of Duty 3's
}

void DrawLanguagePage(PageContext& c) {
  DrawSubTabs("##language_views", c, {{layout::language::kConsoleLanguage, DrawConsoleLanguageRows}});
}

void DrawGamePage(PageContext& c, const Spec& s) {
  if (ResetButton("reset_game", "game settings")) {
    c.restart |= ResetSettings({"user_name", "user_name_2", "user_name_3", "user_name_4"});
    c.restart |= ResetAt(*s, Place::kView);
    c.restart |= ResetAt(*s, Place::kWeapon);
    c.restart |= ResetAt(*s, Place::kAim);
    c.restart |= ResetAt(*s, Place::kOptions);
    for (int i = 0; i < 4; ++i)  // the weapon's place (the crosshair's opacity is INTERFACE's)
      if (Has(kGameNumberSettings[i])) c.restart |= ResetSettings({kGameNumberSettings[i]});
    c.restart |= ResetVector(s->game_settings);
    c.dirty = true;
  }
  namespace game = layout::game;
  auto with = [](const Rows& own, Place place, const Spec& s, const char* heading) -> Rows {
    if (!own && !Any(*s, place)) return Rows();
    return [own, place, s, heading](PageContext& c) {
      if (own) own(c);
      if (Any(*s, place)) {
        Section(heading);
        RowsAt(c, *s, place);
      }
    };
  };
  // [f2-function] 2026-12-08 shared-gamerows: not for f2_gun_own any more (portcheat took the weapon-position rows
  // out), so a port with no weapon rows of its own shows no empty Weapon subtab (Call of Duty 3's rule).
  const bool weapon = s->weapon || Any(*s, Place::kWeapon);
  DrawSubTabs("##game_views", c, {
      {game::kView, with(s->view, Place::kView, s, "The game's own")},
      {game::kWeapon, weapon ? Rows([s](PageContext& c) {
                         if (s->weapon) s->weapon(c);
                         Section("The game's own");
                         RowsAt(c, *s, Place::kWeapon);
                         // [menus-native] 2026-12-07 portcheat
                         // no weapon-position rows: cg_gun_x/y/z are cheat protected
                       })
                             : Rows()},
      {game::kAim, with(s->aim, Place::kAim, s, "Aim assist (the game's own)")},
      {game::kMovement, s->movement},
      {game::kOptions, with(s->options, Place::kOptions, s, "The game's own")},
      {game::kPlayer, Has("user_name") ? Rows(DrawPlayerSection) : Rows()},
  });
}

void DrawControlsPage(PageContext& c, const Spec& s) {
  if (ResetButton("reset_controls", "control settings")) {
    c.restart |= ResetSettings({"mnk_mode", "mnk_mouse", "mnk_sensitivity"});
    {
      const char* const* names = nullptr;
      const int count = accel::Settings(&names);
      for (int i = 0; i < count; ++i) c.restart |= ResetSettings({names[i]});
    }
    for (const auto& key : kPadKeySettings) c.restart |= ResetSettings({key[0]});
    c.restart |= ResetAt(*s, Place::kController);
    c.restart |= ResetAt(*s, Place::kMouse);
    c.restart |= ResetList(kGameInputSettings);
    c.restart |= ResetVector(s->controls_settings);
    c.dirty = true;
  }
  namespace controls = layout::controls;
  DrawSubTabs("##controls_views", c, {
      {controls::kMouse,
       [s](PageContext& c) {
         DrawKeyboardMouseRows(c, s->mouse_look_setting, [s](PageContext& c) {
           if (s->mouse) s->mouse(c);
           RowsAt(c, *s, Place::kMouse);
           if (s->game_mouse_sensitivity) DrawGameMouseRows(c);  // [f2-function] shared-gamerows
         });
       }},
      {controls::kController,
       [s](PageContext& c) {
         const bool stick = s->game_numbers && Has("f2_stick_sens_own");  // [f2-function] shared-gamerows
         if (Any(*s, Place::kController) || stick) {
           Section("The game's own controller switches");
           RowsAt(c, *s, Place::kController);
           if (stick) DrawGameStickRows(c);
         }
         DrawStickSensitivityRow(c, s->mouse_look_setting);  // [acct2-main] 2026-11-28 as Call of Duty 3's
         if (s->controller) s->controller(c);
         DrawControllerOrderRows(c);
         // [menus-native] 2026-12-07 portlayout: no shortcut to point at
         Help("The game's own button layouts and look sensitivity are in its Options.");
       }},
      {controls::kKeyBindings,
       [s](PageContext& c) {
         if (s->keys) s->keys(c);
         DrawPadKeyRows(c, s->pad_keys_help);
       }},
  });
}

void DrawInterfacePage(PageContext& c, const Spec& s) {
  const LookSettings& look = Look();
  if (ResetButton("reset_interface", "interface settings")) {
    c.restart |= ResetSettings({look.theme_name, look.text_size_name, look.opacity_name});
    if (version::Offered()) c.restart |= ResetSettings({"f2_show_version"});
    // [menus-native] 2026-12-07 portlayout: the shortcut has no row, so it isn't in the Reset
    c.restart |= ResetAt(*s, Place::kOnScreen);
    for (int i = 4; i < 6; ++i)  // the game crosshair's opacity
      if (Has(kGameNumberSettings[i])) c.restart |= ResetSettings({kGameNumberSettings[i]});
    c.restart |= ResetVector(s->interface_settings);
    c.dirty = true;
  }
  namespace tabs = layout::ui;
  DrawSubTabs("##interface_views", c, {
      {tabs::kPrompts, s->prompts},
      {tabs::kOnScreen,
       [s](PageContext& c) {
         if (Any(*s, Place::kOnScreen)) {  // [menus-native] 2026-12-07 portcheat: no crosshair opacity (cheat)
           Section("The game's own HUD");
           RowsAt(c, *s, Place::kOnScreen);
         }
         if (s->on_screen) s->on_screen(c);
         DrawOnScreenRows(c);
       }},
      {tabs::kThisWindow, [s](PageContext& c) { DrawThisWindowRows(c, s->pad_shortcut_setting); }},
  });
}

void DrawConsolePageAll(PageContext& c, const Spec& s) {
  static ConsolePage no_console;  // a port without a console hook: only Problems and Logs and reports
  c.dirty |= DrawConsoleTabs(s->console_page ? *s->console_page : no_console, s->run_command, &c.restart);
}

}  // namespace

std::vector<Page> PortPages(const PortSpec& spec) {
  const Spec s = std::make_shared<const PortSpec>(spec);
  std::vector<Page> pages;
  pages.push_back({layout::kVideo, [s](PageContext& c) { DrawVideoPage(c, s); }});
  pages.push_back({layout::kSound, DrawSoundPageAll});
  if (Has("user_language")) pages.push_back({layout::kLanguage, DrawLanguagePage});
  pages.push_back({layout::kGame, [s](PageContext& c) { DrawGamePage(c, s); }});
  if (s->crosshair) pages.push_back({layout::kCrosshair, crosshair::DrawPage});
  pages.push_back({layout::kControls, [s](PageContext& c) { DrawControlsPage(c, s); }});
  pages.push_back({layout::kInterface, [s](PageContext& c) { DrawInterfacePage(c, s); }});
  pages.push_back({layout::kConsole, [s](PageContext& c) { DrawConsolePageAll(c, s); }});
  return pages;
}

}  // namespace f2
