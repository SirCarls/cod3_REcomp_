// cod3mp - the multiplayer program's host application (see cod3mp_app.h).

#include "cod3mp_app.h"
#include <xplat/game_title.h>  // [pkg-1215] 2026-12-15 the window title every game shares

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <timeapi.h>
#endif

#include <SDL3/SDL.h>
#include <toml++/toml.hpp>

#include <rex/audio/downmix.h>
#include <rex/cvar.h>
#include <rex/cvar_file.h>
#include <rex/filesystem.h>
#include <rex/input/input_system.h>
#include <rex/logging.h>
#include <rex/runtime.h>
#include <rex/system.h>
#include <rex/ui/imgui_drawer.h>
#include <rex/ui/presenter.h>
#include <rex/ui/window.h>

#include <typeinfo>

#include <rex/graphics/xenos.h>
#include <rex/system/gpu_plugin.h>  // [rexglue-native] the graphics API (F2 > Video)
#include <rex/system/kernel_state.h>

#include "app_defaults.h"
#include "game/addresses.h"
#include "game/color_output.h"
#include "game/console_budgets.h"  // [rexglue-native thread2] 2026-12-01 F5
#include "game/diagnostics.h"
#include "game/engine.h"
#include "game/font_fill.h"  // [acct2-ocr]
#include "game/frame_rate.h"
#include "game/guest.h"
#include "game/hd_textures.h"
#include "game/keybinds/binds.h"  // [keybinds]
#include "game/menu_video.h"  // [menus-categories]
#include "game/mouse_filter.h"  // [rexglue-native thread2 mousehz M3] motion outside SDL's queue
#include "game/mouse_look.h"
#include "game/mouse_test.h"  // [rexglue-native thread2 mousehz] test switches (cod3_test_mouse_feed ...)
#include "game/mp/controls_mp.h"
#include "game/mp/map_packs_mp.h"  // [acct2-main]
#include "game/mp/menus_mp.h"
#include "game/mp/test_autojoin_mp.h"  // [rexglue-native thread2] 2026-12-01 autojoin-fe: QueueSdlTestEntry
#include "game/mp/session.h"
#include "game/pc_menu.h"  // [mp-menus]
#include "game/protected_dvars.h"  // [acct2-ocr] SetSaveHandler
#include "game/button_prompts.h"  // [mp-menus]
#include "game/relaunch.h"
#include "game/render_resolution.h"
#include "game/ngl_side.h"  // [acct2-bro] cod3_native_vulkan
#include "game/screenshot.h"
#include "game/settings_sync.h"  // [rexglue-native thread2] 2026-12-01 SetSaveHandler
#include "game/text_language.h"  // [acct2-ocr]
#include "game/voice_language.h"  // [acct2-ocr] Voices (the campaign's file, compiled in)
#include "ui/text_overlay.h"  // [acct2-ocr]
#include "game/ultrawide.h"
#include "game/watchdog.h"
#include "render/rust_renderer.h"  // [rust-renderer]
#include "test_input.h"
#include "ui/problem_log.h"
#include "ui/start_problem.h"  // [acct2-decomp] Windows: a start that fails says why
#include "ui/theme.h"
#include "ui/f2_tour.h"  // [rexglue-native-f2] 2026-11-11 f2t1 the F2 window's test-only tour (cod3_debug_f2_tour, off)
#include "util.h"
#include "user_root.h"  // [rexglue-native-io] 2026-11-16: as the campaign (cod3_app.cpp)
#include "generated/codmp/cod3mp_init.h"
#define XPLAT_DISC_PROGRAM_FILE "generated/cod3mp_disc_program.inc"  // [portable-1221] written by the setup tool
#include <xplat/disc_program_rex.hpp>  // [portable-1221] 2026-12-22 is the game folder from the disc this was made from?

// The same name and meaning as the campaign's setting (cod3_app.cpp), so the
// campaign's volume carries over.
// [rexglue-native thread2] 2026-12-07 lowspec: cod3mp.toml's own one-time fixes (the campaign's are cod3_settings_version, in cod3_app.cpp).
REXCVAR_DEFINE_INT32(cod3mp_settings_version, 0, "cod3",
                     "Which one-time fixes of cod3mp.toml have run (set by the game)");

REXCVAR_DEFINE_DOUBLE(cod3_volume, 1.0, "cod3/Audio",
                      "Master volume: 0 silent, 1 as the game mixes it (World at War: snd_volume)")
    .range(0.0, 2.0)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// As the campaign's (cod3_app.cpp, where the measurement is): multiplayer has
