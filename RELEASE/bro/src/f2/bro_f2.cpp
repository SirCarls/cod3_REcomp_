// [f2-menus] Big Red One's F2 settings window (see bro_f2.h and dev/agents/f2-menus/bro/BRO-F2.md).
//
// The window is the other games' (Call of Duty 3's F2 window): its theme and fonts (f2_theme), its rows (f2_rows),
// its CONSOLE page (f2_console) and Back + Start (f2_pad), all from COD_3_WAW_Setup-tool/recomp/src/f2/, built
// unchanged; their rex::cvar calls are answered by shim/rex/cvar.h (bro_f2_store.cpp), since Big Red One isn't on the
// rexglue SDK. This file does what the SDK does for the other games: Dear ImGui's SDL3 and Vulkan backends on
// ngl_vk's device, the events, and the draw over the game's picture (ngl_vk's overlay hook, at the end of each
// frame, before the picture is copied out and shown).
//
// Pages: VIDEO, GAME, CONTROLS, INTERFACE and PERFORMANCE have the port's bro.toml settings and, under them, the
// game's own cvars that belong there (bro_dvars.cpp); DVARS has every cvar the game has made, in groups; CONSOLE
// sends lines to the game's own command buffer.
//
// The picture the window is drawn into is ngl_vk's target (the game's 640 x 480 times its scale), which ngl_vk then
// fits into the window, centered. So the window lays itself out in the target's pixels, and the mouse's position is
// taken from SDL and mapped into the target the same way.

#include "bro_f2.h"
#include "../runtime/bro_mouse_look.h"  // [waw-decomp/bro1] 2026-12-07 BRO_NO_GRAB

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cmath>   // [waw-decomp/bro1] 2026-12-08 f2live: std::fabs
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <atomic>   // [waw-decomp/bro1] 2026-12-01
#include <mutex>
#include <string>
#include <vector>

#include <SDL3/SDL.h>
#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_vulkan.h>  // built with IMGUI_IMPL_VULKAN_NO_PROTOTYPES (Vulkan's functions loaded, below)
#include <SDL3/SDL_vulkan.h>

#include "bro_dvars.h"
#include "bro_f2_store.h"
#include "f2/f2_accel.h"
#include "f2/f2_console.h"
#include "f2/f2_layout.h"  // [acct2-main] 2026-11-28 the page and subtab names every game shares
#include "f2/f2_pad.h"
#include "f2/f2_page.h"    // [acct2-main] 2026-11-28 PageContext, SubTab, DrawSubTabs
#include "f2/f2_rows.h"
#include "f2/f2_theme.h"
#include "f2/f2_crosshair_cs2.h"  // [menus-native] 2026-12-07 f2add23: the CROSSHAIR page
#include "bro_xhair.h"            // [menus-native] 2026-12-07 f2add23: add23's hooks (bro_xhair_frame)
#include "menus/bro_menus.h"  // [menus-native] 2026-11-30 the native in-game Options (Finest Hour's, on menukit)
#include "debug/bro_debug.h"  // the stall watchdog's note of g_mouse_mutex (MouseLock) [waw-decomp/bro1] 2026-12-07
#include "ngl_vk_backend.h"
#include <rex/cvar.h>  // shim/rex/cvar.h

extern "C" {
#include "bro_game_cvars.h"
#include "bro_settings.h"
#include "../ngl/bro_screenshot.h"  // [waw-decomp/bro1] 2026-11-25 F2 > CONSOLE > Logs > Take a screenshot
#include "../runtime/bro_path.h"    // [waw-decomp/bro1] 2026-12-07 UTF-8 paths (extern "C" inside)
// [f2-menus] proposed in ngl_vk_backend.h (BRO-F2.md): something drawn over the finished picture, at the end of the
// frame, before it is copied out and shown. The target is in target_layout_at_end, and stays so.
typedef void (*ngl_vk_overlay_fn)(VkCommandBuffer commands, void* user);
void ngl_vk_set_overlay(ngl_vk_overlay_fn fn, void* user);
}

// [acct2-main] 2026-11-28 f2::PageContext, SubTab and DrawSubTabs from f2/f2_page.h (it was copied here: f2_window.h
// is built on the rexglue SDK's dialog), the page and subtab names from f2/f2_layout.h, as every other game's window.