// the campaign's sound code.
REXCVAR_DEFINE_BOOL(cod3_audio_lfe, false, "cod3/Audio",
                    "Send the game's LFE channel to a 5.1 output (in Call of Duty 3 it only repeats the "
                    "rear channels: off unless comparing)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

// The campaign's scripted controller for automated tests (test_input.h).
REXCVAR_DEFINE_STRING(cod3_test_input, "", "cod3",
                      "Scripted controller input for automated testing (see src/test_input.h)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

// [rexglue-native thread2] 2026-12-01 src3 (test only): real SDL keyboard and mouse events, pushed into SDL's own
// queue from the UI thread at seconds after start, so they go the whole way a player's would (SDL's event loop, the
// window's listeners: the console and settings keys, pc_menu, the prompts, the key binds, the keyboard/mouse driver).
REXCVAR_DEFINE_STRING(cod3_test_sdl_input, "", "cod3",
                      "Test switch, from the command line only: SDL keyboard and mouse events pushed at seconds "
                      "after start, e.g. \"50:key:RETURN:down;50.1:key:RETURN:up;60:mouse:move:640,300;"
                      "60.1:mouse:left:down;60.2:mouse:left:up\" (keys by SDL scancode name, mouse at window "
                      "pixels); empty = none");
REXCVAR_DECLARE(bool, cod3_raw_mouse);
REXCVAR_DECLARE(double, cod3_refresh_rate);

std::unique_ptr<rex::ui::WindowedApp> Cod3MpApp::Create(rex::ui::WindowedAppContext& ctx) {
  return std::unique_ptr<Cod3MpApp>(new Cod3MpApp(ctx, "cod3mp", PPCImageConfig));
}

namespace {

// ---------------------------------------------------------------------------------------------------------------
// [rexglue-native thread2] 2026-12-01 src3 cod3_test_sdl_input (test only, command line only, empty = off).
// Entries joined with ';':  <seconds>:key:<SDL scancode name>:down|up   (RETURN, SPACE, ESCAPE, UP, A ...; an
// "SDL_SCANCODE_" prefix is allowed),  <seconds>:mouse:move:<x>,<y>  (window pixels),
// <seconds>:mouse:left|right|middle:down|up  (at the last move's place). Pushed with SDL_PushEvent from the UI
// thread (the HUD's per-frame hook, SdlTestInputTick), to the game window's id. Times count from the program's
// start, as cod3_test_keys' and cod3_test_input's do. The keyboard player should get no scripted pad
// (cod3_test_input) in the same run: the log warns when both are set.
// Known limit: SDL_GetKeyboardState / SDL_GetMouseState don't see pushed events; code that polls the state rather
// than handling the events won't see them.
const std::chrono::steady_clock::time_point g_sdl_test_start = std::chrono::steady_clock::now();

struct SdlTestEvent {
  double at = 0;
  int kind = 0;  // 1 key, 2 mouse move, 3 mouse button
  SDL_Scancode scancode = SDL_SCANCODE_UNKNOWN;
  uint8_t button = 0;
  bool down = false;
  float x = 0, y = 0;  // window pixels (move)
  std::string text;    // the entry, for the log
};
std::vector<SdlTestEvent> g_sdl_test_events;  // UI thread only
size_t g_sdl_test_next = 0;
bool g_sdl_test_loaded = false;
float g_sdl_test_mouse_x = 0, g_sdl_test_mouse_y = 0;  // window coordinates of the last pushed move

std::vector<std::string> SplitOn(const std::string& text, char sep) {
  std::vector<std::string> parts;
  for (size_t p = 0;;) {
    const size_t c = text.find(sep, p);
    parts.push_back(text.substr(p, c == std::string::npos ? std::string::npos : c - p));
    if (c == std::string::npos) break;
    p = c + 1;
  }
  return parts;
}

bool SameTextCi(std::string_view a, std::string_view b) {
  return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
           return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
         });
}

bool ParseSdlTestEntry(const std::string& entry, SdlTestEvent& e);  // below

void LoadSdlTestInput() {
  g_sdl_test_loaded = true;
  const std::string text = rex::cvar::GetFlagByName("cod3_test_sdl_input");
  if (text.empty()) return;
  if (rex::cvar::GetFlagSource("cod3_test_sdl_input") != rex::cvar::Source::kCommandLine) {
    REXLOG_WARN("cod3mp: cod3_test_sdl_input is a command-line test switch; not used");
    return;
  }
  for (const std::string& entry : SplitOn(text, ';')) {
    if (entry.empty()) continue;
    SdlTestEvent e;
    if (ParseSdlTestEntry(entry, e)) g_sdl_test_events.push_back(std::move(e));
  }
  std::stable_sort(g_sdl_test_events.begin(), g_sdl_test_events.end(),
                   [](const SdlTestEvent& a, const SdlTestEvent& b) { return a.at < b.at; });
  REXLOG_WARN("cod3mp: cod3_test_sdl_input: {} scripted SDL event(s) (a test){}", g_sdl_test_events.size(),
              rex::cvar::GetFlagByName("cod3_test_input").empty()
                  ? ""
                  : "; cod3_test_input is set too: the keyboard player must have no scripted pad");
}

// [rexglue-native thread2] 2026-12-01 autojoin-fe: one entry "<seconds>:key:...", the parse LoadSdlTestInput did
// inline, shared with the harness's entries (QueueSdlTestEntry). False (and a warning): not understood.
bool ParseSdlTestEntry(const std::string& entry, SdlTestEvent& e) {
  {
    const std::vector<std::string> parts = SplitOn(entry, ':');
    e.text = entry;
    char* tail = nullptr;
    e.at = std::strtod(parts[0].c_str(), &tail);
    bool ok = parts.size() == 4 && tail && *tail == '\0' && e.at >= 0;
    if (ok && SameTextCi(parts[1], "key")) {
      std::string name = parts[2];
      if (name.size() > 13 && SameTextCi(std::string_view(name).substr(0, 13), "SDL_SCANCODE_")) name = name.substr(13);
      e.kind = 1;
      e.scancode = SDL_GetScancodeFromName(name.c_str());  // case does not matter to SDL
      e.down = SameTextCi(parts[3], "down");
      ok = e.scancode != SDL_SCANCODE_UNKNOWN && (e.down || SameTextCi(parts[3], "up"));
    } else if (ok && SameTextCi(parts[1], "mouse") && SameTextCi(parts[2], "move")) {
      const std::vector<std::string> xy = SplitOn(parts[3], ',');
      char* tx = nullptr;
      char* ty = nullptr;
      e.kind = 2;
      ok = xy.size() == 2;
      if (ok) {
        e.x = std::strtof(xy[0].c_str(), &tx);
        e.y = std::strtof(xy[1].c_str(), &ty);
        ok = tx && *tx == '\0' && ty && *ty == '\0';
      }
    } else if (ok && SameTextCi(parts[1], "mouse")) {
      e.kind = 3;
      e.button = SameTextCi(parts[2], "left")     ? SDL_BUTTON_LEFT
                 : SameTextCi(parts[2], "right")  ? SDL_BUTTON_RIGHT
                 : SameTextCi(parts[2], "middle") ? SDL_BUTTON_MIDDLE
                                                  : 0;
      e.down = SameTextCi(parts[3], "down");
      ok = e.button != 0 && (e.down || SameTextCi(parts[3], "up"));
    } else {
      ok = false;
    }
    if (!ok) {
      REXLOG_WARN("cod3mp: cod3_test_sdl_input: \"{}\" not understood (<seconds>:key:<scancode>:down|up, "
                  "<seconds>:mouse:move:<x>,<y> or <seconds>:mouse:left|right|middle:down|up)", entry);
      return false;
    }
  }
  return true;
}

// [rexglue-native thread2] 2026-12-01 autojoin-fe: entries the test harness made due (test_autojoin_mp.cpp's
// cod3_test_after_spawn, on the game's thread), pushed by the UI thread's next SdlTestInputTick, in order.
std::mutex g_sdl_harness_mutex;
std::vector<SdlTestEvent> g_sdl_harness_events;  // under g_sdl_harness_mutex

// The game window: the largest SDL window without a parent (ImGui's dialogs are drawn inside it).
SDL_Window* SdlTestWindow() {
  int count = 0;
  SDL_Window** windows = SDL_GetWindows(&count);
  if (!windows) return nullptr;
  SDL_Window* best = nullptr;
  int best_area = -1;
  for (int i = 0; i < count; ++i) {
    if (SDL_GetWindowParent(windows[i])) continue;
    int w = 0, h = 0;
    SDL_GetWindowSizeInPixels(windows[i], &w, &h);
    if (w * h > best_area) best = windows[i], best_area = w * h;
  }
  SDL_free(windows);
  return best;
}

// UI thread, once a drawn frame: pushes the events that are due.
void PushSdlTestEvent(const SdlTestEvent& e, SDL_Window* window, double now);  // below

void SdlTestInputTick() {
  if (!g_sdl_test_loaded) LoadSdlTestInput();
  const double now =
      std::chrono::duration<double>(std::chrono::steady_clock::now() - g_sdl_test_start).count();
  {  // [rexglue-native thread2] 2026-12-01 autojoin-fe: the harness's entries first, as soon as there is a window
    std::lock_guard lock(g_sdl_harness_mutex);
    if (!g_sdl_harness_events.empty()) {
      if (SDL_Window* window = SdlTestWindow()) {
        for (const SdlTestEvent& e : g_sdl_harness_events) PushSdlTestEvent(e, window, now);
        g_sdl_harness_events.clear();
      }
    }
  }
  if (g_sdl_test_next >= g_sdl_test_events.size()) return;
  if (g_sdl_test_events[g_sdl_test_next].at > now) return;
  SDL_Window* window = SdlTestWindow();
  if (!window) return;  // no window yet: try again next frame
  while (g_sdl_test_next < g_sdl_test_events.size() && g_sdl_test_events[g_sdl_test_next].at <= now)
    PushSdlTestEvent(g_sdl_test_events[g_sdl_test_next++], window, now);
}

// One event to the game window (the body of SdlTestInputTick's loop before autojoin-fe).
void PushSdlTestEvent(const SdlTestEvent& e, SDL_Window* window, double now) {
  const SDL_WindowID id = SDL_GetWindowID(window);
  float density = SDL_GetWindowPixelDensity(window);
  if (!(density > 0.0f)) density = 1.0f;
  {
    SDL_Event ev;
    SDL_zero(ev);
    if (e.kind == 1) {
      ev.type = e.down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
      ev.key.timestamp = SDL_GetTicksNS();
      ev.key.windowID = id;
      ev.key.which = 0;  // virtual keyboard
      ev.key.scancode = e.scancode;
      ev.key.key = SDL_GetKeyFromScancode(e.scancode, SDL_KMOD_NONE, true);
      ev.key.mod = SDL_KMOD_NONE;
      ev.key.down = e.down;
      ev.key.repeat = false;
    } else if (e.kind == 2) {
      const float x = e.x / density, y = e.y / density;  // window pixels to SDL's window coordinates
      ev.type = SDL_EVENT_MOUSE_MOTION;
      ev.motion.timestamp = SDL_GetTicksNS();
      ev.motion.windowID = id;
      ev.motion.x = x;
      ev.motion.y = y;
      ev.motion.xrel = x - g_sdl_test_mouse_x;
      ev.motion.yrel = y - g_sdl_test_mouse_y;
      g_sdl_test_mouse_x = x;
      g_sdl_test_mouse_y = y;
    } else {
      ev.type = e.down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
      ev.button.timestamp = SDL_GetTicksNS();
      ev.button.windowID = id;
      ev.button.button = e.button;
      ev.button.down = e.down;
      ev.button.clicks = 1;
      ev.button.x = g_sdl_test_mouse_x;
      ev.button.y = g_sdl_test_mouse_y;
    }
    const bool pushed = SDL_PushEvent(&ev);
    REXLOG_INFO("cod3mp: cod3_test_sdl_input: at {:.2f} s pushed \"{}\" to window {} (scancode {}, key 0x{:X}, "
                "mouse {:.1f},{:.1f}, density {:.2f}){}", now, e.text, uint32_t(id), int(e.scancode),
                uint32_t(e.kind == 1 ? ev.key.key : 0), g_sdl_test_mouse_x, g_sdl_test_mouse_y, density,
                pushed ? "" : std::string(": SDL_PushEvent failed: ") + SDL_GetError());
  }
}

// This program's default for a setting: kept while the player hasn't chosen
// another, and left out of the settings file (as the campaign's SetDefault,
// rex/cvar_file.h, SDK patch 0042).
void SetDefault(const char* name, const char* value) {
  if (rex::cvar::GetFlagInfo(name) && !rex::cvar::SetDefaultValue(name, value))
    REXLOG_WARN("cod3mp: {} doesn't take the default '{}'", name, value);
}

// Ends the process at once, as the campaign does (cod3_app.cpp, EndProcess):
// the SDK's teardown of the emulated console waits on game threads that
// never stop. Nothing in it keeps data: the game writes its files straight
// to the OS, and this program's settings are saved by the SDK's settings
// window when they change.
[[noreturn]] void EndProcess(const char* why) {
  REXLOG_INFO("cod3mp: {}; exiting", why);
  rex::FlushLogging();
#ifdef _WIN32
  ClipCursor(nullptr);
  TerminateProcess(GetCurrentProcess(), 0);
#endif
  std::_Exit(0);
}

// The safety net of the campaign's StartExitWatchdog: once shutdown has
// taken this long, the process ends anyway.
constexpr auto kExitGrace = std::chrono::seconds(5);
std::once_flag g_exit_watchdog;

void StartExitWatchdog(const char* why) {
  std::call_once(g_exit_watchdog, [why] {
    REXLOG_INFO("cod3mp: {}; the process ends within {} s even if a game thread hangs", why,
                kExitGrace.count());
    std::thread([] {
      std::this_thread::sleep_for(kExitGrace);
      REXLOG_WARN("cod3mp: shutdown stalled (a game thread didn't stop)");
      EndProcess("ending the process");
    }).detach();
  });
}

// Settings that belong to one program and are never taken from the
// campaign's cod3.toml: where files go (each program has its own log), what
// a relaunch hands over, the guest command line and one-off test switches.
//
// Also the campaign's own derived or policy values, which this program sets
// for itself or leaves alone: the render plan's scales and display shape
// (game/render_resolution.cpp, game/ultrawide.cpp), the texture packs
// (multiplayer allows only the insignia list, game/hd_textures.h), the 1000 Hz
// vblank (each program sets it with its own frame limiter) and the display
// gamma, which cod3_color_space sets in both.
bool IsPerProgramSetting(std::string_view name) {
  for (std::string_view own :
       {"log_file", "user_data_root", "game_data_root", "cache_root", "update_data_root", "metadata_root",
        "cod3_launch_data", "cod3_test_input", "cod3_autoexec", "cod3_autoexec_delay", "cl",
        "allow_game_relative_writes", "gpu_plugin", "start_in_background",
        "resolution_scale", "draw_resolution_scale_x", "draw_resolution_scale_y", "video_mode_width",
        "video_mode_height", "window_width", "window_height", "guest_vblank_rate",
        "display_output_transfer", "kernel_display_gamma_type", "kernel_display_gamma_power"})
    if (name == own) return true;
  // [waw-decomp] 2026-11-16 (MP safety review rc2-mpsafe): test switches are this program's own too. The campaign's
  // cod3.toml is shared and edited by hand, and in cod3mp the cod3_test_ settings host or join matches, press menu
  // rows and pads by themselves (cod3_test_syslink, cod3_test_autojoin, cod3_test_menu_input ...); they come from
  // cod3mp's own command line or cod3mp.toml only.
  if (name.rfind("cod3_test_", 0) == 0) return true;
  return name.rfind("texture_replacement", 0) == 0;
}

// The campaign's cod3.toml, read once and applied twice: before the GPU
// plugin is loaded, and again once its settings exist (ConstructRuntime).
std::optional<toml::table> g_shared_settings;
// cod3.toml was saved after cod3mp.toml: the campaign (or the setup tool)
// changed the shared settings last, so its values win over this program's
// saved copies too. Else only settings still at their default take them.
bool g_shared_settings_newer = false;
// [rexglue-native thread2] 2026-12-07 lowspec round 3: cod3.toml was last saved before the campaign's settings version 3 (cod3_app.cpp), so a
// cod3_game_msaa -1 in it is the old default, not a choice: it is taken as 0 (ApplySharedTable). cod3.toml itself is
// left for the campaign to fix; only cod3mp.toml is saved here. Multiplayer doesn't wait for the campaign to run.
bool g_shared_settings_before_v3 = false;

// Applies one TOML table the way the SDK reads a config file (nested tables
// join their keys with '_'), to the settings this program has. The
// environment and the command line come first; cod3mp.toml too, unless the
// campaign's file is the newer one (the last change, made in either program
// or the setup tool, wins).
int ApplySharedTable(const toml::table& table, const std::string& prefix) {
  int applied = 0;
  for (const auto& [key, value] : table) {
    const std::string name = prefix.empty() ? std::string(key) : prefix + "_" + std::string(key);
    if (value.is_table()) {
      applied += ApplySharedTable(*value.as_table(), name);
      continue;
    }
    if (IsPerProgramSetting(name)) continue;
    const auto* info = rex::cvar::GetFlagInfo(name);
    if (!info) continue;
    const bool open = info->source == rex::cvar::Source::kDefault ||
                      (g_shared_settings_newer && info->source == rex::cvar::Source::kConfig);
    if (!open) continue;
    std::string text;
    if (value.is_boolean())
      text = value.as_boolean()->get() ? "true" : "false";
    else if (value.is_integer())
      text = std::to_string(value.as_integer()->get());
    else if (value.is_floating_point())
      text = std::to_string(value.as_floating_point()->get());
    else if (value.is_string())
      text = value.as_string()->get();
    else
      continue;
    if (name == "cod3_game_msaa" && text == "-1" && g_shared_settings_before_v3) {  // [rexglue-native thread2] 2026-12-07 lowspec round 3
      static bool said = false;  // applied twice (before the GPU plugin and after): one line
      if (!said) {
        said = true;
        REXLOG_INFO("cod3mp: the campaign's cod3.toml has cod3_game_msaa -1 (the old default, before its settings "
                    "version 3): taken as 0, the game's own 2x MSAA off; cod3.toml is left for the campaign");
      }
      text = "0";
    }
    if (rex::cvar::GetFlagByName(name) == text && info->source != rex::cvar::Source::kDefault) continue;
    if (rex::cvar::SetFlagByName(name, text)) ++applied;
  }
  return applied;
}

// [mp-controls] One string setting of the campaign's cod3.toml, found the way
// ApplySharedTable reads names (nested tables join their keys with '_').
std::optional<std::string> SharedString(const toml::table& table, const std::string& prefix,
                                        std::string_view name) {
  for (const auto& [key, value] : table) {
    const std::string full = prefix.empty() ? std::string(key) : prefix + "_" + std::string(key);
    if (value.is_table()) {
      if (auto found = SharedString(*value.as_table(), full, name)) return found;
    } else if (full == name && value.is_string()) {
      return value.as_string()->get();
    }
  }
  return std::nullopt;
}

// [rexglue-native thread2] 2026-12-07 lowspec round 3: one setting of the campaign's cod3.toml of any type, found as SharedString finds it; nullptr: none.
const toml::node* SharedNode(const toml::table& table, const std::string& prefix, std::string_view name) {
  for (const auto& [key, value] : table) {
    const std::string full = prefix.empty() ? std::string(key) : prefix + "_" + std::string(key);
    if (value.is_table()) {
      if (const toml::node* found = SharedNode(*value.as_table(), full, name)) return found;
    } else if (full == name) {
      return &value;
    }
  }
  return nullptr;
}

}  // namespace

// [rexglue-native thread2] 2026-12-01 autojoin-fe (test_autojoin_mp.h): an SDL entry without its time ("key:W:down",
// "mouse:left:up"), pushed by the UI thread's next tick. Only cod3_test_after_spawn (a test switch, off by default)
// calls it; nothing is pushed while that is empty.
namespace cod3::mp_test {
bool QueueSdlTestEntry(const std::string& entry) {
  SdlTestEvent e;
  if (!ParseSdlTestEntry("0:" + entry, e)) return false;
  e.text = entry + " (test harness)";
  std::lock_guard lock(g_sdl_harness_mutex);
  if (g_sdl_harness_events.size() >= 256) return false;
  g_sdl_harness_events.push_back(std::move(e));
  return true;
}
}  // namespace cod3::mp_test

// The campaign's portable layout (Cod3App::OnConfigurePaths): one folder with
// assets/, userdata/ and the settings, the executable in it, in its bin/
// subfolder, or an AppImage placed in it.
void Cod3MpApp::OnConfigurePaths(rex::PathConfig& paths) {
#ifdef _WIN32
  // [acct2-decomp] As the campaign (ui/start_problem.h).
  cod3::start_problem::Install("Call of Duty 3 Multiplayer", "cod3mp.exe", "cod3mp.log");
#endif
  std::vector<std::filesystem::path> candidates;
  if (const char* appimage = std::getenv("APPIMAGE"); appimage && *appimage)
    candidates.push_back(std::filesystem::path(appimage).parent_path());
  const auto exe_dir = rex::filesystem::GetExecutableFolder();
  candidates.push_back(exe_dir);
  candidates.push_back(exe_dir.parent_path());
  std::filesystem::path root = candidates.front();
  for (const auto& c : candidates) {
    std::error_code ec;
    if (std::filesystem::exists(c / "assets" / "codmp_xenonf.xex", ec)) {
      root = c;
      break;
    }
  }
  root_dir_ = root;
  if (paths.game_data_root.empty() && std::filesystem::exists(root / "assets" / "codmp_xenonf.xex"))
    paths.game_data_root = root / "assets";
  // [acct2-ocr] Where the Text setting and the font fill find text/ (as in the campaign).
  cod3::text::SetGameDataRoot(paths.game_data_root.empty() ? root / "assets" : paths.game_data_root);
  cod3::font_fill::SetGameDataRoot(paths.game_data_root.empty() ? root / "assets" : paths.game_data_root);
  cod3::text_overlay::SetGameDataRoot(paths.game_data_root.empty() ? root / "assets" : paths.game_data_root);
  cod3::voice::SetGameDataRoot(paths.game_data_root.empty() ? root / "assets" : paths.game_data_root);  // [acct2-ocr]
  // [rexglue-native-io] 2026-11-16, [setup-layout] 2026-11-24: as the campaign: always the game folder (portable),
  // so the campaign's cod3.toml and userdata are there; one that can't be written ends with a message (user_root.h).
  cod3::user_root::DataRoot() = root;
  const std::filesystem::path data_root =
      rex::cvar::GetFlagByName("user_data_root").empty() ? cod3::user_root::Pick(root) : root;
  if (rex::cvar::GetFlagByName("user_data_root").empty()) {
    paths.user_data_root = data_root / "userdata";           // [rexglue-native-io]
    paths.cache_root = data_root / "userdata" / "cache";     // [rexglue-native-io]
  }
  userdata_dir_ = paths.user_data_root.empty() ? data_root / "userdata" : paths.user_data_root;  // [rexglue-native-io]
  // This program's own changes; the campaign's settings are read in
  // OnPostInitLogging, after this file.
  paths.config_path = data_root / "cod3mp.toml";  // [rexglue-native-io]
  config_path_ = paths.config_path;

  // Logs go to userdata/logs/cod3mp.log (never into a read-only AppImage
  // mount; forward slashes, see PathToUtf8Generic in util.h).
  if (rex::cvar::GetFlagByName("log_file").empty()) {
    std::error_code ec;
    std::filesystem::create_directories(userdata_dir_ / "logs", ec);
#ifdef _WIN32
    // [acct2-decomp] A name the SDK's log can open (Windows reads that name in
    // the system's code page, so a UTF-8 one named another folder for a path
    // that isn't plain ASCII), or a message box and the end of the program.
    rex::cvar::SetFlagByName("log_file", cod3::start_problem::LogFileOrStop(userdata_dir_ / "logs" / "cod3mp.log"));
#else
    rex::cvar::SetFlagByName("log_file", cod3::PathToUtf8Generic(userdata_dir_ / "logs" / "cod3mp.log"));
#endif
  }
#ifdef REX_LOG_FLUSH_LEVEL_FLAG
  // [rexglue-native thread2] 2026-12-08 loadchoke (SDK 0341): as the campaign (cod3_app.cpp OnConfigurePaths): info
  // lines are flushed once a second, warnings and errors at once; a command line or cod3mp.toml value wins.
  SetDefault("log_flush_level", "warn");
  SetDefault("log_flush_interval", "1");
#endif
}