namespace {

using bro_f2::DvarRow;
using bro_f2::Kind;
using f2::Applies;
using f2::Help;
using f2::Section;

SDL_Window* g_window = nullptr;
bool g_ready = false;
bool g_open = false;
f2::PadShortcut g_pad;
f2::PageContext g_page;
std::string g_status;
int g_wanted_tab = -1;

// ------------------------------------------------------------------------------------------------ the game's rows
void DrawGameRows(const char* page, f2::PageContext& c) {
  size_t count = 0;
  const DvarRow* rows = bro_f2::DvarRows(&count);
  const char* section = nullptr;
  int missing = 0;
  for (size_t i = 0; i < count; ++i) {
    const DvarRow& r = rows[i];
    if (std::strcmp(r.page, page) != 0) continue;
    if (!f2::Has(r.name)) {
      ++missing;
      continue;
    }
    if (!section || std::strcmp(section, r.section) != 0) {
      Section(r.section);
      section = r.section;
    }
    switch (r.kind) {
      case Kind::kCheck:
        c.dirty |= f2::Check(r.label, r.name, Applies::kAtOnce, &c.restart);
        break;
      case Kind::kInt:
        c.dirty |= f2::SliderInt(r.label, r.name, static_cast<int>(r.min), static_cast<int>(r.max), "%d",
                                 Applies::kAtOnce, &c.restart);
        break;
      case Kind::kFloat:
        c.dirty |= f2::SliderDouble(r.label, r.name, r.min, r.max, "%.2f", Applies::kAtOnce, &c.restart);
        break;
      case Kind::kText:
        c.dirty |= f2::TextRow(r.label, r.name, &c.restart);
        break;
    }
    if (r.help) Help(r.help);
  }
  if (missing) {
    char text[160];
    std::snprintf(text, sizeof(text), "%d of the game's settings for this page appear once a level has started.",
                  missing);
    Help(text);
  }
}

// "Reset" for a page's game rows: each back to the game's default. [acct2-main] 2026-11-28 `page` is the page's name
// ("VIDEO"): its rows are "VIDEO/<subtab>" (bro_dvars.cpp), all of them reset.
void ResetGameRows(const char* page, f2::PageContext& c) {
  size_t count = 0;
  const DvarRow* rows = bro_f2::DvarRows(&count);
  const size_t len = std::strlen(page);
  for (size_t i = 0; i < count; ++i) {
    if (std::strncmp(rows[i].page, page, len) != 0 || rows[i].page[len] != '/') continue;
    bro_cvar cv;
    if (!bro_game_cvar_find(rows[i].name, &cv) || bro_game_cvar_read_only(cv.flags)) continue;
    if (std::strcmp(f2::Get(rows[i].name).c_str(), cv.reset) != 0) {
      bro_game_cvar_set(rows[i].name, cv.reset);
      c.dirty = true;
      if (cv.flags & BRO_CVAR_LATCH) c.restart = true;
    }
  }
}

// ------------------------------------------------------------------------------------------------ the pages
// [acct2-main] 2026-11-28 Call of Duty 3's layout (recomp/src/f2/f2_layout.h; owner 09:01 "Consider Cod3 the
// "MASTER""): its pages and subtabs, the same names and order, each row where Call of Duty 3 has its kind and each
// page's Reset covering every row on it (they reset only the game's own before). PERFORMANCE is VIDEO > Frame rate and
// Quality, DVARS is CONSOLE > Dvars, the controller shortcut INTERFACE > This window, the films INTERFACE > Prompts.
// Rows and help unchanged unless said.
namespace L = f2::layout;

// A subtab with the port's rows (may be empty) and then the game's rows for "PAGE/subtab".
f2::SubTab Tab(const char* page, const char* subtab, std::function<void(f2::PageContext&)> own = {}) {
  std::string key = std::string(page) + "/" + subtab;
  return {subtab, [key, own](f2::PageContext& c) {
            if (own) own(c);
            DrawGameRows(key.c_str(), c);
          }};
}

// [menus-native] 2026-12-07 f2add14: Call of Duty 3's Display and Refresh rate (fullscreen) rows for BRO's
// display.monitor and display.refresh (ngl_present.c, add14). Both are read when the window is made: next start.
struct Choices {
  std::vector<std::string> values, names;
  void Add(std::string value, std::string name) {
    values.push_back(std::move(value));
    names.push_back(std::move(name));
  }
  bool Draw(const char* label, const char* setting, Applies applies, bool* restart) const {
    std::vector<const char*> v, n;
    for (size_t i = 0; i < values.size(); ++i) {
      v.push_back(values[i].c_str());
      n.push_back(names[i].c_str());
    }
    return f2::Choice(label, setting, v.data(), n.data(), static_cast<int>(v.size()), applies, restart);
  }
};

// The display display.monitor names (by SDL's name, or its number from 1, as window_display reads it), else the one
// the window is on now.
SDL_DisplayID ChosenDisplay() {
  const std::string want = f2::Get("display.monitor");
  int count = 0;
  SDL_DisplayID* ids = SDL_GetDisplays(&count);
  SDL_DisplayID id = 0;
  for (int i = 0; ids && i < count && !id; ++i) {
    const char* name = SDL_GetDisplayName(ids[i]);
    if ((name && want == name) || want == std::to_string(i + 1)) id = ids[i];
  }
  SDL_free(ids);
  if (!id && g_window) id = SDL_GetDisplayForWindow(g_window);
  if (!id) id = SDL_GetPrimaryDisplay();
  return id;
}

void MonitorRow(f2::PageContext& c) {
  Choices m;
  m.Add("auto", "Automatic (the system's choice)");  // CoD3's first choice
  int count = 0;
  SDL_DisplayID* ids = SDL_GetDisplays(&count);
  for (int i = 0; ids && i < count; ++i) {
    const char* name = SDL_GetDisplayName(ids[i]);
    std::string label = std::to_string(i + 1) + ": " + (name && name[0] ? name : "(no name)");
    const SDL_DisplayMode* desktop = SDL_GetDesktopDisplayMode(ids[i]);
    if (desktop) label += " (" + std::to_string(desktop->w) + " x " + std::to_string(desktop->h) + ")";
    // By name, so it stays put when other screens come and go; two of the same name by number.
    bool same_name = false;
    for (int j = 0; j < count; ++j) {
      const char* other = SDL_GetDisplayName(ids[j]);
      if (j != i && name && other && !std::strcmp(name, other)) same_name = true;
    }
    m.Add(name && name[0] && !same_name ? name : std::to_string(i + 1), label);
  }
  SDL_free(ids);
  c.dirty |= m.Draw("Display", "display.monitor", Applies::kAfterRestart, &c.restart);
  Help("The monitor the game opens on. Applies after a restart.");
}

// The rates the chosen display has at the desktop's own size (the size full screen keeps).
void RefreshRateRow(f2::PageContext& c) {
  Choices r;
  r.Add("desktop", "Desktop's own (borderless)");  // CoD3's first choice
  const SDL_DisplayID id = ChosenDisplay();
  const SDL_DisplayMode* desktop = id ? SDL_GetDesktopDisplayMode(id) : nullptr;
  int count = 0;
  SDL_DisplayMode** modes = desktop ? SDL_GetFullscreenDisplayModes(id, &count) : nullptr;
  for (int i = 0; modes && i < count; ++i) {
    const SDL_DisplayMode* m = modes[i];
    if (m->w != desktop->w || m->h != desktop->h || m->pixel_density != desktop->pixel_density ||
        m->refresh_rate <= 0.0f)
      continue;
    char value[32];
    std::snprintf(value, sizeof value, "%.2f", static_cast<double>(m->refresh_rate));
    std::string v = value;  // 144.00 -> 144, 59.94 stays
    while (!v.empty() && v.back() == '0') v.pop_back();
    if (!v.empty() && v.back() == '.') v.pop_back();
    if (std::find(r.values.begin(), r.values.end(), v) != r.values.end()) continue;
    r.Add(v, v + " Hz");
  }
  SDL_free(modes);
  c.dirty |= r.Draw("Refresh rate (fullscreen)", "display.refresh", Applies::kAfterRestart, &c.restart);
  Help("Full screen at this refresh rate, at the desktop's size. Desktop's own keeps the desktop's mode, borderless. "
       "Applies after a restart.");
}

// [menus-native] 2026-12-07 f2add14: Call of Duty 3's Aspect ratio row for display.aspect (bro_view.c, add14). It
// shapes the wide view, so it is shown with Widescreen on; this game's own shape is 4:3.
bool WidescreenOn() {
  const std::string w = f2::Get("display.widescreen");
  return !(w == "false" || w == "0" || w == "off");
}

void AspectRows(f2::PageContext& c) {
  if (!WidescreenOn()) {
    ImGui::TextDisabled("Aspect ratio: turn on Widescreen (Display) to choose the shape.");
    return;
  }
  const char* v[] = {"auto", "render", "4:3", "16:10", "16:9", "21:9", "32:9"};
  const char* n[] = {"Automatic (the window's shape)", "Match the render resolution", "4:3 (the game's own)",
                     "16:10", "16:9", "21:9", "32:9"};
  c.dirty |= f2::Choice("Aspect ratio", "display.aspect", v, n, static_cast<int>(std::size(v)), Applies::kAtOnce,
                        &c.restart);
  c.dirty |= f2::TextRow("Custom shape", "display.aspect", &c.restart);
  Help("Wider shows more of the world at the sides; the view up and down stays the game's. A shape other than the "
       "window's is boxed in it with black bars, nothing stretched. A custom shape is \"W:H\" from 4:3 to 48:9. "
       "Applies at once.");
}

void DrawVideo(f2::PageContext& c) {
  if (f2::ResetButton("reset_video", "video settings")) {
    c.restart |= f2::ResetSettings({"display.fullscreen", "display.vsync", "display.size", "display.max_fps",
                                    "display.show_fps", "display.fps_log", "display.widescreen",
                                    // [menus-native] 2026-12-07 f2add14: the add14 keys
                                    "display.monitor", "display.refresh", "display.aspect",
                                    // [menus-native] 2026-12-07 f2add23: add23
                                    "display.shadows"});
    ResetGameRows(L::kVideo, c);
    c.dirty = true;
  }
  f2::DrawSubTabs("##video_views", c, {
      Tab(L::kVideo, L::video::kDisplay, [](f2::PageContext& c) {
        const char* v[] = {"false", "true"};
        const char* n[] = {"Windowed", "Fullscreen (borderless)"};  // CoD3's
        c.dirty |= f2::Choice("Display mode", "display.fullscreen", v, n, 2, Applies::kAtOnce, &c.restart);
        Help("Play in a window, or fill the whole monitor. Applies at once.");
        MonitorRow(c);      // [menus-native] 2026-12-07 f2add14
        RefreshRateRow(c);  // [menus-native] 2026-12-07 f2add14
        // [acct2-main] 2026-11-28 Call of Duty 3's name. Here it is ngl_vk's present mode: on, FIFO (in step with the
        // display); off, mailbox (ngl_present.c), so unlike the rexglue games it does hold the frame rate down.
        c.dirty |= f2::Check("V-Sync (no tearing)", "display.vsync", Applies::kAfterRestart, &c.restart);
        Help("Shows each picture in step with the monitor's refresh: no tearing, and no more frames a second than "
             "the monitor's refresh rate. Off: the newest picture at each refresh. Applies after a restart.");
        // [menus-native] 2026-12-01 brodisp
        c.dirty |= f2::Check("Widescreen", "display.widescreen", Applies::kAtOnce, &c.restart);
        Help("Widens the view to the window's shape, keeping the height the game shows. Off: the game's own 4:3 or "
             "16:9 view.");
      }),
      Tab(L::kVideo, L::video::kResolution, [](f2::PageContext& c) {
        const char* v[] = {"", "1280x960", "1920x1440", "2560x1920"};
        const char* n[] = {"Twice the game's 640 x 480", "1280 x 960", "1920 x 1440", "2560 x 1920"};
        c.dirty |= f2::Choice("Render resolution", "display.size", v, n, 4, Applies::kAfterRestart, &c.restart);
        Help("The size the game is drawn at. Applies after a restart.");
        AspectRows(c);  // [menus-native] 2026-12-07 f2add14
      }),
      Tab(L::kVideo, L::video::kFrameRate, [](f2::PageContext& c) {
        {  // [menus-native] 2026-12-07 f2parity: Call of Duty 3's list ("" in bro.toml: the game's own 30)
          const char* v[] = {"",    "0",   "30",  "60",  "75",  "85",  "120", "144",
                             "165", "200", "240", "300", "360", "500", "1000"};
          const char* n[] = {"The game's own (30)", "No limit", "30",  "60",  "75",  "85",  "120", "144",
                             "165",                  "200",      "240", "300", "360", "500", "1000"};
          c.dirty |= f2::Choice("Frame rate limit", "display.max_fps", v, n, 15, Applies::kAtOnce, &c.restart);
          Help("Frames a second at most. Movies keep their own speed.");
        }
        c.dirty |= f2::Check("Show FPS", "display.show_fps", Applies::kAtOnce, &c.restart);
        // display.fps_log has no row (Call of Duty 3's log seconds has none either); it stays in the Reset
      }),
      Tab(L::kVideo, L::video::kQuality, [](f2::PageContext& c) {
        // [menus-native] 2026-12-07 f2add23: Call of Duty 3's Shadows section (display.shadows, ngl_present.c)
        Section("Shadows");
        const char* v[] = {"original", "off"};
        const char* n[] = {"Original", "Off"};
        c.dirty |= f2::Choice("Shadow quality", "display.shadows", v, n, 2, Applies::kAtOnce, &c.restart);
        Help("Off leaves out the shadows of people and things. Applies at once.");
      }),
  });
}

void DrawGame(f2::PageContext& c) {
  if (f2::ResetButton("reset_game", "game settings")) {
    c.restart |= f2::ResetSettings({"display.fov"});
    ResetGameRows(L::kGame, c);
    c.dirty = true;
  }
  f2::DrawSubTabs("##game_views", c, {
      Tab(L::kGame, L::game::kView, [](f2::PageContext& c) {
        // [waw-decomp/bro1] 2026-12-08 f2live: 65 to 160, Call of Duty 3's range (its cod3_fov_pN); 160 is also the
        // game's own cap (CG_GetViewFov's 0x0083EF28) and bro_view.c's, so the row and the cap agree (it went to 165,
        // and 161-165 were refused)
        c.dirty |= f2::SliderDouble("Field of view", "display.fov", 65.0, 160.0, "%.0f", Applies::kAtOnce, &c.restart);
        Help("The angle across the picture, in degrees, kept whatever the game sets. Empty in bro.toml: the game's "
             "own.");
      }),
      Tab(L::kGame, L::game::kWeapon),
      Tab(L::kGame, L::game::kMovement),
      Tab(L::kGame, L::game::kOptions),
  });
}

void DrawControls(f2::PageContext& c) {
  if (f2::ResetButton("reset_controls", "control settings")) {
    c.restart |= f2::ResetSettings({"input.raw_mouse", "input.mouse_sensitivity", "input.mouse_scale_x",
                                    "input.mouse_scale_y", "input.invert_y", "input.zoom_sensitivity",
                                    "input.m_yaw", "input.m_pitch",  // [waw-decomp/bro1] 2026-12-08 f2live
                                    "input.dead_zone", "input.binds",
                                    // [menus-native] 2026-11-30
                                    "game.invert_look", "game.look_speed_x", "game.look_speed_y",
                                    "game.controller_layout", "game.aim_toggle", "game.tank_controls",
                                    "game.vibration",
                                    "input.look_speed_top"});  // [menus-native] 2026-12-07 f2add23: F4
    const char* const* names = nullptr;  // the acceleration, randomizer and scales (had their own reset button)
    const int count = f2::accel::Settings(&names);
    for (int i = 0; i < count; ++i) c.restart |= f2::ResetSettings({names[i]});
    ResetGameRows(L::kControls, c);
    c.dirty = true;
  }
  f2::DrawSubTabs("##controls_views", c, {
      Tab(L::kControls, L::controls::kMouse, [](f2::PageContext& c) {
        {  // [menus-native] 2026-12-07 f2parity: Call of Duty 3's Mouse aim row (this game has raw input or off)
          const char* v[] = {"true", "false"};
          const char* n[] = {"Raw input (1:1)", "Off"};
          c.dirty |= f2::Choice("Mouse aim", "input.raw_mouse", v, n, 2, Applies::kAtOnce, &c.restart);
        }
        c.dirty |= f2::SliderDouble("Sensitivity", "input.mouse_sensitivity", 0.1, 30.0, "%.2f", Applies::kAtOnce,
                                    &c.restart);
        Help("As the PC games' sensitivity: each count turns the view m_yaw (0.022, Advanced below) degrees times this, at any frame rate.");
        c.dirty |= f2::SliderDouble("Side to side", "input.mouse_scale_x", 0.1, 4.0, "%.2f", Applies::kAtOnce,
                                    &c.restart);
        c.dirty |= f2::SliderDouble("Up and down", "input.mouse_scale_y", 0.1, 4.0, "%.2f", Applies::kAtOnce,
                                    &c.restart);
        // [waw-decomp/bro1] 2026-12-08 sensscale (f2-function's bro-sensscale, in Call of Duty 3's Help wording):
        // bro_pad.c multiplies each axis's turn by these after the sensitivity (yaw x scale_x x m_yaw).
        Help("Multiply the mouse's turn after the sensitivity above, side to side and up and down. 1 (default): a "
             "sensitivity matched to another game turns exactly as far as it does there; 1.5 turns half as far again.");
        c.dirty |= f2::Check("Invert vertical", "input.invert_y", Applies::kAtOnce, &c.restart);
        c.dirty |= f2::SliderDouble("ADS sensitivity multiplier", "input.zoom_sensitivity", 0.05, 4.0, "%.2f",
                                    Applies::kAtOnce,
                                    &c.restart);
        Help("While aiming down the sights the mouse turns slower by the zoom, as in CoD3; this multiplies that.");
        // [waw-decomp/bro1] 2026-12-08 f2live: Call of Duty 3's "Advanced (m_yaw / m_pitch)" (hud_overlay.cpp): the
        // degrees a mouse count turns at sensitivity 1, read by bro_pad.c's raw mouse. The game's own m_yaw / m_pitch
        // dvars reach nothing here (the port's mouse writes the view itself), so they have no row.
        if (ImGui::TreeNode("Advanced (m_yaw / m_pitch)")) {
          c.dirty |= f2::SliderDouble("m_yaw", "input.m_yaw", -1.0, 1.0, "%.4f", Applies::kAtOnce, &c.restart);
          c.dirty |= f2::SliderDouble("m_pitch", "input.m_pitch", -1.0, 1.0, "%.4f", Applies::kAtOnce, &c.restart);
          Help("Degrees turned per mouse count at sensitivity 1, sideways and up/down. World at War uses 0.022 for "
               "both. A negative value turns that way round; 0 (or under 0.0001) isn't taken: 0.022 is used.");
          ImGui::TreePop();
        }
        // [f2-menus] 2026-11-11 the sensitivity scales, the acceleration and the sensitivity randomizer (f2/f2_accel.h)
        static const f2::accel::Widgets kWidgets = {
            [](const char* title) { Section(title); },
            [](const char* label, const char* name, bool* restart) {
              return f2::Check(label, name, Applies::kAtOnce, restart);
            },
            [](const char* label, const char* name, const char* const* values, const char* const* names, int count,
               bool* restart) { return f2::Choice(label, name, values, names, count, Applies::kAtOnce, restart); },
            [](const char* label, const char* name, int min, int max, const char* format, bool* restart) {
              return f2::SliderInt(label, name, min, max, format, Applies::kAtOnce, restart);
            },
            [](const char* label, const char* name, double min, double max, const char* format, bool* restart) {
              return f2::SliderDouble(label, name, min, max, format, Applies::kAtOnce, restart);
            },
            [](const char* text) { Help(text); },
        };
        c.dirty |= f2::accel::DrawRows(kWidgets, &c.restart);
      }),
      Tab(L::kControls, L::controls::kController, [](f2::PageContext& c) {
        c.dirty |= f2::SliderDouble("Stick dead zone", "input.dead_zone", 0.0, 0.9, "%.2f", Applies::kAtOnce,
                                    &c.restart);
        Help("How far a stick must be pushed before it counts, as a share of its travel (0: none).");
        // [menus-native] 2026-11-30 the game's own Options page's (bro_game_options.c: its profile, its own apply)
        Section("The game's own");
        c.dirty |= f2::Check("Invert look", "game.invert_look", Applies::kAtOnce, &c.restart);
        {
          // [menus-native] 2026-12-07 f2add23: PARITY F4. The game's own top is 50; input.look_speed_top (50..200,
          // default 68) is the top of both rows, as Call of Duty 3's Highest sensitivity is. Above 50
          // the turn is applied by the host (bro_game_options.c), since the profile stops at 50.
          c.dirty |= f2::SliderInt("Highest sensitivity", "input.look_speed_top", 50, 200, "%d",
                                   Applies::kAtOnce, &c.restart);
          Help("The top of both sensitivity rows. 50 is the game's own top; 68 lets the stick turn up to 2.72 "
               "times the default.");
          int top = std::atoi(f2::Get("input.look_speed_top").c_str());
          top = top < 50 ? 50 : top > 200 ? 200 : top;
          c.dirty |= f2::SliderInt("Horizontal sensitivity", "game.look_speed_x", 0, top, "%d",
                                   Applies::kAtOnce, &c.restart);
          c.dirty |= f2::SliderInt("Vertical sensitivity", "game.look_speed_y", 0, top, "%d",
                                   Applies::kAtOnce, &c.restart);
          Help("How fast the stick turns the view. 25 is the game's default.");
        }
        {
          const char* v[] = {"0", "1", "2", "3"};
          const char* n[] = {"Layout 1", "Layout 2", "Layout 3", "Layout 4"};
          c.dirty |= f2::Choice("Button layout", "game.controller_layout", v, n, 4, Applies::kAtOnce, &c.restart);
        }
        c.dirty |= f2::Check("Aim toggle", "game.aim_toggle", Applies::kAtOnce, &c.restart);
        c.dirty |= f2::Check("Alternate tank controls", "game.tank_controls", Applies::kAtOnce, &c.restart);
        c.dirty |= f2::Check("Vibration", "game.vibration", Applies::kAtOnce, &c.restart);
      }),
      Tab(L::kControls, L::controls::kKeyBindings, [](f2::PageContext& c) {
        Section("Actions");
        c.dirty |= f2::Check("Keys call the game's actions", "input.binds", Applies::kAtOnce, &c.restart);
        if (f2::GetBool("input.binds")) {
          static const char* const kActions[][2] = {
              {"binds.fire", "Fire"},          {"binds.aim", "Aim"},
              {"binds.use", "Use"},            {"binds.reload", "Reload"},
              {"binds.melee", "Melee"},        {"binds.frag", "Grenade"},
              {"binds.sprint", "Sprint"},      {"binds.leanleft", "Lean left"},
              {"binds.leanright", "Lean right"}, {"binds.jump", "Jump"},
              {"binds.crouch", "Crouch"},      {"binds.prone", "Prone"},
              {"binds.weapnext", "Next weapon"}, {"binds.weapprev", "Previous weapon"},
              {"binds.scores", "Objectives"},
          };
          Help("Up to two keys an action, comma-separated, the key names (MOUSE1, SPACE, SHIFT, ...).");
          for (const auto& a : kActions) c.dirty |= f2::TextRow(a[1], a[0], &c.restart);
        }
      }),
  });
}

// [menus-native] 2026-11-30 SOUND: the port's volumes (bro_sound.c) and the game's own music volume
// [waw-decomp/bro1] 2026-12-08 surround (with f2-function's bro-surround): Call of Duty 3's SOUND rows only (rule 47, its
// ui/hud_overlay.cpp DrawSound / DrawSpeakerLayout): Master volume and Speakers. Its Speakers' Headphones (virtual
// surround) is left out: Big Red One's mixer has none. The effects and music volumes and the game's own music level
// are not Call of Duty 3 F2 rows (there they are the game's own Options > Sound), so they have no row here: the game's
// Options page has its music level, and sound.effects_volume / sound.music_volume stay in bro.toml.
extern "C" int bro_sound_output_channels(void);  // bro_sound.c: 2, 6 or 8 while a device plays, else 0
void DrawSound(f2::PageContext& c) {
  if (f2::ResetButton("reset_sound", "sound settings")) {
    c.restart |= f2::ResetSettings({"sound.master_volume", "sound.speakers"});
    c.dirty = true;
  }
  Section(L::sound::kOutput);
  // [menus-native] 2026-12-01 in percent, as Call of Duty 3's Master volume (the settings keep 0..1)
  c.dirty |= f2::SliderPercent("Master volume", "sound.master_volume", 1.0, Applies::kAtOnce, &c.restart);
  Help("Everything the game plays. Music, effects and voices have their own levels in the game's Options.");
  {
    static const char* const v[] = {"auto", "stereo", "5.1", "7.1"};
    static const char* const n[] = {"Automatic (the device's own)", "Stereo speakers", "5.1 surround", "7.1 surround"};
    c.dirty |= f2::Choice("Speakers", "sound.speakers", v, n, 4, Applies::kAtOnce, &c.restart);
  }
  {
    const int ch = bro_sound_output_channels();
    // [waw-decomp/bro1] 2026-12-08 surround v3: the mode in effect after matching the device
    ImGui::TextDisabled("Mixing for: %s", ch == 8 ? "7.1 (8 channels)" : ch == 6 ? "5.1 (6 channels)"
                                          : ch == 2 ? "stereo (2 channels)" : "no output device yet");
  }
  Help("What the game's sound is mixed for. Automatic follows the output: stereo for two channels, 5.1 or 7.1 for a "
       "surround system. In 5.1 and 7.1 sounds in the world come from all around you. 7.1 plays each surround on the "
       "side and the back speaker. 5.1 on a 7.1 device stays 5.1 (the side speakers stay silent); 7.1 on a 5.1 device "
       "is made as 5.1. A change takes effect at once, with a moment of silence.");
}

// [menus-native] 2026-12-01 the glyph suite's rows (W/glyph-suite; Call of Duty 3's INTERFACE > Prompts > Button
// prompts). Values are glyphkit's family and shape words (gk_family_from_key).
void DrawButtonPromptRows(f2::PageContext& c) {
  Section("Button prompts");
  c.dirty |= f2::Check("Shared button pictures (glyph suite)", "interface.glyph_suite", Applies::kAtOnce, &c.restart);
  Help("Draws the button pictures in the game's prompts with the shared set used by every game in this collection.");
  ImGui::BeginDisabled(!f2::GetBool("interface.glyph_suite"));
  {
    const char* v[] = {"auto",   "xbox", "xbox360", "xboxone", "xboxseries", "ps2",       "ps3",
                       "ps4",    "ps5",  "switch",  "joycon",  "gamecube",   "steamdeck", "generic"};
    const char* n[] = {"Each controller's own", "Original Xbox",   "Xbox 360",     "Xbox One",      "Xbox Series",
                       "PlayStation 2",         "PlayStation 3",   "PlayStation 4", "PlayStation 5", "Nintendo Switch",
                       "Joy-Con",               "GameCube",        "Steam Deck",   "Generic (A/B/X/Y)"};
    c.dirty |= f2::Choice("Button picture family", "interface.glyph_family", v, n, static_cast<int>(std::size(v)),
                          Applies::kAtOnce, &c.restart);
    Help("Which controller's buttons the prompts show. Each controller's own follows the controller in each "
         "player's hands.");
  }
  {
    const char* v[] = {"filled", "outline"};
    const char* n[] = {"Filled", "Outline"};
    c.dirty |= f2::Choice("Button picture shape", "interface.glyph_shape", v, n, 2, Applies::kAtOnce, &c.restart);
    Help("Solid button pictures in the prompts, or their outlines only.");
  }
  ImGui::EndDisabled();
}

void DrawInterface(f2::PageContext& c) {
  const f2::LookSettings& look = f2::Look();
  if (f2::ResetButton("reset_interface", "interface settings")) {
    c.restart |= f2::ResetSettings({look.theme_name, "interface.colors", look.text_size_name, look.opacity_name,
                                    "interface.glyph_suite", "interface.glyph_family", "interface.glyph_shape",
                                    "display.movie_pacing", "display.skip_movies",
                                    "game.friendly_names", "game.subtitles",
                                    "display.hud_safe_area"});  // [menus-native]
    ResetGameRows(L::kInterface, c);
    c.dirty = true;
  }
  f2::DrawSubTabs("##interface_views", c, {
      Tab(L::kInterface, L::ui::kPrompts, [](f2::PageContext& c) {
        DrawButtonPromptRows(c);  // [menus-native] 2026-12-01
        Section("Cutscene skipping");  // [menus-native] 2026-12-07 f2parity: Call of Duty 3's heading and row
        c.dirty |= f2::Check("Skip cutscenes automatically", "display.skip_movies", Applies::kAtOnce, &c.restart);
        // display.movie_pacing has no row (Call of Duty 3 has none); it stays on, and in the Reset
      }),
      Tab(L::kInterface, L::ui::kOnScreen, [](f2::PageContext& c) {
        Section("The game's own");  // [menus-native] 2026-11-30 (bro_game_options.c)
        // [menus-native] 2026-12-07 f2add23: the game's crosshair switch is on CROSSHAIR now (PARITY l.105)
        c.dirty |= f2::Check("Names over your squad", "game.friendly_names", Applies::kAtOnce, &c.restart);
        c.dirty |= f2::Check("Subtitles", "game.subtitles", Applies::kAtOnce, &c.restart);
        Section("HUD");  // [menus-native] 2026-12-01 brodisp
        const char* v[] = {"16:9", "4:3", "edges"};
        const char* n[] = {"Within 16:9", "Within 4:3", "Screen edges"};
        c.dirty |= f2::Choice("HUD area", "display.hud_safe_area", v, n, 3, Applies::kAtOnce, &c.restart);
        Help("Where the HUD sits: inside the screen's middle 16:9 part, inside its middle 4:3 part, or out at the "
             "edges of the screen.");
      }),
      {L::ui::kThisWindow, [&look](f2::PageContext& c) {
         Section("Look");  // Call of Duty 3's heading
         size_t count = 0;
         const f2::Theme* themes = f2::Themes(&count);
         const f2::Theme& chosen = f2::CurrentTheme();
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
         c.dirty |= f2::DrawColorRows();  // [menus-native] f2colors
         Help(f2::kColorsHelp);
         {
           const char* v[] = {"14", "16", "18", "20", "24"};
           const char* n[] = {"Small", "Normal", "Large", "Larger", "Largest"};
           c.dirty |= f2::Choice("Text size", look.text_size_name, v, n, 5, Applies::kAtOnce, &c.restart);
         }
         {  // [menus-native] 2026-12-07 f2parity: in percent, 60 to 100, as Call of Duty 3
           float opacity = static_cast<float>(f2::GetDouble(look.opacity_name, 0.94)) * 100.0f;
           if (ImGui::SliderFloat("Window opacity", &opacity, 60.0f, 100.0f, "%.0f%%", ImGuiSliderFlags_AlwaysClamp)) {
             rex::cvar::SetFlagByName(look.opacity_name, std::to_string(opacity / 100.0f));
             c.dirty = true;
           }
         }
         Help("Lower it to see the game behind this window while you change settings.");
         // [menus-native] 2026-12-07 f2nohold: no controller hold to open it, as in Call of Duty 3
       }},
  });
}

// ------------------------------------------------------------------------------------------------ DVARS
struct DvarsPage {
  char filter[64] = {};
  bool changed_only = false;
} g_dvars;

bool NameMatches(const char* name, const char* filter) {
  if (!filter[0]) return true;
  const size_t n = std::strlen(filter);
  for (const char* p = name; *p; ++p) {
    size_t i = 0;
    while (i < n && p[i] && std::tolower(static_cast<unsigned char>(p[i])) ==
                                std::tolower(static_cast<unsigned char>(filter[i])))
      ++i;
    if (i == n) return true;
  }
  return false;
}

// [menus-native] 2026-12-07 f2cheat: Call of Duty 3's CONSOLE > Saved settings (owner: "Saved settings, like CoD3").
// Only the game's ARCHIVE (profile) cvars that aren't cheats or read-only; a cheat is changed only by the game's own
// console with sv_cheats 1, never from F2.
bool SavedSetting(const bro_cvar& cv) {
  return (cv.flags & BRO_CVAR_ARCHIVE) && !(cv.flags & BRO_CVAR_CHEAT) && !bro_game_cvar_read_only(cv.flags);
}

void DrawDvars(f2::PageContext& c) {
  const int count = bro_game_cvars_count();
  Help("The game's own settings that it keeps in your profile. A change goes in at once (a \"next level\" one when "
       "the level starts again) and is kept in bro.toml. Cheat settings aren't listed and F2 never changes them.");
  if (count == 0) {
    Help("The game hasn't made its settings yet.");
    return;
  }
  ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.5f);
  ImGui::InputTextWithHint("##dvar_filter", "Find (part of a name)", g_dvars.filter, sizeof(g_dvars.filter));
  ImGui::SameLine();
  ImGui::Checkbox("Changed only", &g_dvars.changed_only);