// The campaign's settings: keys, controls, window, video, audio, network.
// Read after cod3mp.toml so that anything changed here wins.
void Cod3MpApp::OnPostInitLogging() {
  const auto shared = cod3::user_root::DataRoot() / "cod3.toml";  // [rexglue-native-io]
  std::error_code ec;
  if (!std::filesystem::exists(shared, ec)) return;
  try {
    g_shared_settings = toml::parse_file(cod3::PathToUtf8(shared));
    std::error_code own_ec, shared_ec;
    const auto own_time = std::filesystem::last_write_time(config_path_, own_ec);  // [rexglue-native-io]
    const auto shared_time = std::filesystem::last_write_time(shared, shared_ec);
    g_shared_settings_newer = own_ec || (!shared_ec && shared_time > own_time);
    {  // [rexglue-native thread2] 2026-12-07 lowspec round 3: the campaign's settings version (no line: 0)
      const toml::node* version = SharedNode(*g_shared_settings, "", "cod3_settings_version");
      g_shared_settings_before_v3 = !version || !version->is_integer() || version->as_integer()->get() < 3;
    }
    const int applied = ApplySharedTable(*g_shared_settings, "");
    REXLOG_INFO("cod3mp: {} settings taken from the campaign's {}{}", applied, cod3::PathToUtf8(shared),
                g_shared_settings_newer ? " (the newer file: it wins over cod3mp.toml)" : "");
  } catch (const toml::parse_error& e) {
    REXLOG_WARN("cod3mp: couldn't read the campaign's settings ({}): {}", cod3::PathToUtf8(shared),
                e.what());
  }
}

// The disc's multiplayer executable (the SDK starts game:\\default.xex).
void Cod3MpApp::OnLoadXexImage(std::string& xex_image) { xex_image = "game:\\codmp_xenonf.xex"; }

void Cod3MpApp::OnPreSetup(rex::RuntimeConfig& config) {
  // F2 > Console > Problems: every warning and error from here on (ui/problem_log.h).
  cod3::ui::ProblemLog::Get().Install();
  // [portable-1221] 2026-12-22: are the game's files from the disc this build was made from?
  xplat::StopUnlessDiscProgramFits("cod3mp", xplat_this_disc_program, game_data_root());
  // [rexglue-native-io] 2026-11-16: where the player's files went when the game folder can't be written (user_root.h).
  if (const std::string note = cod3::user_root::TakeNote(); !note.empty())
    REXLOG_WARN("cod3mp: {}", note);
  else
    REXLOG_INFO("cod3mp: userdata {}, settings {}", cod3::PathToUtf8(userdata_dir_), cod3::PathToUtf8(config_path_));
  runtime_config_ = &config;  // its GPU plugin is loaded right after this (render resolution)
  // Before the window opens: the guest display shape the port sets for wide
  // pictures (game/ultrawide.h) would otherwise also size the window.
  cod3::ForgetSavedDisplayShape();
  // Without the disc's multiplayer files the game reads a missing
  // mp\global.cod and stops on a null pointer, so say so and stop here
  // instead (the campaign's Multiplayer item checks the same, game/multiplayer.h).
  {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(root_dir_ / "assets" / "mp" / "global.cod", ec)) {
      REXLOG_ERROR("cod3mp: no assets/mp/global.cod in {}", cod3::PathToUtf8(root_dir_));
      rex::ShowSimpleMessageBox(rex::SimpleMessageBoxType::Error,
                                "Call of Duty 3 multiplayer needs the disc's multiplayer files "
                                "(assets/mp), and this copy doesn't have them. Extract the disc again "
                                "with the setup tool.");
      EndProcess("the multiplayer files are missing");
    }
  }
  // The GPU plugin: a plain name only (Cod3App::OnPreSetup has the reason).
  if (!config.gpu_plugin.empty() &&
      (config.gpu_plugin.size() > 32 ||
       !std::all_of(config.gpu_plugin.begin(), config.gpu_plugin.end(), [](char c) {
         return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-';
       }))) {
    REXLOG_WARN("cod3mp: gpu_plugin '{}' isn't a plain plugin name; using xenos", config.gpu_plugin);
    config.gpu_plugin = "xenos";
  }
  if (config.gpu_plugin.empty()) config.gpu_plugin = "xenos";
  // [acct2-bro] the GPU emulation off, the game drawn by the native Vulkan renderer (ngl_vk; game/ngl_side.h).
  // [rexglue-native thread2] 2026-12-01 native-only: the only renderer; when it can't start, StartNativeVulkan says
  // what is missing and ends the program, so the SDK never loads the emulated GPU after this.
  cod3::ngl_side::StartNativeVulkan(config);
  // [rust-renderer] cod3_renderer rust: the plugin's host backend, no GPU emulation (render/rust_renderer.h).
  cod3::render::StartHostBackend(config);
  // [rexglue-native thread2] 2026-12-01 native-only: the Windows graphics API choice (cod3_graphics_api) was here, as
  // in the campaign; Windows draws natively with Vulkan, as Linux does.
  // No guest command line (Com_Init runs it as forced writes into a fixed
  // buffer), and the game's own files stay read-only, as in the campaign.
  if (!rex::cvar::GetFlagByName("cl").empty()) {
    REXLOG_WARN("cod3mp: the guest command line (cl) isn't used");
    rex::cvar::SetFlagByName("cl", "");
  }
  if (rex::cvar::GetFlagByName("allow_game_relative_writes") == "true")
    rex::cvar::SetFlagByName("allow_game_relative_writes", "false");
  // [claude-9b] Opening behind other windows is a launch option only (game/relaunch.h).
  cod3::UseStartInBackgroundAsLaunchOptionOnly();
  // The program's name in the system's sound settings, as the campaign does
  // (Cod3App::OnPreSetup); SDL_APP_NAME in the environment still wins.
  SDL_SetHint(SDL_HINT_APP_NAME, "Call of Duty 3 Multiplayer");
  // Windows: 1 ms sleeps for the vblank timer, the GPU emulation's waits and
  // the frame limiter, kept while the window seems hidden (game/frame_rate.h).
  cod3::SetUpHostTiming();
  if (auto* info = rex::cvar::GetFlagInfo("video_mode_refresh_rate");
      info && info->source != rex::cvar::Source::kCommandLine &&
      info->source != rex::cvar::Source::kEnvironment)
    rex::cvar::SetFlagByName("video_mode_refresh_rate", "60");  // the video mode the game sees

  // Keyboard and raw mouse aim with the campaign's World at War-like binds
  // (game/mouse_look.h); with raw mouse off, the mouse moves the right stick.
  for (const auto& d : cod3::kControlDefaults) {
    if (std::string_view(d.cvar) == "mnk_mouse" && !REXCVAR_GET(cod3_raw_mouse)) continue;
    SetDefault(d.cvar, d.value);
  }
  for (const auto& d : cod3::kKeybindDefaults) SetDefault(d.cvar, d.value);
  // [keybinds] Keys of the player's own controller rows stay theirs in play
  // too, once (game/keybinds/binds.h; saved).
  cod3::binds::MigrateSettings(config_path_);
  cod3::budgets::MigrateGrassSetting();  // [rexglue-native thread2] 2026-12-01 F5: cod3_grass_patches carried over
  cod3::KeepMouseResampleOn();  // [rexglue-native thread2] 2026-12-07 even mouse turning always on (game/mouse_look.h)
  // [rexglue-native thread2] 2026-12-07 lowspec: version 1, as the campaign's version 3: a saved cod3_game_msaa -1 (the old default) becomes 0,
  // a saved 1 (chosen) stays. cod3.toml's own line is the campaign's fix; until then a -1 taken from it reads as 0
  // (ApplySharedTable, round 3).
  if (REXCVAR_GET(cod3mp_settings_version) < 1) {
    REXCVAR_SET(cod3mp_settings_version, 1);
    if (rex::cvar::GetFlagByName("cod3_game_msaa") == "-1") {
      rex::cvar::SetFlagByName("cod3_game_msaa", "0");
      REXLOG_INFO("cod3mp: settings version 1: cod3_game_msaa -1 (the old default) is now 0: the game's own 2x MSAA "
                  "is off; the native renderer's MSAA is cod3_native_msaa");
    } else {
      REXLOG_INFO("cod3mp: settings version 1: cod3_game_msaa {} kept", rex::cvar::GetFlagByName("cod3_game_msaa"));
    }
    try {
      rex::cvar::SaveConfig(config_path_);
    } catch (const std::exception& e) {
      REXLOG_WARN("cod3mp: couldn't save {}: {}", cod3::PathToUtf8(config_path_), e.what());
    }
  }
}