  std::vector<std::pair<std::string, int>> list;
  for (int i = 0; i < count; ++i) {
    bro_cvar cv;
    if (!bro_game_cvar_at(i, &cv) || !SavedSetting(cv) || !NameMatches(cv.name, g_dvars.filter)) continue;
    if (g_dvars.changed_only && std::strcmp(cv.value, cv.reset) == 0 && !cv.latched) continue;
    list.emplace_back(cv.name, i);
  }
  std::sort(list.begin(), list.end(), [](const auto& a, const auto& b) {
    return std::lexicographical_compare(a.first.begin(), a.first.end(), b.first.begin(), b.first.end(),
                                        [](char x, char y) {
                                          return std::tolower(static_cast<unsigned char>(x)) <
                                                 std::tolower(static_cast<unsigned char>(y));
                                        });
  });
  if (ImGui::BeginTable("##saved_settings", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
    ImGui::TableSetupColumn("Setting", ImGuiTableColumnFlags_WidthStretch, 0.40f);
    ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthStretch, 0.44f);
    ImGui::TableSetupColumn("##default", ImGuiTableColumnFlags_WidthStretch, 0.16f);
    for (const auto& [name, index] : list) {
      bro_cvar cv;
      if (!bro_game_cvar_at(index, &cv)) continue;
      const DvarRow* row = bro_f2::FindDvarRow(name.c_str());
      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted(name.c_str());  // the console name is the point of this list (F2-LAYOUT.md)
      if (ImGui::IsItemHovered()) {
        std::string tip;
        if (row) tip = std::string(row->label) + " (" + row->page + ")\n";
        tip += "Default: \"" + std::string(cv.reset) + "\"";
        if (cv.latched) tip += "\nAt the next level: \"" + std::string(cv.latched) + "\"";
        ImGui::SetTooltip("%s", tip.c_str());
      }
      ImGui::TableSetColumnIndex(1);
      ImGui::SetNextItemWidth(-1.0f);
      c.dirty |= f2::TextRow("##value", name.c_str(), &c.restart);
      ImGui::TableSetColumnIndex(2);
      if (std::strcmp(cv.value, cv.reset) != 0) {
        ImGui::PushID(name.c_str());
        if (ImGui::SmallButton("Default")) {
          bro_game_cvar_set(name.c_str(), cv.reset);
          c.dirty = true;
          if (cv.flags & BRO_CVAR_LATCH) c.restart = true;
        }
        ImGui::PopID();
      }
    }
    ImGui::EndTable();
  }
  ImGui::Spacing();
  if (ImGui::Button("Reset saved settings to defaults")) {
    for (int i = 0; i < count; ++i) {
      bro_cvar cv;
      if (!bro_game_cvar_at(i, &cv) || !SavedSetting(cv) || std::strcmp(cv.value, cv.reset) == 0) continue;
      bro_game_cvar_set(cv.name, cv.reset);
      c.dirty = true;
      if (cv.flags & BRO_CVAR_LATCH) c.restart = true;
    }
  }
}