// The GPU plugin's settings exist only once it is loaded (Cod3App has the
// story). The title's known-good settings (app_defaults.h) suit this
// program too: it is the same title (415607E1). The guest vblank runs at
// 1000 Hz as in the campaign: the frame limiter (game/frame_rate.h, hooked
// at this program's Com_Frame) makes com_maxfps the only limit.
void Cod3MpApp::ApplyGpuDefaults() {
  if (rex::cvar::GetFlagInfo("guest_vblank_rate"))
    SetDefault("guest_vblank_rate", "1000");
  else
    SetDefault("vsync", "false");  // SDK without patch 0008: the same 1000 Hz vblank
  // [rexglue-native thread2] 2026-12-07 lowspec: the emulated GPU's defaults (app_defaults.h kVideoDefaults) are gone: the host backend reads
  // none of them.
  cod3::ApplyColorSpace();  // the picture's colors, as in the campaign (game/color_output.h)
  if (!gpu_defaults_logged_ && rex::cvar::GetFlagInfo("readback_resolve")) {
    gpu_defaults_logged_ = true;
    const std::string vblank = rex::cvar::GetFlagByName("guest_vblank_rate");
    REXLOG_INFO("cod3mp: guest vblank {} (vsync {}), readback_resolve {}, starting com_maxfps {}",
                vblank.empty() ? "1000 Hz via vsync off (SDK without patch 0008)" : vblank + " Hz",
                rex::cvar::GetFlagByName("vsync"), rex::cvar::GetFlagByName("readback_resolve"),
                rex::cvar::GetFlagByName("cod3_max_fps"));
  }
}

bool Cod3MpApp::ConstructRuntime(const rex::PathConfig& paths) {
  // The GPU plugin's settings (anti-aliasing, anisotropic filtering, resolve
  // readback ...) exist only now: the campaign's values for them too.
  if (g_shared_settings) {
    const int applied = ApplySharedTable(*g_shared_settings, "");
    if (applied) REXLOG_INFO("cod3mp: {} more settings (the GPU's) taken from the campaign's", applied);
  }
  ApplyGpuDefaults();
  ApplyRenderResolution();
  // The texture packs (game/hd_textures.h; in a match only the allowed list).
  cod3::ApplyHdTextures(root_dir_, runtime_config_ && runtime_config_->graphics);
  // The session header and the log detail (game/diagnostics.h).
  cod3::diag::Start(userdata_dir_ / "logs");
  // The hang watchdog and, on Windows, the crash logger (game/watchdog.h).
  cod3::watchdog::Start();
  return rex::ReXApp::ConstructRuntime(paths);
}

// The render resolution (render_resolution.h), as the campaign plans it
// (Cod3App::ApplyRenderResolution): the game draws the window's or screen's
// size itself; later changes are live switches.
void Cod3MpApp::ApplyRenderResolution() {
  if (render_plan_applied_ || !rex::cvar::GetFlagInfo("resolution_scale")) return;
  render_plan_applied_ = true;
  // The larger emulated EDRAM (SDK patch 0010) needs the edited resolve
  // shaders, which only the Vulkan backend has.
  bool vulkan = false;
  if (runtime_config_ && runtime_config_->graphics) {
    const auto& graphics = *runtime_config_->graphics;
    vulkan = std::string_view(typeid(graphics).name()).find("ulkan") != std::string_view::npos;
  }
  cod3::SetEdramTilesAvailable(vulkan ? std::max<uint32_t>(rex::graphics::xenos::kEdramTileCount,
                                                           cod3::kConsoleEdramTiles)
                                      : cod3::kConsoleEdramTiles);
  // [rexglue-native thread2] 2026-12-01 first frame: the native renderer's largest picture, known before the plan
  // below notes the window's picture (OnCreateDialogs learned it already when it ran; once is enough)
  cod3::LearnNativeTargetLimit(runtime_config_ ? runtime_config_->graphics.get() : nullptr);
  const std::string choice = rex::cvar::GetFlagByName("cod3_render_resolution");
  uint32_t view_width = 1280, view_height = 720;
  const char* view_source = "the default window";
  const bool fullscreen = cod3::IsFullscreenSetting();  // [win-builds] 2026-11-30 audit C7
  if (fullscreen && cod3::GetScreenSize(&view_width, &view_height)) {
    view_source = "the screen";
    // [win-builds] 2026-11-30 audit C1: a chosen resolution is the screen's mode in fullscreen (SDK 0324), so the
    // plan is made for that mode, as the window will be
    uint32_t mode_width = 0, mode_height = 0;
    std::vector<std::pair<uint32_t, uint32_t>> modes;
#if defined(REX_UI_WINDOW_FULLSCREEN_MODE_SIZE)
    if (window()) modes = window()->GetDisplayModeSizes();
#endif
    // [win-builds] 2026-12-01 res-fix rev 3.3: only with cod3_fullscreen_exclusive; else the screen stays the desktop's
    // and the chosen size is scaled into it (Display scaling)
    if (cod3::FullscreenExclusive() &&
        cod3::FullscreenModeForChoice(choice, view_width, view_height, modes, &mode_width, &mode_height)) {
      view_width = mode_width;
      view_height = mode_height;
      view_source = "the screen at the chosen resolution";
    }
  } else if (window() && window()->GetActualPhysicalWidth()) {
    view_width = window()->GetActualPhysicalWidth();
    view_height = window()->GetActualPhysicalHeight();
    view_source = "the window";
  }
  const float aspect = cod3::AspectForWindow(view_width, view_height);
  cod3::UpdateDisplayAspect(view_width, view_height);
  const cod3::RenderPlan plan = cod3::PlanForView(choice, view_width, view_height);
  cod3::SetRenderPlan(plan);
  const std::string scale = std::to_string(plan.scale);
  rex::cvar::SetFlagByName("resolution_scale", scale);
  rex::cvar::SetFlagByName("draw_resolution_scale_x", scale);
  rex::cvar::SetFlagByName("draw_resolution_scale_y", scale);
  if (choice == "original") {
    // [rexglue-native thread2] 2026-12-07 lowspec: its 2x MSAA only with cod3_game_msaa (render_resolution.cpp)
    REXLOG_INFO("cod3mp: render resolution original: the game draws its own 1040x624{}, stretched to {}x{} on "
                "screen",
                plan.msaa ? " with its 2x MSAA (cod3_game_msaa)" : ", no MSAA", plan.display_width,
                plan.display_height);
    return;
  }
  REXLOG_INFO("cod3mp: render resolution {} ({} method) for {} {}x{} (shape {:.3f}:1; EDRAM {} tiles): "
              "the game draws {}",
              plan.choice, cod3::RenderMethodName(plan.method), view_source, view_width, view_height,
              aspect, plan.edram_tiles, cod3::DescribePlan(plan));
  if (!plan.note.empty()) REXLOG_INFO("cod3mp: render resolution: {}", plan.note);
}

void Cod3MpApp::OnPostSetup() {
  // [acct2-main] 2026-11-13 Map packs copied into userdata by hand get the folder name and the content header the
  // game needs, before it looks for them (game/mp/map_packs_mp.h).
  cod3::mppacks::Tidy(user_data_root());
  ApplyGpuDefaults();  // again, in case the runtime loaded the plugin later
  cod3::render::ReportRustRenderer();  // [rust-renderer] linked or not, and its ABI (render/rust_renderer.h)
  // This program's own console config (seta lines): the campaign's FOV,
  // binds and the like don't carry over by themselves (cg_fov's default is
  // 80 here, 65 there).
  cod3::Engine::Get().SetConfigPath(user_data_root() / "cod3mp_config.cfg");
  // [mp-controls] One setting the campaign's console config does carry over:
  // the crosshair choice (game/mp/controls_mp.h). The campaign's userdata:
  // this program's when the command line or the environment set it (a
  // relaunch passes the campaign's command line on), else cod3.toml's
  // user_data_root, else the folder's userdata/.
  {
    std::filesystem::path campaign_userdata = cod3::user_root::DataRoot() / "userdata";  // [rexglue-native-io]
    const auto source = rex::cvar::GetFlagSource("user_data_root");
    if ((source == rex::cvar::Source::kCommandLine || source == rex::cvar::Source::kEnvironment) &&
        !rex::cvar::GetFlagByName("user_data_root").empty())
      campaign_userdata = user_data_root();
    else if (g_shared_settings)
      if (const auto chosen = SharedString(*g_shared_settings, "", "user_data_root");
          chosen && !chosen->empty())
        campaign_userdata = cod3::Utf8ToPath(*chosen);
    cod3::mpcontrols::TakeCampaignCrosshair(campaign_userdata / "cod3_config.cfg");
  }
  // [f2-menus] 2026-11-11 The language settings (Text, Voices, Console language, Text by kind) follow between the
  // programs: a change made here goes into the campaign's cod3.toml too, and one put back to the game's own there
  // is the game's own here (ui/hud_overlay.h ShareLanguageSettings; owner 14:00).
  cod3::ui::ShareLanguageSettings(cod3::user_root::DataRoot() / "cod3.toml", config_path_,  // [rexglue-native-io]
                                  g_shared_settings_newer);
  cod3::ui::GameConsole::Get().SetUserDir(user_data_root());
  // While the console is open, or one of the windows wants the keyboard or
  // the mouse, the game gets no input.
  if (auto* input = static_cast<rex::input::InputSystem*>(runtime()->input_system())) {
    if (!REXCVAR_GET(cod3_test_input).empty())
      input->AddDriver(std::make_unique<cod3::ScriptedInputDriver>(REXCVAR_GET(cod3_test_input)));
    // [mp-menus] Each player's kind of controller for the prompts
    // (cod3_glyph_style auto, game/button_prompts.h).
    cod3::prompts::SetInputSystem(input);
    input->SetActiveCallback([this]() {
      if (cod3::ui::GameConsole::IsOpen()) return false;
      auto* drawer = imgui_drawer();
      if (!drawer || !drawer->HasDialogs()) return true;
      return !drawer->GetIO().WantCaptureMouse && !drawer->GetIO().WantTextInput;
    });
  }
  // Console quit / exit: save and end, like the window's close button.
  cod3::ui::GameConsole::Get().SetQuitHandler([this]() {
    app_context().CallInUIThreadDeferred([this]() { SaveAndExit("quit from the console"); });
  });
  // [mp-menus] QUIT TO DESKTOP in the main menu and the pause menus, once
  // confirmed in the game's message box (game/mp/menus_mp.cpp), the same way.
  cod3::pcmenu::SetQuitToDesktopHandler([this]() {
    app_context().CallInUIThreadDeferred([this]() { SaveAndExit("quit to desktop from the game's menu"); });
  });
  // [menus-categories] A video setting changed in Pause > OPTIONS > VIDEO
  // (game/menu_video_rows.cpp, on the game thread): cod3mp.toml saved on the
  // UI thread like F2's Save, as the campaign does for its own pages.
  cod3::videomenu::SetSaveHandler([this]() {
    // [rexglue-native thread2] 2026-12-01 A row a player stepped (any player in split-screen): a person's change,
    // which lifts SDK 0325's hold on a cod3mp.toml that couldn't be read at start (kept as cod3mp.toml.bad).
    cod3::Engine::NoteSettingChangedByPerson();
    app_context().CallInUIThreadDeferred([this]() {
      try {
        rex::cvar::SaveConfig(config_path_);
      } catch (const std::exception& e) {
        REXLOG_WARN("cod3mp: couldn't save {}: {}", cod3::PathToUtf8(config_path_), e.what());
      }
    });
  });
  // [acct2-ocr] 2026-11-07 The pause menu's CONTROLLER rows, a controller setting that follows the Options page and
  // a split-screen player's own field of view (game/menu_controller.cpp, pad_settings.cpp, mp/options_mp.cpp) save
  // through protected_dvars::SaveSettings, as in the campaign; cod3mp never set its handler, so they waited for
  // the exit.
  cod3::protected_dvars::SetSaveHandler([this]() {
    cod3::Engine::NoteSettingChangedByPerson();  // [rexglue-native thread2] 2026-12-01 as the video rows above
    app_context().CallInUIThreadDeferred([this]() {
      try {
        rex::cvar::SaveConfig(config_path_);
      } catch (const std::exception& e) {
        REXLOG_WARN("cod3mp: couldn't save {}: {}", cod3::PathToUtf8(config_path_), e.what());
      }
    });
  });
  // [rexglue-native thread2] 2026-12-01 settings::RequestSave (game/settings_sync.h) had no handler in cod3mp, so its
  // saves did nothing: the frame limit following a console com_maxfps, and the retry of a failed cod3mp.toml save
  // (Engine::SyncWatchedCvars, about once a second). A plain save on the UI thread, as the campaign's: it also comes
  // from code on its own, so it doesn't lift SDK 0325's hold on an unreadable file.
  cod3::settings::SetSaveHandler([this]() {
    app_context().CallInUIThreadDeferred([this]() {
      try {
        rex::cvar::SaveConfig(config_path_);
      } catch (const std::exception& e) {
        REXLOG_WARN("cod3mp: couldn't save {}: {}", cod3::PathToUtf8(config_path_), e.what());
      }
    });
  });
  // A World at War name changed a port setting: save cod3mp.toml like F2's Save.
  cod3::ui::GameConsole::Get().SetSettingsChangedHandler([this]() {
    cod3::Engine::NoteSettingChangedByPerson();  // [rexglue-native thread2] 2026-12-01 a line typed: a person's
    try {
      rex::cvar::SaveConfig(config_path_);
    } catch (const std::exception& e) {
      REXLOG_WARN("cod3mp: couldn't save {}: {}", cod3::PathToUtf8(config_path_), e.what());
    }
  });
  // The sound output moved with a switch in the system's sound settings
  // (SDK patch 0050 sets audio_device on the audio thread): saved on the UI
  // thread like F2's choice.
  rex::cvar::RegisterChangeCallback("audio_device", [this](std::string_view, std::string_view) {
    app_context().CallInUIThreadDeferred([this]() {
      try {
        rex::cvar::SaveConfig(config_path_);
      } catch (const std::exception& e) {
        REXLOG_WARN("cod3mp: couldn't save {}: {}", cod3::PathToUtf8(config_path_), e.what());
      }
    });
  });
  // Screenshots for the debug log and bug reports (game/screenshot.h): the
  // game's own picture from the GPU emulation's output, as in the campaign.
  cod3::shot::Start(userdata_dir_ / "logs" / "screenshots", [this](rex::ui::RawImage& image) {
    auto* graphics = runtime() ? runtime()->graphics_system() : nullptr;
    auto* presenter = graphics ? graphics->presenter() : nullptr;
    return presenter && presenter->CaptureGuestOutput(image);
  });
  rex::audio::SetOutputGain(float(REXCVAR_GET(cod3_volume)));
  rex::cvar::RegisterChangeCallback("cod3_volume", [](std::string_view, std::string_view value) {
    rex::audio::SetOutputGain(std::clamp(std::strtof(std::string(value).c_str(), nullptr), 0.0f, 2.0f));
  });
  auto set_lfe = [](bool on) {  // cod3_audio_lfe, as the campaign
    rex::audio::SurroundMix mix;
    mix.lfe = on ? 1.0f : 0.0f;
    rex::audio::SetSurroundMix(mix);
  };
  set_lfe(REXCVAR_GET(cod3_audio_lfe));
  rex::cvar::RegisterChangeCallback("cod3_audio_lfe", [set_lfe](std::string_view, std::string_view value) {
    set_lfe(value == "true" || value == "1");
  });
  cod3::ui::GameConsole::Get().Print(
      cod3::ui::ConsoleChannel::kSystem,
      "Call of Duty 3 multiplayer, static recomp. Press ~ for the console, Shift+~ for the full console, "
      "F2 for the settings.\n");
  REXLOG_INFO("cod3mp: Call of Duty 3 multiplayer (codmp_xenonf.xex), system link over the local network");
}