// ------------------------------------------------------------------------------------------------ CONSOLE
f2::ConsolePage g_console;

void DrawConsole(f2::PageContext& c) {
  Help("Lines for the game's own command buffer: set <name> <value>, reset <name>, toggle <name>, cvarlist, ... "
       "The game answers in its log.");
  // [waw-decomp/bro1] 2026-11-25 the shared CONSOLE tabs (Console, Logs: the Screenshots row) instead of the page alone
  // [acct2-main] 2026-11-28 and the DVARS page as its last subtab (Call of Duty 3 keeps such lists under CONSOLE)
  c.dirty |= f2::DrawConsoleTabs(
      g_console,
      [](const std::string& line) {
        f2::ConsoleLog::Get().Add(0, "] " + line);
        bro_game_command(line.c_str());
      },
      &c.restart,
      [&c]() {
        DrawDvars(c);
        return false;  // DrawDvars marks the page itself
      });
}

// [menus-native] 2026-12-07 f2add23: the shared CROSSHAIR page (f2::xhair, add23's hooks in bro_xhair.cpp). The game's
// own switch (game.crosshair, the profile's) is its game row, as Call of Duty 3's Show crosshair is.
// No page Reset, as in Call of Duty 3: the page has its own "Reset this crosshair".
void DrawCrosshair(f2::PageContext& c) {
  bro_xhair_frame();  // the storage bound, and any change made elsewhere taken in
  static int selected = 0;
  if (f2::xhair::DrawPage(&selected, [&c]() {
        return f2::Check("Show crosshair", "game.crosshair", Applies::kAtOnce, &c.restart);
      }))
    c.dirty = true;
}