// The console keys, the settings window, raw mouse aim and the HUD (the
// campaign's Cod3App::OnCreateDialogs, without what only the campaign has).
void Cod3MpApp::OnCreateDialogs(rex::ui::ImGuiDrawer* drawer) {
  // [pkg-1215] 2026-12-15 (owner: "the window's name for each game needs to just be the title of the game. This
  // includes launching MP"): the SDK titles the window "<program> <build stamp>" when it makes it; from here on it
  // is only the game's title (xplat/game_title.h), the same for the campaign and multiplayer.
  if (auto* win = window()) win->SetTitle(xplat_game_title("cod3mp"));
  (void)drawer;
  // The SDK's log viewer defaults to the backtick key: that key opens the
  // game console here too, and the log viewer moves to F10.
  if (rex::cvar::GetFlagByName("bind_console") == "Backtick") rex::cvar::SetFlagByName("bind_console", "F10");
  key_listener_.on_toggle = [this](bool shift) { ToggleConsole(shift); };
  key_listener_.on_close = [this]() { CloseConsole(); };
  key_listener_.on_settings = [this]() { ToggleSettings(); };
  key_listener_.on_fullscreen = []() { cod3::ToggleFullscreenSetting(); };  // [win-builds] 2026-12-01 res-fix rev 3.2
  hud_ = std::make_unique<cod3::ui::HudOverlay>(imgui_drawer());
  hud_->on_frame = [this]() {
    SdlTestInputTick();  // [rexglue-native thread2] 2026-12-01 src3: cod3_test_sdl_input (test only, off)
    UpdateMouseCapture();
    cod3::mousetest::UiTick();  // [rexglue-native thread2 mousehz] nothing unless a mouse test switch is set
    // [mp-menus] The OS cursor over the game's menus (game/pc_menu.h).
    if (!mouse_listener_.captured) cod3::pcmenu::UpdateCursor(window());
    if (auto* win = window()) {
      // The picture follows the window's shape live (game/ultrawide.h).
      cod3::UpdateDisplayAspect(win->GetActualPhysicalWidth(), win->GetActualPhysicalHeight());
      // [rexglue-native thread2] 2026-11-24 (SDK 0322): with the native renderer, a named resolution is the window's
      // own size (game/render_resolution.h)
      cod3::NamedResolutionSizesWindow(win);
      // A relaunch (back to the campaign) opens the window the same way (game/relaunch.h).
      cod3::NoteWindowState(win->IsFullscreen(), win->GetActualLogicalWidth(), win->GetActualLogicalHeight(),
                            win->HasFocus());
    }
    cod3::LogFramePacingOnce(window());  // one log line on the frame pacing (game/frame_rate.h)
    if (module_launched_.load(std::memory_order_acquire)) {
      cod3::mp::Tick();      // match state (game/mp/session.h)
      cod3::mpcontrols::Tick();  // [mp-controls] the crosshair choice back to the campaign
      cod3::mpmenu::Tick();  // the voice / session system check (game/mp/menus_mp.h)
    }
    // [keybinds] Keys held when an overlay or a game menu opens, or the window loses focus, are let go.
    cod3::binds::OnUiFrame();
    // [rexglue-native-f2] 2026-11-11 f2t1 the F2 window's test-only tour (ui/f2_tour.h): nothing unless
    // cod3_debug_f2_tour is set; the window opens and closes outside the drawing (deferred), as its own [x] does.
    cod3::ui::f2tour::Tick([this]() { app_context().CallInUIThreadDeferred([this]() { ToggleSettings(); }); },
                           settings_ != nullptr);
  };
  // Above the ImGui drawer (z 64) so the toggle key never reaches a text box.
  window()->AddInputListener(&key_listener_, 200);
  mouse_listener_.window = window();
  window()->AddInputListener(&mouse_listener_, 199);
  // [rexglue-native thread2 mousehz M3] 2026-12-01 while aiming, the mouse's motion goes from SDL to MouseLook as it
  // is made, outside SDL's event queue (game/mouse_filter_core.h; after [waw-decomp/bro1]'s filter in bro_pad.c).
  cod3::mousefilter::Install();
  // [mp-menus] Mouse and keyboard in the game's menus (game/pc_menu.h, as in
  // the campaign): below the two above, above ImGui and the keyboard/mouse
  // driver; never while the console or the settings window has the input.
  cod3::pcmenu::Attach(window(), 198,
                       [this]() { return cod3::ui::GameConsole::IsOpen() || settings_ != nullptr; });
  // [mp-menus] Keys in the game's button prompts (game/button_prompts.h):
  // first of all listeners, it only watches which device is in use.
  cod3::prompts::Attach(window(), 201);
  // [keybinds] Keys that call the game's own actions while you play (fire,
  // aim, use, reload ...; game/keybinds/binds.h), as in the campaign: above
  // ImGui and the keyboard/mouse driver, which then never sees them; in the
  // game's menus the keys go on to the driver (the controller rows). Nothing
  // while the console or the settings window is open, or while another ImGui
  // window has the mouse or a text box (the game's own input rule above), or
  // while the keyboard player's menu page is up (game/mp/menus_mp.h).
  cod3::binds::Attach(window(), 197, [this]() {
    if (cod3::ui::GameConsole::IsOpen() || settings_ != nullptr || cod3::mpmenu::KeyboardMenuUp()) return true;
    auto* drawer = imgui_drawer();
    return drawer && drawer->HasDialogs() && (drawer->GetIO().WantCaptureMouse || drawer->GetIO().WantTextInput);
  });
  // Fullscreen refresh rate (F2 > Video; SDK patch 0013).
  // [win-builds] 2026-11-30 audit C1: and its size, when a resolution is chosen (SDK 0324), before the first frame
  // [rexglue-native thread2] 2026-12-01 first frame: the native renderer's largest picture first, from the device it
  // will draw on (the graphics system is set up by now, the runtime not yet), so the window and the fullscreen mode
  // are asked for the chosen size here, before the first picture, not after ngl_vk has started
  cod3::LearnNativeTargetLimit(runtime_config_ ? runtime_config_->graphics.get() : nullptr);
  cod3::NamedResolutionSizesWindow(window());
  window()->SetFullscreenRefreshRate(REXCVAR_GET(cod3_refresh_rate));
}

void Cod3MpApp::ToggleConsole(bool full) {
  if (!imgui_drawer()) return;
  if (!console_) {
    console_ = std::make_unique<cod3::ui::GameConsoleDialog>(imgui_drawer(), full);
  } else if (full && !console_->full()) {
    console_->SetFull(true);
  } else {
    CloseConsole();
  }
}

void Cod3MpApp::CloseConsole() { console_.reset(); }

void Cod3MpApp::ToggleSettings() {
  if (!imgui_drawer()) return;
  if (settings_) {
    settings_->SaveIfDirty();
    settings_.reset();
    return;
  }
  settings_ = std::make_unique<cod3::ui::SettingsWindow>(imgui_drawer(), config_path_, [this]() {
    app_context().CallInUIThreadDeferred([this]() { settings_.reset(); });
  });
  settings_->set_window(window());
}

void MpConsoleKeyListener::OnKeyDown(rex::ui::KeyEvent& e) {
  // A held key repeats (prev_state): it toggles once, on the first press.
  if (e.virtual_key() == rex::ui::VirtualKey::kReturn && e.is_alt_pressed()) {  // [win-builds] 2026-12-01 rev 3.2
    if (on_fullscreen && !e.prev_state()) on_fullscreen();
    e.set_handled(true);
  } else if (e.virtual_key() == rex::ui::VirtualKey::kOem3) {  // ` and ~ on US layouts
    if (on_toggle && !e.prev_state()) on_toggle(e.is_shift_pressed());
    e.set_handled(true);
  } else if (e.virtual_key() == rex::ui::VirtualKey::kF2) {
    if (on_settings && !e.prev_state()) on_settings();
    e.set_handled(true);
  } else if (e.virtual_key() == rex::ui::VirtualKey::kEscape && cod3::ui::GameConsole::IsOpen()) {
    if (on_close) on_close();
    e.set_handled(true);
  }
}

void MpConsoleKeyListener::OnKeyChar(rex::ui::KeyEvent& e) {
  const auto c = static_cast<unsigned>(e.virtual_key());
  if (c == '`' || c == '~') e.set_handled(true);  // never type the toggle key
}

// Raw mouse aim (the campaign's MouseLookListener): the counts are added up
// here and applied once per usercmd (MouseLook::ApplyToGuest), so the event
// rate never changes the game's speed.
void MpMouseLookListener::OnMouseMove(rex::ui::MouseEvent& e) {
  if (!captured) return;
  e.set_handled(true);
  ++moves;
  // [rexglue-native thread2 mousehz M2] 2026-12-01 with the event's own timestamp (SDK patch 03xx), so acceleration
  // and the randomizer time the motion by the device (MouseLook::AddDeltaAt); without the patch, as before.
#if defined(REX_UI_MOUSE_EVENT_TIMESTAMP)
  const uint64_t stamp = e.timestamp_ns();
#else
  const uint64_t stamp = 0;
#endif
  if (relative) {
    // [rexglue-native thread2 mousehz M3] the filter handed this motion over already (this event, if it comes at
    // all, carries it for the listeners that only watch for use).
    if (cod3::mousefilter::Consuming()) return;
    cod3::MouseLook::Get().AddDeltaAt(e.dx(), e.dy(), stamp);
    return;
  }
  cod3::MouseLook::Get().AddDeltaAt(float(e.x() - prev_x), float(e.y() - prev_y), stamp);
  int32_t cx = 0, cy = 0;
  if (window && window->WarpMouseToCenter(cx, cy)) {
    prev_x = cx;
    prev_y = cy;
  } else {
    prev_x = e.x();
    prev_y = e.y();
  }
}

// Hold the pointer only while the game builds usercmds (play) and neither
// a game menu (the pause menu over play too), the console nor F2 is open.
// Player 1's view angles (pitch, yaw) in the game's client state, for the
// capture log lines: they show whether the mouse turned the view.
static std::pair<float, float> ViewAngles() {
  auto* ks = rex::system::kernel_state();
  uint8_t* base = ks && ks->memory() ? ks->memory()->virtual_membase() : nullptr;
  if (!base) return {0.0f, 0.0f};
  const uint32_t angles = cod3::addr::kClientActive + cod3::addr::kViewAnglesOffset;
  return {cod3::guest::ReadF32(base, angles), cod3::guest::ReadF32(base, angles + 4)};
}

void Cod3MpApp::UpdateMouseCapture() {
  auto* win = window();
  if (!win) return;
  // [rexglue-native thread2 mousehitch] cod3_test_mouse_virtual_capture: held without focus, nothing grabbed
  const bool virtual_capture = cod3::mousetest::VirtualCapture();
  const bool want = cod3::MouseLook::Get().WantsCapture() && (win->HasFocus() || virtual_capture) &&
                    !cod3::ui::GameConsole::IsOpen() && !settings_ && !cod3::mpmenu::KeyboardMenuUp();
  auto& m = mouse_listener_;
  if (want == m.captured) return;
  // [rexglue-native thread2 mousehz M3] the filter stops handing motion over before the mouse is let go
  if (!want) cod3::mousefilter::SetCapturing(false);
  cod3::MouseLook::Get().ClearPending();
  static bool virtual_held = false;  // [mousehitch] the hold below grabbed nothing, so the release lets nothing go
  if (want && virtual_capture) {
    m.relative = true;  // the listener's relative branch: the filter consumes, else the event's own dx/dy
    cod3::mousefilter::SetCapturing(true);
    m.captured = true;
    virtual_held = true;
    REXLOG_INFO("cod3mp: mouse held for aiming without focus or grab (cod3_test_mouse_virtual_capture)");
    return;
  }
  if (!want && virtual_held) {
    m.captured = false;
    m.relative = false;
    virtual_held = false;
    REXLOG_INFO("cod3mp: mouse let go (cod3_test_mouse_virtual_capture)");
    return;
  }
  if (want) {
    m.prev_cursor = win->GetCursorVisibility();
    win->SetCursorVisibility(rex::ui::Window::CursorVisibility::kHidden);
    win->CaptureMouse();
    m.relative = win->SetRelativeMouseMode(true);
    if (!m.relative) win->WarpMouseToCenter(m.prev_x, m.prev_y);
    cod3::mousefilter::SetCapturing(m.relative);  // [mousehz M3] relative mode only: re-centering is measured here
    m.captured = true;
    m.moves = 0;
    m.view_at_capture = ViewAngles();
    REXLOG_INFO("cod3mp: mouse captured for aiming ({}); view pitch {:.1f}, yaw {:.1f}",
                m.relative ? "relative mode" : "recentering", m.view_at_capture.first,
                m.view_at_capture.second);
  } else {
    if (m.relative) win->SetRelativeMouseMode(false);
    win->ReleaseMouse();
    win->SetCursorVisibility(m.prev_cursor);
    m.captured = false;
    m.relative = false;
    const auto now = ViewAngles();
    REXLOG_INFO("cod3mp: mouse released after {} motion events; view pitch {:.1f} -> {:.1f}, yaw {:.1f} -> {:.1f}",
                m.moves, m.view_at_capture.first, now.first, m.view_at_capture.second, now.second);
  }
}

void Cod3MpApp::SaveAll() {
  if (settings_) settings_->SaveIfDirty();
  // [rexglue-native thread2] 2026-12-01 A console com_maxfps change still inside SyncWatchedCvars' one-second wait:
  // its cod3_max_fps goes into the settings file now, not by a save asked of the UI thread that may never run. A save
  // that failed earlier (SDK 0325) is tried once more too. Neither writes over a file SDK 0325 holds (one that
  // couldn't be read at start, with no setting changed by a person since): SaveConfig itself refuses.
  bool save_settings_file = cod3::Engine::Get().TakePendingSettingsSave();
#ifdef REX_CVAR_REPLACE_FILE_CONTENTS
  save_settings_file |= rex::cvar::HasConfigSaveProblem();
#endif
  if (save_settings_file) {
    try {
      rex::cvar::SaveConfig(config_path_);
    } catch (const std::exception& e) {
      REXLOG_WARN("cod3mp: couldn't save {}: {}", cod3::PathToUtf8(config_path_), e.what());
    }
  }
  cod3::Engine::Get().SaveConfig();
  cod3::mpcontrols::Flush();  // [mp-controls] the crosshair choice into the campaign's config
}

void Cod3MpApp::SaveAndExit(const char* why) {
  SaveAll();
  EndProcess(why);
}

void Cod3MpApp::OnConfigureFonts(ImFontAtlas* atlas) { cod3::ui::ConfigureFonts(atlas); }

void Cod3MpApp::OnConfigureStyle(ImGuiStyle& imgui_style, rex::ui::Style& ui_style) {
  cod3::ui::ApplyTheme(imgui_style);
  const auto& p = cod3::ui::CurrentPalette();
  ui_style.settings.warning = p.warn;
  ui_style.console.completion_highlight = ImVec4(p.accent.x, p.accent.y, p.accent.z, 0.45f);
}

bool Cod3MpApp::OnWindowCloseRequested() { SaveAndExit("window closed"); }

// The game's main thread ended by itself: multiplayer's way back to the
// campaign (its `reboot` command launches default.xex), its own restart, or
// the dashboard. As in the campaign, a launch starts the program asked for
// with the game's launch data (game/relaunch.h), and the process ends here.
void Cod3MpApp::OnGuestThreadExit(rex::system::XThread* thread) {
  (void)thread;
  const bool relaunch = cod3::RelaunchRequested();
  StartExitWatchdog("game exited");
  app_context().CallInUIThread([this, relaunch]() {
    SaveAll();
    if (auto* win = window())
      cod3::NoteWindowState(win->IsFullscreen(), win->GetActualLogicalWidth(), win->GetActualLogicalHeight(),
                            win->HasFocus());
    if (relaunch && cod3::Relaunch(userdata_dir_)) EndProcess("the new instance takes over");
    EndProcess("the game ended");
  });
}

// Before the game's first instruction: the controls block the campaign
// handed over (MP_ReadLaunchData 0x82415AA0 reads it).
void Cod3MpApp::OnPostLaunchModule(rex::system::XThread* thread) {
  (void)thread;
  cod3::RestoreLaunchData(userdata_dir_);
  module_launched_.store(true, std::memory_order_release);
}

void Cod3MpApp::OnShutdown() {
  StartExitWatchdog("shutting down");
  cod3::ngl_side::StopPictureQueue();  // [microstutter] 2026-12-21: before the presenter goes
  cod3::shot::Stop();  // before the GPU emulation's presenter goes
  console_.reset();
  if (settings_) settings_->SaveIfDirty();
  settings_.reset();
  hud_.reset();
  if (window()) {
    if (mouse_listener_.captured) {
      window()->SetRelativeMouseMode(false);
      window()->ReleaseMouse();
    }
    cod3::binds::Detach(window());  // [keybinds]
    cod3::pcmenu::Detach(window());  // [mp-menus]
    cod3::prompts::Detach(window());  // [mp-menus]
    window()->RemoveInputListener(&mouse_listener_);
    window()->RemoveInputListener(&key_listener_);
  }
  cod3::Engine::Get().SaveConfig();
  cod3::mpcontrols::Flush();  // [mp-controls]
}