struct Page {
  const char* label;
  void (*draw)(f2::PageContext&);
};
// [acct2-main] 2026-11-28 the shared names and order (f2/f2_layout.h); Big Red One has no LANGUAGE
// settings yet ([menus-native] 2026-11-30: SOUND added; [menus-native] 2026-12-07 f2add23: CROSSHAIR added).
const Page kPages[] = {
    {f2::layout::kVideo, DrawVideo},         {f2::layout::kSound, DrawSound},
    {f2::layout::kGame, DrawGame},           {f2::layout::kCrosshair, DrawCrosshair},
    {f2::layout::kControls, DrawControls},   {f2::layout::kInterface, DrawInterface},
    {f2::layout::kConsole, DrawConsole},
};

// ------------------------------------------------------------------------------------------------ the window
void Save() {
  std::string error;
  g_status = bro_f2::Save(&error) ? "Saved to bro.toml" : error;
  g_page.dirty = false;
}

void SaveAtExit() {
  if (g_page.dirty) Save();
}

// False once its close box was clicked.
bool DrawWindow() {
  // [menus-native] 2026-12-01 Call of Duty 3's frame, shared (f2::DrawWindowFrame, f2_rows.cpp): bold tabs that scroll,
  // its Save row, its size; this game's own colors through the theme.
  static f2::WindowPage pages[std::size(kPages)];
  for (size_t i = 0; i < std::size(kPages); ++i) pages[i] = {kPages[i].label, kPages[i].draw};
  static int current = 0;
  const int count = static_cast<int>(std::size(kPages));
  if (const int step = g_pad.TakePageStep()) g_wanted_tab = ((current + step) % count + count) % count;
  f2::WindowFrame frame;
  frame.title = "CALL OF DUTY 2: BIG RED ONE  \xC2\xB7  SETTINGS###bro_settings";
  frame.pages = pages;
  frame.page_count = count;
  frame.wanted_page = g_wanted_tab;
  frame.context = &g_page;
  frame.status = g_status.c_str();
  frame.hint = "";  // [menus-native] 2026-12-07 f2nohold: Call of Duty 3's window shows no closing line
  const f2::WindowResult r = f2::DrawWindowFrame(frame);
  g_wanted_tab = -1;
  if (r.page >= 0) current = r.page;
  if (r.save) Save();
  return r.keep_open;
}

// ------------------------------------------------------------------------------------------------ open and close
void SetOpen(bool open) {
  if (open == g_open) return;
  g_open = open;
  // The pointer: shown while the window is open; the game's mouse look (relative mode) again after, as the port
  // has it while its window has the focus. The motion made meanwhile is dropped, so the view doesn't jump.
  const char* look = std::getenv("BRO_MOUSE_LOOK");
  const bool focused = g_window && (SDL_GetWindowFlags(g_window) & SDL_WINDOW_INPUT_FOCUS);
  if (g_window) bro_set_mouse_look(g_window, !open && focused && !(look && look[0] == '0'));
  float dx, dy;
  SDL_GetRelativeMouseState(&dx, &dy);
  if (!open && g_page.dirty) Save();  // closing saves, as in every other game
  std::fprintf(stderr, "[f2] window %s\n", open ? "open" : "closed");
}

// ------------------------------------------------------------------------------------------------ the mouse
// [f2-menus] 2026-11-11 (owner 04:40 "Please help with BRo"; 03:24 "just so we are clear FPS cannot affect mouse
// input."): the in-game acceleration, the sensitivity randomizer and the sensitivity scales (f2/f2_accel.h, the
// other games' file) for Big Red One. bro_pad.c reads the mouse once each time the game asks for its controls
// (SDL_GetRelativeMouseState): a sum, with no timing in it. The same motion is in SDL's queue event by event, each
// with the time it was made, until the port drops the queue at the end of check_quit(). So bro_f2_events puts every
// motion event through f2::accel with the event's own spacing and age, and keeps what the curve and the randomizer
// ADDED to those counts for bro_pad.c's next read (bro_f2_mouse). The frame rate only decides how many events are
// taken at a time, never what each one becomes. Nothing is taken out of the read itself: an event missed here only
// misses its addition.
float g_mouse_add_x = 0.0f, g_mouse_add_y = 0.0f;  // added by the curve and the randomizer, not yet handed over
Uint64 g_mouse_last_ns = 0;                          // the last motion event's time (SDL's clock, nanoseconds)
// [waw-decomp/bro1] 2026-12-01 (proof/MOUSE-HZ.md) bro_pad.c's SDL event filter hands each motion event over here as
// it is made (bro_f2_motion_event: on SDL's event thread, which is the raw input thread on Windows), so the queue
// is no longer read: the per-frame peek took at most 1,024 events (an 8 kHz mouse below 7.8 fps, 16 kHz below
// 15.6 fps: the rest went without the curve). Events with one time are still one motion (the group is finished by
// the next event's time, or by the read). g_mouse_add_* and the group are under g_mouse_mutex: they were read and
// cleared by the pad poll's thread while check_quit's thread added to them, so an addition could be lost.
std::mutex g_mouse_mutex;
std::atomic<bool> g_events_fed{false};   // the filter hands events over (else the per-frame peek, as before)
std::atomic<bool> g_reading{false};      // the game reads the mouse (set each frame by TakeMouseMotion)
Uint64 g_group_at = 0;                   // the motion event group not yet put through the curve: its time
float g_group_dx = 0.0f, g_group_dy = 0.0f;
// [waw-decomp/bro1] 2026-12-07 g_mouse_mutex held for a scope, as std::lock_guard, with the stall watchdog's note
// [waw-decomp/bro1] 2026-12-07 (bro_debug.h): who waits for it, who holds it and from which line (only while the
// [waw-decomp/bro1] 2026-12-07 watchdog is on)
struct MouseLock {                                                                  // [waw-decomp/bro1] 2026-12-07
  explicit MouseLock(int line) {                                                    // [waw-decomp/bro1] 2026-12-07
    if (bro_stall_on) bro_stall_lock_wait(BRO_LOCK_F2_MOUSE, __FILE__, line);       // [waw-decomp/bro1] 2026-12-07
    g_mouse_mutex.lock();                                                           // [waw-decomp/bro1] 2026-12-07
    if (bro_stall_on) bro_stall_lock_taken(BRO_LOCK_F2_MOUSE, __FILE__, line);      // [waw-decomp/bro1] 2026-12-07
  }                                                                                 // [waw-decomp/bro1] 2026-12-07
  ~MouseLock() {                                                                    // [waw-decomp/bro1] 2026-12-07
    if (bro_stall_on) bro_stall_lock_freed(BRO_LOCK_F2_MOUSE);                      // [waw-decomp/bro1] 2026-12-07
    g_mouse_mutex.unlock();                                                         // [waw-decomp/bro1] 2026-12-07
  }                                                                                 // [waw-decomp/bro1] 2026-12-07
  MouseLock(const MouseLock&) = delete;                                             // [waw-decomp/bro1] 2026-12-07
  MouseLock& operator=(const MouseLock&) = delete;                                  // [waw-decomp/bro1] 2026-12-07
};                                                                                  // [waw-decomp/bro1] 2026-12-07

// BRO_MOUSE_EVENTS=<dx>,<dy>,<a second>: a test mouse for runs without one: that motion that many times a second by
// the clock, whatever the frame rate, each one put through f2::accel as a real event is, and handed to bro_pad.c
// whole. The log gets the counts handed over in every second or so (counts a second); and with BRO_MOUSE_TEST=0,0
// (bro_pad.c's own log of the view angles every 120 reads) it has, for the same reads, the counts handed over so
// far: degrees a count.
bool g_test_mouse = false;
float g_test_dx = 0.0f, g_test_dy = 0.0f;
double g_test_period_ns = 0.0, g_test_next_ns = 0.0;
float g_test_x = 0.0f, g_test_y = 0.0f;  // made, not yet handed over
double g_handed_x = 0.0, g_handed_y = 0.0;
unsigned g_mouse_reads = 0;
Uint64 g_mouse_first_ns = 0;
Uint64 g_window_ns = 0;  // the log's current second or so: its start, its reads and its counts
unsigned g_window_reads = 0;
double g_window_x = 0.0, g_window_y = 0.0;

void ReadTestMouse() {
  const char* text = std::getenv("BRO_MOUSE_EVENTS");
  float hz = 0.0f;
  if (!text || std::sscanf(text, "%f,%f,%f", &g_test_dx, &g_test_dy, &hz) != 3 || !(hz > 0.0f)) return;
  g_test_mouse = true;
  g_test_period_ns = 1.0e9 / hz;
  std::fprintf(stderr, "[f2] test mouse: %g,%g counts %g times a second\n", double(g_test_dx), double(g_test_dy),
               double(hz));
}

double AgeMs(Uint64 now_ns, double at_ns) {
  const double age = (double(now_ns) - at_ns) / 1.0e6;
  return age > 0.0 ? age : 0.0;
}

// [waw-decomp/bro1] 2026-12-01 one group of motion events (one time) through the curve; under g_mouse_mutex
void ApplyGroup(Uint64 at, float dx, float dy, Uint64 now) {
  const double ms = g_mouse_last_ns && at > g_mouse_last_ns ? double(at - g_mouse_last_ns) / 1.0e6 : 0.0;
  g_mouse_last_ns = at;
  float ax = dx, ay = dy;
  f2::accel::ApplyAged(&ax, &ay, ms, AgeMs(now, double(at)));
  g_mouse_add_x += ax - dx;
  g_mouse_add_y += ay - dy;
}

// [waw-decomp/bro1] 2026-12-01 the group waiting for its last event, finished (a read, or the mouse let go)
void FinishGroup(Uint64 now) {
  if (g_group_at && g_reading.load(std::memory_order_relaxed)) ApplyGroup(g_group_at, g_group_dx, g_group_dy, now);
  g_group_at = 0;
  g_group_dx = g_group_dy = 0.0f;
}

void TakeMouseMotion() {
  static SDL_Event events[1024];  // a frame's worth of an 8000 Hz mouse down to 8 frames a second
  const bool fed = g_events_fed.load(std::memory_order_relaxed);
  // [waw-decomp/bro1] 2026-12-01 with the filter the events are already through the curve: nothing to peek
  const int n = fed ? 0 : SDL_PeepEvents(events, 1024, SDL_PEEKEVENT, SDL_EVENT_MOUSE_MOTION,
                                         SDL_EVENT_MOUSE_MOTION);
  const Uint64 now = SDL_GetTicksNS();
  // [waw-decomp/bro1] 2026-12-01 BRO_MOUSE_HZ_TEST (bro_pad.c) holds the mouse in runs whose window is never
  // focused: the curve then runs on its events as on a held mouse's
  static const bool hz_test = std::getenv("BRO_MOUSE_HZ_TEST") != nullptr;
  const bool reading = !(g_open || !g_window || !(hz_test || bro_mouse_look(g_window)));
  MouseLock lock(__LINE__);                                                         // [waw-decomp/bro1] 2026-12-07
  g_reading.store(reading, std::memory_order_relaxed);
  if (!reading) {
    g_mouse_add_x = g_mouse_add_y = 0.0f;  // the game isn't reading the mouse: nothing to add to
    g_mouse_last_ns = 0;
    g_group_at = 0;
    g_group_dx = g_group_dy = 0.0f;
  } else {
    for (int i = 0; i < n;) {
      // Events with one time (a mouse faster than the clock they are stamped with) are one motion.
      const Uint64 at = events[i].motion.timestamp;
      float dx = 0.0f, dy = 0.0f;
      for (; i < n && events[i].motion.timestamp == at; ++i) {
        dx += events[i].motion.xrel;
        dy += events[i].motion.yrel;
      }
      const double ms = g_mouse_last_ns && at > g_mouse_last_ns ? double(at - g_mouse_last_ns) / 1.0e6 : 0.0;
      g_mouse_last_ns = at;
      float ax = dx, ay = dy;
      f2::accel::ApplyAged(&ax, &ay, ms, AgeMs(now, double(at)));
      g_mouse_add_x += ax - dx;
      g_mouse_add_y += ay - dy;
    }
  }
  if (!g_test_mouse) return;
  // (still under g_mouse_mutex: g_test_x/_y are read by the pad poll too)
  if (g_open || g_test_next_ns == 0.0 || double(now) - g_test_next_ns > 1.0e9) g_test_next_ns = double(now);
  if (g_open) return;
  for (; g_test_next_ns <= double(now); g_test_next_ns += g_test_period_ns) {
    float ax = g_test_dx, ay = g_test_dy;
    f2::accel::ApplyAged(&ax, &ay, g_test_period_ns / 1.0e6, AgeMs(now, g_test_next_ns));
    g_test_x += ax;
    g_test_y += ay;
  }
}

// ------------------------------------------------------------------------------------------------ Vulkan
VkDescriptorPool g_pool = VK_NULL_HANDLE;
VkRenderPass g_pass = VK_NULL_HANDLE;
VkFramebuffer g_framebuffer = VK_NULL_HANDLE;
VkImageView g_framebuffer_view = VK_NULL_HANDLE;
struct ngl_vk_backend g_vk{};

// ngl_vk opens the system's Vulkan loader when it starts (ngl_vk_functions.h) rather than linking to it, so the port
// has no vk* symbols to link to: this file's few functions, and ImGui's backend's (IMGUI_IMPL_VULKAN_NO_PROTOTYPES),
// are looked up the same way, through the loader SDL opened for the port's Vulkan window, on ngl_vk's instance.
PFN_vkGetInstanceProcAddr g_get_proc = nullptr;
PFN_vkCreateRenderPass vkCreateRenderPass = nullptr;
PFN_vkCreateFramebuffer vkCreateFramebuffer = nullptr;
PFN_vkDestroyFramebuffer vkDestroyFramebuffer = nullptr;
PFN_vkCreateDescriptorPool vkCreateDescriptorPool = nullptr;
PFN_vkCmdBeginRenderPass vkCmdBeginRenderPass = nullptr;
PFN_vkCmdEndRenderPass vkCmdEndRenderPass = nullptr;

PFN_vkVoidFunction VulkanFunction(const char* name, void*) {
  return g_get_proc ? g_get_proc(g_vk.instance, name) : nullptr;
}

template <typename T>
bool Load(T& fn, const char* name) {
  fn = reinterpret_cast<T>(VulkanFunction(name, nullptr));
  if (!fn) std::fprintf(stderr, "[f2] Vulkan has no %s: the F2 window is off\n", name);
  return fn != nullptr;
}

bool LoadVulkan() {
  g_get_proc = reinterpret_cast<PFN_vkGetInstanceProcAddr>(SDL_Vulkan_GetVkGetInstanceProcAddr());
#if defined(_WIN32)
  // [acct2-ocr] 2026-11-12: the SDK's Windows SDL3 is built without Vulkan, so it opens no loader (bro/README.md);
  // ngl_vk has opened vulkan-1.dll itself by now (ngl_vk_functions.h) and the instance is ngl_vk's, so the loader's
  // own vkGetInstanceProcAddr serves. SDL_LoadObject on a DLL already loaded only adds a reference.
  if (!g_get_proc) {                                                                              // [acct2-ocr]
    if (SDL_SharedObject* loader = SDL_LoadObject("vulkan-1.dll"))                               // [acct2-ocr]
      g_get_proc = reinterpret_cast<PFN_vkGetInstanceProcAddr>(SDL_LoadFunction(loader, "vkGetInstanceProcAddr"));
    if (g_get_proc) std::fprintf(stderr, "[f2] Vulkan functions from vulkan-1.dll (SDL has no Vulkan loader)\n");
  }                                                                                               // [acct2-ocr]
#endif
  if (!g_get_proc) {
    std::fprintf(stderr, "[f2] SDL has no Vulkan loader open (%s): the F2 window is off\n", SDL_GetError());
    return false;
  }
  if (!Load(vkCreateRenderPass, "vkCreateRenderPass") || !Load(vkCreateFramebuffer, "vkCreateFramebuffer") ||
      !Load(vkDestroyFramebuffer, "vkDestroyFramebuffer") || !Load(vkCreateDescriptorPool, "vkCreateDescriptorPool") ||
      !Load(vkCmdBeginRenderPass, "vkCmdBeginRenderPass") || !Load(vkCmdEndRenderPass, "vkCmdEndRenderPass"))
    return false;
  if (!ImGui_ImplVulkan_LoadFunctions(VK_API_VERSION_1_0, VulkanFunction, nullptr)) {
    std::fprintf(stderr, "[f2] ImGui's Vulkan backend is missing a Vulkan function: the F2 window is off\n");
    return false;
  }
  return true;
}

bool MakeFramebuffer() {
  if (g_framebuffer) vkDestroyFramebuffer(g_vk.device, g_framebuffer, nullptr);
  VkFramebufferCreateInfo fb{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
  fb.renderPass = g_pass;
  fb.attachmentCount = 1;
  fb.pAttachments = &g_vk.target_view;
  fb.width = g_vk.width;
  fb.height = g_vk.height;
  fb.layers = 1;
  g_framebuffer_view = g_vk.target_view;
  return vkCreateFramebuffer(g_vk.device, &fb, nullptr, &g_framebuffer) == VK_SUCCESS;
}

// The pass that draws over the target: it keeps what the game drew (load), in the layout ngl_vk leaves the target in
// when it calls the overlay (TRANSFER_SRC_OPTIMAL), and leaves it so for ngl_vk's copies.
bool MakePass() {
  VkAttachmentDescription color{};
  color.format = g_vk.target_format;
  color.samples = VK_SAMPLE_COUNT_1_BIT;
  color.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
  color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
  color.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
  color.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
  color.initialLayout = g_vk.target_layout_at_end;
  color.finalLayout = g_vk.target_layout_at_end;
  VkAttachmentReference ref{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
  VkSubpassDescription sub{};
  sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
  sub.colorAttachmentCount = 1;
  sub.pColorAttachments = &ref;
  VkSubpassDependency deps[2]{};
  deps[0].srcSubpass = VK_SUBPASS_EXTERNAL;  // after ngl_vk's last pass and copies
  deps[0].dstSubpass = 0;
  deps[0].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT;
  deps[0].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT;
  deps[0].dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
  deps[0].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
  deps[1].srcSubpass = 0;  // before ngl_vk's copies out
  deps[1].dstSubpass = VK_SUBPASS_EXTERNAL;
  deps[1].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
  deps[1].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
  deps[1].dstStageMask = VK_PIPELINE_STAGE_TRANSFER_BIT;
  deps[1].dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
  VkRenderPassCreateInfo info{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
  info.attachmentCount = 1;
  info.pAttachments = &color;
  info.subpassCount = 1;
  info.pSubpasses = &sub;
  info.dependencyCount = 2;
  info.pDependencies = deps;
  return vkCreateRenderPass(g_vk.device, &info, nullptr, &g_pass) == VK_SUCCESS && MakeFramebuffer();
}

void DrawOverlay(VkCommandBuffer commands, void*) {
  ImDrawData* data = ImGui::GetDrawData();
  if (!g_ready || !data || data->CmdListsCount == 0) return;  // closed: nothing recorded, nothing spent
  if (bro_screenshot_this_frame()) return;  // [waw-decomp/bro1] a screenshot's frame: the game's picture alone
  struct ngl_vk_backend now{};
  if (ngl_vk_backend(&now) == 0 && (now.target_view != g_framebuffer_view || now.width != g_vk.width ||
                                    now.height != g_vk.height)) {
    g_vk = now;  // the target was made again (a new size)
    if (!MakeFramebuffer()) return;
  }
  VkRenderPassBeginInfo begin{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
  begin.renderPass = g_pass;
  begin.framebuffer = g_framebuffer;
  begin.renderArea.extent = {g_vk.width, g_vk.height};
  vkCmdBeginRenderPass(commands, &begin, VK_SUBPASS_CONTENTS_INLINE);
  ImGui_ImplVulkan_RenderDrawData(data, commands);
  vkCmdEndRenderPass(commands);
}

// Where the window's pointer is in the target's pixels (ngl_vk fits the target into the window, centered).
bool PointerInTarget(float* x, float* y) {
  int ww = 0, wh = 0, pw = 0, ph = 0;
  float mx = 0, my = 0;
  if (!g_window || !SDL_GetWindowSize(g_window, &ww, &wh) || !SDL_GetWindowSizeInPixels(g_window, &pw, &ph) ||
      ww <= 0 || wh <= 0 || pw <= 0 || ph <= 0)
    return false;
  SDL_GetMouseState(&mx, &my);
  const float density_x = static_cast<float>(pw) / static_cast<float>(ww);
  const float density_y = static_cast<float>(ph) / static_cast<float>(wh);
  const float scale = std::min(static_cast<float>(pw) / static_cast<float>(g_vk.width),
                               static_cast<float>(ph) / static_cast<float>(g_vk.height));
  const float left = (static_cast<float>(pw) - static_cast<float>(g_vk.width) * scale) * 0.5f;
  const float top = (static_cast<float>(ph) - static_cast<float>(g_vk.height) * scale) * 0.5f;
  *x = (mx * density_x - left) / scale;
  *y = (my * density_y - top) / scale;
  return true;
}

// A test run's steps, from BRO_F2_TEST: "<seconds>:<step>|...", the seconds from the window's first frame. Steps:
// open, close, page <LABEL>, set <name> <value> (as a row would), save, console <line>. Each runs once, in order.
// Also print <name>, count, and watch / snap / diff (below).
struct TestStep {
  double seconds;
  std::string action;
};
std::vector<TestStep> g_test;
std::string g_test_shot;  // [waw-decomp/bro1] 2026-12-01 a "shot <name>" step not yet taken by ngl_present.c
size_t g_test_next = 0;
Uint64 g_first_ms = 0;

// Test steps that find where the game keeps what a command changes: "watch <hex address> <hex bytes>" adds a
// stretch of the game's memory to the watched ones, "snap" remembers them all as they are now, and "diff <label>"
// prints the words that differ from what was remembered (the first 16).
struct Watched {
  uint32_t address;
  std::vector<uint32_t> words;
};
std::vector<Watched> g_watched;

void SnapWatched() {
  for (Watched& w : g_watched)
    for (size_t i = 0; i < w.words.size(); ++i) w.words[i] = bro_game_peek32(w.address + static_cast<uint32_t>(i) * 4);
}

void DiffWatched(const char* label) {
  int shown = 0, changed = 0;
  std::string line;
  for (const Watched& w : g_watched) {
    for (size_t i = 0; i < w.words.size(); ++i) {
      const uint32_t at = w.address + static_cast<uint32_t>(i) * 4, now = bro_game_peek32(at);
      if (now == w.words[i]) continue;
      ++changed;
      if (shown++ < 16) {
        char text[64];
        std::snprintf(text, sizeof text, " %08X:%X>%X", at, w.words[i], now);
        line += text;
      }
    }
  }
  std::fprintf(stderr, "[f2] test: diff %s: %d word(s)%s\n", label, changed, line.c_str());
}

// [waw-decomp/bro1] 2026-12-07 the "cvardump" test step: index, name, raw flags, flag names, default, value, latched,
// and where F2 shows it (its own row "PAGE/Subtab", else the CONSOLE > DVARS list's group, which lists every cvar).
void DumpCvars(const std::string& path) {
  static const struct { uint32_t bit; const char* name; } kFlags[] = {
      {BRO_CVAR_ARCHIVE, "ARCHIVE"}, {BRO_CVAR_USERINFO, "USERINFO"}, {BRO_CVAR_SERVERINFO, "SERVERINFO"},
      {BRO_CVAR_SYSTEMINFO, "SYSTEMINFO"}, {BRO_CVAR_INIT, "INIT"}, {BRO_CVAR_LATCH, "LATCH"},
      {BRO_CVAR_ROM, "ROM"}, {BRO_CVAR_USER_CREATED, "USER_CREATED"}, {BRO_CVAR_TEMP, "TEMP"},
      {BRO_CVAR_CHEAT, "CHEAT"},
  };
  FILE* f = bro_fopen_utf8(path.c_str(), "w");  // [waw-decomp/bro1] 2026-12-07 a UTF-8 path (std::fopen: ANSI)
  if (!f) {
    std::fprintf(stderr, "[f2] test: cvardump: can't write %s: %s\n", path.c_str(),  // [waw-decomp/bro1] 2026-12-07
                 bro_path_error());                                                // [waw-decomp/bro1] 2026-12-07
    return;
  }
  size_t groups = 0;
  const char* const* group_names = bro_f2::DvarGroups(&groups);
  std::fprintf(f, "index\tname\tflags_hex\tflags\tdefault\tvalue\tlatched\tf2_row\tf2_dvars_group\n");
  const int count = bro_game_cvars_count();
  int cheats = 0, rows = 0;
  for (int i = 0; i < count; ++i) {
    bro_cvar cv;
    if (!bro_game_cvar_at(i, &cv) || !cv.name) continue;
    std::string names;
    for (const auto& fl : kFlags)
      if (cv.flags & fl.bit) names += (names.empty() ? "" : ",") + std::string(fl.name);
    if (const uint32_t other = cv.flags & ~0x3FFu) {
      char t[24];
      std::snprintf(t, sizeof t, "%s0x%X", names.empty() ? "" : ",", other);
      names += t;
    }
    const bro_f2::DvarRow* row = bro_f2::FindDvarRow(cv.name);
    const size_t g = bro_f2::GroupOf(cv.name);
    cheats += (cv.flags & BRO_CVAR_CHEAT) != 0;
    rows += row != nullptr;
    std::fprintf(f, "%d\t%s\t0x%04X\t%s\t%s\t%s\t%s\t%s\t%s\n", i, cv.name, cv.flags, names.c_str(),
                 cv.reset ? cv.reset : "", cv.value ? cv.value : "", cv.latched ? cv.latched : "",
                 row ? row->page : "", g < groups ? group_names[g] : "");
  }
  std::fclose(f);
  std::fprintf(stderr, "[f2] test: cvardump: %d cvars (%d CHEAT, %d with an F2 row) to %s\n", count, cheats, rows,
               path.c_str());
}

void ReadTest() {
  const char* text = bro_getenv_utf8("BRO_F2_TEST");  // [waw-decomp/bro1] 2026-12-07 UTF-8: cvardump's path
  if (!text || !*text) return;
  std::string all(text);
  size_t at = 0;
  while (at <= all.size()) {
    const size_t bar = all.find('|', at);
    const std::string step = all.substr(at, bar == std::string::npos ? std::string::npos : bar - at);
    const size_t colon = step.find(':');
    if (colon != std::string::npos) g_test.push_back({std::atof(step.substr(0, colon).c_str()), step.substr(colon + 1)});
    if (bar == std::string::npos) break;
    at = bar + 1;
  }
  std::fprintf(stderr, "[f2] test: %zu steps\n", g_test.size());
}

void RunTest() {
  if (g_test_next >= g_test.size()) return;
  const double seconds = static_cast<double>(SDL_GetTicks() - g_first_ms) / 1000.0;
  while (g_test_next < g_test.size() && seconds >= g_test[g_test_next].seconds) {
    const std::string& a = g_test[g_test_next++].action;
    std::fprintf(stderr, "[f2] test %.1f s: %s\n", seconds, a.c_str());
    if (a == "open") SetOpen(true);
    else if (a == "close") SetOpen(false);
    else if (a == "save") Save();
    else if (a == "screenshot") bro_screenshot_request();  // [waw-decomp/bro1] as the Logs row's button does
    // [waw-decomp/bro1] 2026-12-01 every subtab's picture: "subtab <n>" (the n-th shown, from 0), "scroll <0..1>",
    // "shot <name>" (that frame saved with the window, BRO_VK_DUMP_PATH; ngl_present.c logs name and frame)
    else if (a.rfind("subtab ", 0) == 0) {
      f2::TestSelectSubTab(std::atoi(a.c_str() + 7));
      std::fprintf(stderr, "[f2] test: the page shows %d subtabs\n", f2::TestSubTabCount());
    } else if (a.rfind("scroll ", 0) == 0) f2::TestScrollPage(static_cast<float>(std::atof(a.c_str() + 7)));
    else if (a.rfind("shot ", 0) == 0) g_test_shot = a.substr(5);
    // [waw-decomp/bro1] 2026-12-07 "cvardump <path>": every cvar the game has made, as a TSV (menus thread: which
    // dvars the F2 window shows are cheat-protected). Flag names from bro_game_cvars.h (DVARS.md's, Quake III's).
    else if (a.rfind("cvardump ", 0) == 0) DumpCvars(a.substr(9));
    else if (a == "savedcount") {  // [waw-decomp/bro1] 2026-12-07 f2cheat run 5: what CONSOLE > Saved settings lists
      int n = 0, all = bro_game_cvars_count();
      for (int i = 0; i < all; ++i) {
        bro_cvar cv;
        n += bro_game_cvar_at(i, &cv) && SavedSetting(cv);
      }
      std::fprintf(stderr, "[f2] test: savedcount: %d of %d cvars listed under Saved settings\n", n, all);
    }
    else if (a.rfind("page ", 0) == 0) {
      for (int i = 0; i < static_cast<int>(std::size(kPages)); ++i)
        if (a.substr(5) == kPages[i].label) g_wanted_tab = i;
    } else if (a.rfind("set ", 0) == 0) {
      const size_t space = a.find(' ', 4);
      if (space != std::string::npos) {
        const std::string name = a.substr(4, space - 4), value = a.substr(space + 1);
        const bool ok = rex::cvar::SetFlagByName(name, value);
        g_page.dirty |= ok;
        std::fprintf(stderr, "[f2] test: set %s \"%s\" %s\n", name.c_str(), value.c_str(), ok ? "ok" : "refused");
      }
    } else if (a.rfind("console ", 0) == 0) {
      f2::ConsoleLog::Get().Add(0, "] " + a.substr(8));
      bro_game_command(a.c_str() + 8);
    } else if (a.rfind("print ", 0) == 0) {  // a cvar's value now, for the log
      bro_cvar cv;
      if (bro_game_cvar_find(a.c_str() + 6, &cv))
        std::fprintf(stderr, "[f2] test: %s = \"%s\" (default \"%s\", flags 0x%X)\n", cv.name, cv.value, cv.reset,
                     cv.flags);
      else
        std::fprintf(stderr, "[f2] test: %s isn't made yet\n", a.c_str() + 6);
    } else if (a.rfind("watch ", 0) == 0) {
      unsigned address = 0, bytes = 0;
      if (std::sscanf(a.c_str() + 6, "%x %x", &address, &bytes) == 2 && bytes > 0 && bytes <= 0x4000) {
        g_watched.push_back({address, std::vector<uint32_t>(bytes / 4)});
        SnapWatched();
      }
    } else if (a == "snap") {
      SnapWatched();
    } else if (a.rfind("diff", 0) == 0) {
      DiffWatched(a.size() > 5 ? a.c_str() + 5 : "");
    } else if (a.rfind("options", 0) == 0) {  // [menus-native] 2026-11-30 native Options
      std::fprintf(stderr, "[f2] test: %s %s\n", a.c_str(), bro::menus::TestStep(a) ? "ok" : "refused");
    } else if (a == "count") {
      std::fprintf(stderr, "[f2] test: the game has %d cvars\n", bro_game_cvars_count());
    }
  }
}

}  // namespace

// ------------------------------------------------------------------------------------------------ the C side
extern "C" int bro_f2_init(SDL_Window* window) {
  if (g_ready) return 0;
  if (!window || ngl_vk_backend(&g_vk) != 0 || !LoadVulkan()) return -1;
  g_window = window;
  bro_f2::SetWindow(window);
  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;  // the window's place isn't kept between runs
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
  f2::LookSettings look;
  look.theme_name = "interface.theme";
  look.theme = &bro_f2::ThemeStorage;
  look.text_size_name = "interface.text_size";
  look.text_size = &bro_f2::TextSizeStorage;
  look.opacity_name = "interface.opacity";
  look.opacity = &bro_f2::OpacityStorage;
  look.colors_name = "interface.colors";  // [menus-native] 2026-12-07 f2colors
  look.colors = &bro_f2::ColorsStorage;
  look.own_id = "bro";
  look.own_label = "Big Red One";
  look.own_description = "Big Red One's own colors, from its main menu.";
  look.own_colors = "000000,786F5D,8C3132,FFFBFF";  // empty until sampled: Call of Duty 3's meanwhile
  f2::SetLook(look);  // Big Red One's own colors are still to be read from its menus: Call of Duty 3's meanwhile
  io.Fonts->AddFontDefault();  // the fixed-width font f2_theme keeps as MonoFont, as the SDK adds it first
  f2::ConfigureFonts(io.Fonts);
  f2::ApplyTheme(ImGui::GetStyle());
  if (!ImGui_ImplSDL3_InitForVulkan(window)) return -1;
  VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 16};
  VkDescriptorPoolCreateInfo pool{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
  pool.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
  pool.maxSets = 16;
  pool.poolSizeCount = 1;
  pool.pPoolSizes = &size;
  if (vkCreateDescriptorPool(g_vk.device, &pool, nullptr, &g_pool) != VK_SUCCESS || !MakePass()) return -1;
  ImGui_ImplVulkan_InitInfo info{};
  info.ApiVersion = VK_API_VERSION_1_0;
  info.Instance = g_vk.instance;
  info.PhysicalDevice = g_vk.gpu;
  info.Device = g_vk.device;
  info.QueueFamily = g_vk.queue_family;
  info.Queue = g_vk.queue;  // used by the backend only to upload its font picture (BRO-F2.md: ngl_vk's own device)
  info.DescriptorPool = g_pool;
  info.MinImageCount = 2;
  info.ImageCount = 2;
  info.PipelineInfoMain.RenderPass = g_pass;
  info.PipelineInfoMain.Subpass = 0;
  info.PipelineInfoMain.MSAASamples = VK_SAMPLE_COUNT_1_BIT;
  if (!ImGui_ImplVulkan_Init(&info)) return -1;
  ngl_vk_set_overlay(DrawOverlay, nullptr);
  // [f2-menus] 2026-11-11 the mouse settings f2_accel.cpp makes itself, from bro.toml's [mouse]; Big Red One turns
  // 0.022 degrees a count at a sensitivity of 1 (bro_pad.c), with input.raw_mouse on.
  rex::cvar::shim::Load();
  f2::accel::SetSupported(true);
  f2::accel::SetGameSensitivity("input.mouse_sensitivity", "input.raw_mouse", 0.022, 0.01, 100.0);
  ReadTestMouse();
  ReadTest();
  // [waw-decomp/bro1] 2026-11-25 F2 > CONSOLE > Logs > "Take a screenshot": the next frame, as the window shows it
  f2::SetScreenshotHandler([] {
    bro_screenshot_request();
    return std::string("shot-<date>-<time>.png (next frame)");
  });
  std::atexit(SaveAtExit);
  g_ready = true;
  std::fprintf(stderr, "[f2] ready, drawn at %ux%u (F2)\n", g_vk.width,
               g_vk.height);
  return 0;
}

extern "C" void bro_f2_events(void) {
  if (!g_ready) return;
  // [f2-menus] 2026-11-11 the keys and the text, then the mouse's buttons and wheel: the mouse's motion is between
  // them in SDL's numbering and isn't wanted here (a fast mouse's motion alone could fill these 128 and push F2 out).
  SDL_Event events[128];
  int n = SDL_PeepEvents(events, 128, SDL_PEEKEVENT, SDL_EVENT_KEY_DOWN, SDL_EVENT_MOUSE_MOTION - 1);
  if (n < 0) n = 0;
  if (n < 128) {
    const int more =
        SDL_PeepEvents(events + n, 128 - n, SDL_PEEKEVENT, SDL_EVENT_MOUSE_BUTTON_DOWN, SDL_EVENT_MOUSE_WHEEL);
    if (more > 0) n += more;
  }
  for (int i = 0; i < n; ++i) {
    const SDL_Event& e = events[i];
    if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && e.key.key == SDLK_F2) {
      SetOpen(!g_open);
      continue;
    }
    if (!g_open) continue;
    if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_ESCAPE && !ImGui::GetIO().WantTextInput) {
      SetOpen(false);
      continue;
    }
    if (e.type == SDL_EVENT_MOUSE_MOTION) continue;  // the position is mapped into the target below
    ImGui_ImplSDL3_ProcessEvent(&e);
  }
  g_pad.Poll(false);  // [menus-native] 2026-12-07 f2nohold: the pad list and navigation only; no hold opens it
  // [menus-native] 2026-11-30 the native Options' keys (closed while F2 is open)
  bro::menus::Events(events, n, g_open);
  if (bro_game_cvars_take_adopted()) g_page.dirty = true;
  TakeMouseMotion();  // [f2-menus] 2026-11-11 before the port drops the queue

  ImGui_ImplVulkan_NewFrame();
  ImGui_ImplSDL3_NewFrame();
  ImGuiIO& io = ImGui::GetIO();
  io.DisplaySize = ImVec2(static_cast<float>(g_vk.width), static_cast<float>(g_vk.height));
  io.DisplayFramebufferScale = ImVec2(1.0f, 1.0f);
  // [menus-native] 2026-11-30 also the native Options' pointer (the target's pixels: ImGui's display)
  float x = -1.0f, y = -1.0f;
  const bool pointer = (g_open || bro::menus::Up()) && PointerInTarget(&x, &y);
  if (g_open && pointer) io.AddMousePosEvent(x, y);
  if (!g_first_ms) g_first_ms = SDL_GetTicks();
  RunTest();
  ImGui::NewFrame();
  {  // [waw-decomp/bro1] 2026-12-08 f2live: the scales turn by input.m_yaw (as Call of Duty 3's by |cod3_m_yaw|)
    const std::string y = f2::Get("input.m_yaw");
    double yaw = y.empty() ? 0.022 : std::fabs(std::atof(y.c_str()));
    if (!(yaw >= 0.0001 && yaw <= 1.0)) yaw = 0.022;
    f2::accel::SetGameSensitivity("input.mouse_sensitivity", "input.raw_mouse", yaw, 0.01, 100.0);
  }
  f2::accel::Tick();  // [f2-menus] 2026-11-11 the sensitivity randomizer (on real time) and its corner line
  g_pad.FeedNavigation(io, g_open);
  f2::ApplyThemeIfChanged();
  if (g_open && !DrawWindow()) SetOpen(false);  // its close box
  // [menus-native] 2026-11-30 the native Options: controller, pointer, layout and picture (under F2's window)
  bro::menus::Frame(io, x, y, pointer && x >= 0.0f && y >= 0.0f && x < io.DisplaySize.x && y < io.DisplaySize.y);
  ImGui::Render();  // drawn by DrawOverlay when ngl_vk reaches the end of this frame
}

// [menus-native] 2026-11-30 also 0 while the native Options are up, or their last keys are still down
extern "C" int bro_f2_game_gets_input(void) { return !g_open && !bro_menus_hold_input(); }

// [f2-menus] 2026-11-11 bro_pad.c, with the motion it just read (raw mouse only): what the curve and the randomizer
// added to it (TakeMouseMotion), and the test mouse's motion.
// [waw-decomp/bro1] 2026-12-01 bro_pad.c's event filter: one motion event, as it is made (any thread)
extern "C" void bro_f2_motion_event(float dx, float dy, uint64_t timestamp_ns) {
  g_events_fed.store(true, std::memory_order_relaxed);
  if (!g_ready || !g_reading.load(std::memory_order_relaxed)) return;
  MouseLock lock(__LINE__);                                                         // [waw-decomp/bro1] 2026-12-07
  if (g_group_at && g_group_at != timestamp_ns) FinishGroup(SDL_GetTicksNS());
  g_group_at = timestamp_ns;
  g_group_dx += dx;
  g_group_dy += dy;
}

extern "C" void bro_f2_mouse(float* dx, float* dy) {
  if (!g_ready || !dx || !dy) return;
  if (g_test_mouse) {
    const Uint64 now = SDL_GetTicksNS();
    if (!g_mouse_first_ns) g_mouse_first_ns = now;
    if (g_mouse_reads % 120 == 0)
      std::fprintf(stderr, "[f2] test mouse: read %u, %.3f,%.3f counts handed over before it, at %.1f ms\n",
                   g_mouse_reads, g_handed_x, g_handed_y, double(now - g_mouse_first_ns) / 1.0e6);
    ++g_mouse_reads;
    if (!g_window_ns) g_window_ns = now;
    if (now - g_window_ns >= 1000000000ull) {
      std::fprintf(stderr, "[f2] test mouse: %u reads, %.3f,%.3f counts handed to the game in %.1f ms\n",
                   g_window_reads, g_window_x, g_window_y, double(now - g_window_ns) / 1.0e6);
      g_window_ns = now;
      g_window_reads = 0;
      g_window_x = g_window_y = 0.0;
    }
    ++g_window_reads;
  }
  MouseLock lock(__LINE__);  // [waw-decomp/bro1] 2026-12-01 the event thread adds to these [waw-decomp/bro1] 2026-12-07
  FinishGroup(SDL_GetTicksNS());
  *dx += g_mouse_add_x + g_test_x;
  *dy += g_mouse_add_y + g_test_y;
  g_mouse_add_x = g_mouse_add_y = g_test_x = g_test_y = 0.0f;
  g_handed_x += double(*dx);
  g_handed_y += double(*dy);
  g_window_x += double(*dx);
  g_window_y += double(*dy);
}

// f2_accel.cpp's log lines (Big Red One has no SDK log): the port's own, with the window's mark.
extern "C" void f2_accel_log(const char* text) { std::fprintf(stderr, "[f2] %s\n", text); }

extern "C" int bro_f2_take_shot(char* name, unsigned size) {  // [waw-decomp/bro1] 2026-12-01 (bro_f2.h)
  if (g_test_shot.empty() || !name || !size) return 0;
  std::snprintf(name, size, "%s", g_test_shot.c_str());
  g_test_shot.clear();
  return 1;
}

extern "C" void bro_f2_shutdown(void) {
  if (!g_ready) return;
  SaveAtExit();
}
