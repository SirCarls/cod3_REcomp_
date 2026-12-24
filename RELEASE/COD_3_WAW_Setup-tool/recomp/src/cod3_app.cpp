// cod3 - host application: wires the console, config and input gating.

#include "cod3_app.h"
#include <xplat/game_title.h>  // [pkg-1215] 2026-12-15 the window title every game shares

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <mutex>
#include <system_error>
#include <string_view>
#include <thread>
#include <typeinfo>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <timeapi.h>
#endif

#include <SDL3/SDL.h>
#include <rex/audio/downmix.h>
#include <rex/cvar.h>
#include <rex/cvar_file.h>
#include <rex/filesystem.h>
#include <rex/input/input_system.h>
#include <rex/logging.h>
#include <rex/ui/imgui_drawer.h>
#include <rex/ui/presenter.h>
#include <rex/graphics/xenos.h>
#include <rex/runtime.h>
#include <rex/system/gpu_plugin.h>
#include <rex/ui/window.h>

#include "app_defaults.h"
#include "util.h"
#include "user_root.h"  // [rexglue-native-io] 2026-11-16: userdata where it can be written
#include "game/engine.h"
#include "game/mouse_filter.h"  // [rexglue-native thread2 mousehz M3] motion outside SDL's queue
#include "game/mouse_look.h"
#include "game/mouse_test.h"  // [rexglue-native thread2 mousehz] test switches (cod3_test_mouse_feed ...)
#include "game/pc_menu.h"
#include "game/button_prompts.h"
#include "game/color_output.h"
#include "game/console_budgets.h"  // [rexglue-native thread2] 2026-12-01 F5
#include "game/decomp_trace.h"
#include "game/diagnostics.h"
#include "game/frame_rate.h"
#include "game/hd_textures.h"
#include "game/keybinds/binds.h"  // [keybinds]
#include "game/menu_video.h"
#include "game/multiplayer.h"
#include "game/protected_dvars.h"  // [movement]
#include "game/relaunch.h"
#include "game/render_resolution.h"
#include "game/ngl_side.h"  // [acct2-bro] cod3_native_vulkan
#include "game/screenshot.h"
#include "game/settings_sync.h"
#include "game/ultrawide.h"
#include "game/voice_language.h"  // [voice]
#if !defined(COD3_MP)
#include "game/font_fill.h"  // [acct2-ocr]
#include "game/text_language.h"  // [acct2-ocr]
#include "ui/text_overlay.h"  // [acct2-ocr]
#endif
#include "game/watchdog.h"
#include "render/native_compare.h"  // [rexglue-native] 2026-11-09 the native renderer's live A/B compare
#include "render/rust_renderer.h"  // [rust-renderer]
#include "test_input.h"
#include "ui/problem_log.h"
#include "ui/start_problem.h"  // [acct2-decomp] Windows: a start that fails says why
#include "ui/theme.h"
#include "ui/f2_tour.h"  // [rexglue-native-f2] 2026-11-11 f2t1 the F2 window's test-only tour (cod3_debug_f2_tour, off)
#include "generated/default/cod3_init.h"
#define XPLAT_DISC_PROGRAM_FILE "generated/cod3_disc_program.inc"  // [portable-1221] written by the setup tool
#include <xplat/disc_program_rex.hpp>  // [portable-1221] 2026-12-22 is the game folder from the disc this was made from?

REXCVAR_DEFINE_INT32(cod3_settings_version, 0, "cod3",
                     "Which one-time fixes of saved settings have run (set by the game)");

REXCVAR_DEFINE_DOUBLE(cod3_volume, 1.0, "cod3/Audio",
                      "Master volume: 0 silent, 1 as the game mixes it (World at War: snd_volume)")
    .range(0.0, 2.0)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

// The game's 5.1 mix repeats the rear channels in its LFE (subwoofer) slot:
// in Saint-Lo the slot matched the rear left channel sample for sample
// (correlation 0.997) and held no bass at all. On the console a receiver's
// subwoofer filter or the console's stereo downmix keeps it from being
// heard; a 6-channel output that folds LFE into its speakers (a virtual 5.1
// device under PipeWire, which mixes LFE in by default) played every rear
// sound a second time from the middle. Off, the LFE slot is dropped, as the
// SDK's stereo fold already drops it.
REXCVAR_DEFINE_BOOL(cod3_audio_lfe, false, "cod3/Audio",
                    "Send the game's LFE channel to a 5.1 output (in Call of Duty 3 it only repeats the "
                    "rear channels: off unless comparing)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_BOOL(cod3_no_gpu, false, "cod3",
                    "Run without GPU emulation (no picture; for debugging boot issues)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

std::unique_ptr<rex::ui::WindowedApp> Cod3App::Create(rex::ui::WindowedAppContext& ctx) {
  return std::unique_ptr<Cod3App>(new Cod3App(ctx, "cod3", PPCImageConfig));
}

REXCVAR_DEFINE_STRING(cod3_test_input, "", "cod3",
                      "Scripted controller input for automated testing (see src/test_input.h)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

REXCVAR_DECLARE(bool, cod3_raw_mouse);
REXCVAR_DECLARE(double, cod3_refresh_rate);

namespace {
// The game's own default for a setting (app_defaults.h): the value it has
// until the player chooses another, the one F2's Reset buttons go back to and
// the one cod3.toml leaves out. So a player who picks the SDK's own value
// (keyboard and mouse off, resolve readback off) keeps it: before, the file
// left that value out as "the default" and this put the game's back at every
// start (rex/cvar_file.h, SDK patch 0042).
void SetDefault(const char* name, const char* value) {
  if (rex::cvar::GetFlagInfo(name) && !rex::cvar::SetDefaultValue(name, value))
    REXLOG_WARN("cod3: {} doesn't take the default '{}'", name, value);
}

// Ends the process at once. Every way out of the game (window close button,
// console quit, the game ending by itself) saves the settings first and then
// comes here, instead of the SDK's teardown of the emulated console:
//  - The game's threads never all stop. Three of the four job workers stay
//    blocked on their auto-reset event (game/job_wake.cpp): stopping the
//    title (KernelState::TerminateTitle) sets every event once, and a set
//    auto-reset event lets only one waiter go.
//  - With those threads still waiting, the teardown hangs. When the game
//    ends by itself (the Multiplayer item asked for codmp_xenonf.xex, the
//    dashboard, a failed reboot), the SDK destroys the window before the
//    input system, and the keyboard/mouse driver then calls into the freed
//    window from its destructor and blocks for good (gdb: ~MnkInputDriver ->
//    CallInUIThreadSynchronous on the dead window's context). That was the
//    "shutdown stalled" after 5 s.
// Nothing in that teardown keeps data: the game writes its files straight to
// the OS (pwrite / WriteFile), the shader cache is flushed every frame, and
// the port's settings are saved before this. The SDK's own window close
// ends the process the same way (std::_Exit after stopping the title).
[[noreturn]] void EndProcess(const char* why) {
  REXLOG_INFO("cod3: {}; exiting", why);
  rex::FlushLogging();
#ifdef _WIN32
  // Hand the mouse back in case the game was holding it, and end with
  // TerminateProcess: std::_Exit is ExitProcess there, which still runs every
  // DLL's detach code after the other threads are gone and can hang on a
  // lock one of them held.
  ClipCursor(nullptr);
  TerminateProcess(GetCurrentProcess(), 0);
#endif
  std::_Exit(0);
}

// A safety net for a path that still runs the SDK's teardown (OnShutdown),
// or a UI thread that never gets to EndProcess: once shutdown has taken this
// long the process ends anyway instead of staying behind without a window
// (the "ghost" in the task manager / system monitor). Settings are saved
// before it starts.
constexpr auto kExitGrace = std::chrono::seconds(5);
std::once_flag g_exit_watchdog;

void StartExitWatchdog(const char* why) {
  std::call_once(g_exit_watchdog, [why] {
    REXLOG_INFO("cod3: {}; the process ends within {} s even if a game thread hangs", why,
                kExitGrace.count());
    std::thread([] {
      std::this_thread::sleep_for(kExitGrace);
      REXLOG_WARN("cod3: shutdown stalled (a game thread didn't stop)");
      EndProcess("ending the process");
    }).detach();
  });
}
}  // namespace

// Portable layout: everything lives in one folder, never in the read-only
// AppImage mount. The executable sits either in that folder, in its bin/
// subfolder (setup tool layout; bin-windows/ for a Windows build made on
// Linux), or is an AppImage file placed in it:
//   <root>/assets        extracted game data      (game_data_root)
//   <root>/data          the setup tool's rips; data/cod3/hd_textures (game/hd_textures.h)
//   <root>/userdata      saves, console config, caches
//   <root>/cod3.toml     recomp settings (F2 window)
void Cod3App::OnConfigurePaths(rex::PathConfig& paths) {
#ifdef _WIN32
  // [acct2-decomp] The game's name on message boxes, and a last word for an
  // error nothing caught (ui/start_problem.h).
  cod3::start_problem::Install("Call of Duty 3", "cod3.exe", "cod3.log");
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
    if (std::filesystem::exists(c / "assets" / "default.xex", ec)) {
      root = c;
      break;
    }
  }
  root_dir_ = root;
  if (paths.game_data_root.empty() && std::filesystem::exists(root / "assets" / "default.xex"))
    paths.game_data_root = root / "assets";
  // [cod3mp] Where the Multiplayer item looks for the disc's multiplayer files.
  cod3::mp::SetGameDataRoot(paths.game_data_root.empty() ? root / "assets" : paths.game_data_root);
  // [voice] Where the Voices setting finds other discs' sound banks.
  cod3::voice::SetGameDataRoot(paths.game_data_root.empty() ? root / "assets" : paths.game_data_root);
#if !defined(COD3_MP)
  // [acct2-ocr] Where the Text setting finds text/<language>.txt.
  cod3::text::SetGameDataRoot(paths.game_data_root.empty() ? root / "assets" : paths.game_data_root);
  cod3::font_fill::SetGameDataRoot(paths.game_data_root.empty() ? root / "assets" : paths.game_data_root);
  cod3::text_overlay::SetGameDataRoot(paths.game_data_root.empty() ? root / "assets" : paths.game_data_root);
  // [claude-9b-think] Where the PC's film player finds the films (game/native_movies.h). [native1201] 2026-12-01
  cod3::movies::SetFilmsRoot(paths.game_data_root.empty() ? root / "assets" : paths.game_data_root);
#endif
  // [rexglue-native-io] 2026-11-16, [setup-layout] 2026-11-24 (owner: "it should be portable."): userdata/ and the
  // settings stay in the game folder; one that can't be written ends the game with a message saying to move it
  // (user_root.h). A user_data_root given on the command line still wins.
  cod3::user_root::DataRoot() = root;
  const std::filesystem::path data_root =
      rex::cvar::GetFlagByName("user_data_root").empty() ? cod3::user_root::Pick(root) : root;
  if (rex::cvar::GetFlagByName("user_data_root").empty()) {
    paths.user_data_root = data_root / "userdata";           // [rexglue-native-io]
    paths.cache_root = data_root / "userdata" / "cache";     // [rexglue-native-io]
  }
  userdata_dir_ = paths.user_data_root.empty() ? data_root / "userdata" : paths.user_data_root;  // [rexglue-native-io]
  paths.config_path = data_root / "cod3.toml";  // [rexglue-native-io]
  config_path_ = paths.config_path;

  // Without a log_file the SDK logs into <executable folder>/logs, which is
  // read-only inside an AppImage (creating it throws and the game exits
  // before opening a window). Log into userdata/logs/ instead; a log_file
  // from the command line still wins. (This runs before cod3.toml is read,
  // and a value set here outranks the file's, so a moved or copied game
  // folder logs into its own userdata/logs.) Forward slashes: a Windows
  // "C:\..." path in cod3.toml (see PathToUtf8Generic in util.h).
  if (const auto source = rex::cvar::GetFlagSource("log_file");
      source != rex::cvar::Source::kCommandLine && source != rex::cvar::Source::kEnvironment) {
    const auto user_dir = paths.user_data_root.empty() ? data_root / "userdata" : paths.user_data_root;  // [rexglue-native-io]
    std::error_code ec;
    std::filesystem::create_directories(user_dir / "logs", ec);
#ifdef _WIN32
    // [acct2-decomp] A name the SDK's log can open (generic_string() threw for
    // a character outside the system's code page), or a message box saying
    // what to do and the end of the program (ui/start_problem.h).
    rex::cvar::SetFlagByName("log_file", cod3::start_problem::LogFileOrStop(user_dir / "logs" / "cod3.log"));
#else
    rex::cvar::SetFlagByName("log_file", (user_dir / "logs" / "cod3.log").generic_string());
#endif
  }
#ifdef REX_LOG_FLUSH_LEVEL_FLAG
  // [rexglue-native thread2] 2026-12-08 loadchoke (SDK 0341): the log file is flushed by warnings and errors (and
  // the crash, watchdog and exit paths' own FlushLogging) at once, and by a flush every second; info lines no longer
  // make a write to the disk each on the thread that logs them. That write ran on the game's main thread and on the
  // native renderer's worker (whose frame the game's list send waits for): about 1,200 lines in the second after a
  // level load, each a separate write to userdata/logs (a FUSE drive for a game kept on an NTFS disk under Linux),
  // and one write stalled the worker 424 ms (helpers/loadchoke/LOADCHOKE.md, C2). Defaults only: a command line or
  // cod3.toml value wins (--log_flush_level=info gives the old behavior).
  SetDefault("log_flush_level", "warn");
  SetDefault("log_flush_interval", "1");
#endif
}

void Cod3App::OnPreSetup(rex::RuntimeConfig& config) {
  // F2 > Console > Problems: every warning and error from here on (ui/problem_log.h).
  cod3::ui::ProblemLog::Get().Install();
  // [portable-1221] 2026-12-22: are the game's files from the disc this build was made from?
  xplat::StopUnlessDiscProgramFits("cod3", xplat_this_disc_program, game_data_root());
  // [rexglue-native-io] 2026-11-16: where the player's files went when the game folder can't be written (user_root.h).
  if (const std::string note = cod3::user_root::TakeNote(); !note.empty())
    REXLOG_WARN("cod3: {}", note);
  else
    REXLOG_INFO("cod3: userdata {}, settings {}", cod3::PathToUtf8(userdata_dir_), cod3::PathToUtf8(config_path_));
  runtime_config_ = &config;  // its GPU plugin is loaded right after this (render resolution)
  // The game's name in the system's sound settings (PipeWire, PulseAudio:
  // the stream's application name; the SDK's is "rexglue"). SDL reads this
  // hint before the SDK's app metadata; SDL_APP_NAME in the environment still
  // wins. The output device itself is F2's Sound output (audio_device).
  SDL_SetHint(SDL_HINT_APP_NAME, "Call of Duty 3");
  // Before the window opens: the guest display shape the port sets for wide
  // pictures (game/ultrawide.h) would otherwise also size the window.
  cod3::ForgetSavedDisplayShape();
  // The GPU plugin is a library loaded by name from the program's folder
  // (librexgpu-<name>.so, rexgpu-<name>.dll): only a plain name, so a
  // setting (cod3.toml can be shared) never loads one from anywhere else.
  if (!config.gpu_plugin.empty() &&
      (config.gpu_plugin.size() > 32 ||
       !std::all_of(config.gpu_plugin.begin(), config.gpu_plugin.end(), [](char c) {
         return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-';
       }))) {
    REXLOG_WARN("cod3: gpu_plugin '{}' isn't a plain plugin name; using xenos", config.gpu_plugin);
    config.gpu_plugin = "xenos";
  }
  // The guest command line goes to CoD3's Com_Init, which runs "+set" there
  // as forced writes (past the cheat protection) and copies the whole line
  // into a fixed buffer without a length check. The port passes nothing.
  if (!rex::cvar::GetFlagByName("cl").empty()) {
    REXLOG_WARN("cod3: the guest command line (cl) isn't used; use --cod3_autoexec for console "
                "commands");
    rex::cvar::SetFlagByName("cl", "");
  }
  // The game's own files (assets/) stay read-only, as on the disc (the game
  // writes only to its saves and userdata/).
  if (rex::cvar::GetFlagByName("allow_game_relative_writes") == "true") {
    REXLOG_WARN("cod3: allow_game_relative_writes isn't used; the game's files stay read-only");
    rex::cvar::SetFlagByName("allow_game_relative_writes", "false");
  }
  // Use the Xenos GPU plugin unless the user picked one (or asked for none).
  if (config.gpu_plugin.empty() && !REXCVAR_GET(cod3_no_gpu)) config.gpu_plugin = "xenos";
  // [acct2-bro] the GPU emulation off, the game drawn by the native Vulkan renderer (ngl_vk; game/ngl_side.h).
  // [rexglue-native thread2] 2026-12-01 native-only: the only renderer; when it can't start, StartNativeVulkan says
  // what is missing and ends the program, so the SDK never loads the emulated GPU after this.
  cod3::ngl_side::StartNativeVulkan(config);
  // [rust-renderer] cod3_renderer rust: the plugin's host backend, no GPU emulation (render/rust_renderer.h).
  cod3::render::StartHostBackend(config);
  // [rexglue-native thread2] 2026-12-01 native-only: the Windows graphics API choice (Direct3D 12 or the emulated
  // GPU on Vulkan, cod3_graphics_api) was here; Windows draws natively with Vulkan, as Linux does.

  auto set_default = SetDefault;

  // windows-fps: Windows sleeps in steps of the system timer's tick, 15.6 ms
  // unless a program asks for 1 ms; the vblank timer, the GPU emulation's
  // waits and the frame limiter all sleep in 1 ms steps. This asks for 1 ms
  // and keeps it while Windows 11 thinks the window is hidden
  // (game/frame_rate.h). Nothing to do on Linux.
  cod3::SetUpHostTiming();
  // Frame rate: com_maxfps is the only limit (game/frame_rate.h). The game
  // waits for a vblank before showing each frame, so at a 60 Hz vblank a
  // frame that takes a little over 16.7 ms waits for the next one and the
  // frame rate drops straight to 30. The vblank interrupts run at 1000 Hz
  // instead, which never holds a frame back by more than a millisecond.
  // The video mode the game sees stays at the 60 Hz it was made for.
  if (auto* info = rex::cvar::GetFlagInfo("video_mode_refresh_rate");
      info && info->source != rex::cvar::Source::kCommandLine &&
      info->source != rex::cvar::Source::kEnvironment)
    rex::cvar::SetFlagByName("video_mode_refresh_rate", "60");  // older builds saved the fps here
  // (guest_vblank_rate and the other GPU settings exist only once the GPU
  // plugin is loaded: ApplyGpuDefaults.)

  // Test switches act for one start only. An older build saved them into
  // cod3.toml with everything else given on the command line (SDK patch 0042
  // stops that), and from there an autoexec ran at every start.
  for (const char* name : {"cod3_autoexec", "cod3_autoexec_delay", "cod3_test_input",
                           "cod3_test_fov_script", "cod3_test_fov_cgame"}) {
    if (rex::cvar::GetFlagSource(name) != rex::cvar::Source::kConfig) continue;
    REXLOG_INFO("cod3: {} from cod3.toml not used (a test switch: give it on the command line)", name);
    rex::cvar::ResetToDefault(name);
  }
  // [claude-9b] The same for opening behind other windows (game/relaunch.h).
  cod3::UseStartInBackgroundAsLaunchOptionOnly();

  // PC-style controls out of the box: keyboard + raw mouse aim with World at
  // War-like binds, and the GPU settings known to suit this title
  // (app_defaults.h; each only while the user hasn't set it).
  for (const auto& d : cod3::kControlDefaults) {
    if (std::string_view(d.cvar) == "mnk_mouse" && !REXCVAR_GET(cod3_raw_mouse)) continue;
    set_default(d.cvar, d.value);
  }
  for (const auto& d : cod3::kKeybindDefaults) set_default(d.cvar, d.value);
  // [keybinds] Binoculars and sprint / hold breath are keys of their own in
  // the campaign (game/keybinds/binds.h): no key presses the controller's
  // left stick click or D-pad by default, and a player's own keys there move
  // to those actions once (saved).
  for (const auto& d : cod3::kCampaignKeybindDefaults) set_default(d.cvar, d.value);
  cod3::binds::MigrateSettings(config_path_);
  cod3::budgets::MigrateGrassSetting();  // [rexglue-native thread2] 2026-12-01 F5: cod3_grass_patches carried over
  cod3::KeepMouseResampleOn();  // [rexglue-native thread2] 2026-12-07 even mouse turning always on (game/mouse_look.h)
}

// The GPU plugin's settings (vblank rate, resolve readback ...) only exist
// once the plugin is loaded, which happens after OnPreSetup. Setting them in
// OnPreSetup silently did nothing, so the vblank stayed at 60 Hz and capped
// the frame rate at 60 whatever com_maxfps said (owner, 2026-10-10).
bool Cod3App::ConstructRuntime(const rex::PathConfig& paths) {
  ApplyGpuDefaults();
  ApplyRenderResolution();
  // The HD texture pack (game/hd_textures.h): the SDK's texture replacement
  // setting is the GPU plugin's, so it exists only now, and the GPU reads it
  // when it starts below.
  cod3::ApplyHdTextures(root_dir_, runtime_config_ && runtime_config_->graphics);
  // The session header and the log detail (game/diagnostics.h).
  cod3::diag::Start(userdata_dir_ / "logs");
  // The hang watchdog and, on Windows, the crash logger (game/watchdog.h).
  cod3::watchdog::Start();
  // The decomp trace build only: its session folder and writer (game/decomp_trace.h).
  cod3::trace::Start(userdata_dir_);
  return rex::ReXApp::ConstructRuntime(paths);
}

// The render resolution (render_resolution.h): natively the game draws the
// window's or screen's size itself (no MSAA, no scaling); only above what the
// emulated EDRAM holds does the GPU's draw scale make up the rest. Planned
// here before the GPU starts; later changes are live switches.
void Cod3App::ApplyRenderResolution() {
  if (render_plan_applied_ || !rex::cvar::GetFlagInfo("resolution_scale")) return;
  render_plan_applied_ = true;

  // The larger emulated EDRAM (SDK patch 0010) needs the edited resolve
  // shaders, which only the Vulkan backend has (c3w/sdk_shaders.py).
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
  // The screen when fullscreen, else the window: the size for "auto" and the
  // shape for an "auto" picture shape (game/ultrawide.h).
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

  // The same plan a live change makes (game/render_resolution.h): native,
  // or the GPU's scale above what the EDRAM holds.
  const cod3::RenderPlan plan = cod3::PlanForView(choice, view_width, view_height);
  cod3::SetRenderPlan(plan);

  const std::string scale = std::to_string(plan.scale);
  rex::cvar::SetFlagByName("resolution_scale", scale);
  rex::cvar::SetFlagByName("draw_resolution_scale_x", scale);
  rex::cvar::SetFlagByName("draw_resolution_scale_y", scale);
  if (choice == "original") {
    // The Xbox 360's own 1040x624 at scale 1, stretched to the screen; for comparing and as a fallback.
    // [rexglue-native thread2] 2026-12-07 lowspec: its 2x MSAA only with cod3_game_msaa (render_resolution.cpp)
    REXLOG_INFO("cod3: render resolution original: the game draws its own 1040x624{}, stretched to {}x{} on screen",
                plan.msaa ? " with its 2x MSAA (cod3_game_msaa)" : ", no MSAA", plan.display_width,
                plan.display_height);
    return;
  }
  REXLOG_INFO("cod3: render resolution {} ({} method) for {} {}x{} (shape {:.3f}:1; EDRAM {} tiles): "
              "the game draws {}",
              plan.choice, cod3::RenderMethodName(plan.method), view_source, view_width, view_height,
              aspect, plan.edram_tiles, cod3::DescribePlan(plan));
  if (!plan.note.empty()) REXLOG_INFO("cod3: render resolution: {}", plan.note);
}

void Cod3App::ApplyGpuDefaults() {
  // The game waits for a vblank before showing each frame; at the video
  // mode's 60 Hz that is a hidden 60 fps cap (and a frame just over 16.7 ms
  // waits for the next one: 30 fps). At 1000 Hz it never holds a frame back
  // by more than a millisecond, and com_maxfps is the only limit.
  if (rex::cvar::GetFlagInfo("guest_vblank_rate"))
    SetDefault("guest_vblank_rate", "1000");
  else
    SetDefault("vsync", "false");  // SDK without patch 0008: same 1000 Hz vblank
  // [rexglue-native thread2] 2026-12-07 lowspec: the emulated GPU's defaults (app_defaults.h kVideoDefaults: resolve readback, memory re-sends,
  // asynchronous pipelines) are gone with it: the host backend reads none of them.
  // [color] The picture's colors: matched to the display or BT.709 (game/color_output.h).
  cod3::ApplyColorSpace();

  // [rexglue-native thread2] 2026-12-07 lowspec (owner: "Nothing should be using the game's MSaa for 2x's"): the one-time fix of settings
  // version 2 is gone. It set the emulated GPU's native_2x_msaa back on in a saved file (the game's own 2x MSAA drawn as
  // real 2x); the native renderer draws none of the game's targets, so nothing reads it.
  // Version 3: the game's own 2x MSAA off in a file that kept the old default. cod3_game_msaa was -1 (the plan's
  // choice: on for "Xbox 360 original"); it is 0 now. A saved -1 is the old default and becomes 0; a saved 1 (r_aaSamples
  // 2, or the file edited) was chosen and stays; a file without the line already reads 0. Saved once, said once.
  if (REXCVAR_GET(cod3_settings_version) < 3) {
    REXCVAR_SET(cod3_settings_version, 3);
    if (rex::cvar::GetFlagByName("cod3_game_msaa") == "-1") {
      rex::cvar::SetFlagByName("cod3_game_msaa", "0");
      REXLOG_INFO("cod3: settings version 3: cod3_game_msaa -1 (the old default) is now 0: the game's own 2x MSAA "
                  "is off; the native renderer's MSAA is cod3_native_msaa");
    } else {
      REXLOG_INFO("cod3: settings version 3: cod3_game_msaa {} kept", rex::cvar::GetFlagByName("cod3_game_msaa"));
    }
    try {
      rex::cvar::SaveConfig(config_path_);
    } catch (const std::exception& e) {
      REXLOG_WARN("cod3: couldn't save {}: {}", cod3::PathToUtf8(config_path_), e.what());
    }
  }

  if (!gpu_defaults_logged_ && rex::cvar::GetFlagInfo("readback_resolve")) {
    gpu_defaults_logged_ = true;
    const std::string vblank = rex::cvar::GetFlagByName("guest_vblank_rate");
    REXLOG_INFO("cod3: guest vblank {} (vsync {}), readback_resolve {}, starting com_maxfps {}",
                vblank.empty() ? "1000 Hz via vsync off (SDK without patch 0008)" : vblank + " Hz",
                rex::cvar::GetFlagByName("vsync"),
                rex::cvar::GetFlagByName("readback_resolve"), rex::cvar::GetFlagByName("cod3_max_fps"));
  }
}

void Cod3App::OnPostSetup() {
  ApplyGpuDefaults();   // again, in case the runtime loaded the plugin later
  cod3::render::ReportRustRenderer();  // [rust-renderer] linked or not, and its ABI (render/rust_renderer.h)
  auto& engine = cod3::Engine::Get();
  engine.SetConfigPath(user_data_root() / "cod3_config.cfg");
  cod3::ui::GameConsole::Get().SetUserDir(user_data_root());
  // [claude-9b-think] The prompts' keyboard-and-mouse texts by string key (game/button_prompts.h).
  cod3::prompts::LoadPromptText(user_data_root());

  // While the console is open the game gets no controller / keyboard input.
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
      // Typing into a text box (F2 > Console's input line) never reaches the game either.
      return !drawer->GetIO().WantCaptureMouse && !drawer->GetIO().WantTextInput;
    });
  }

  // Console quit / exit: save and end, like the window's close button.
  cod3::ui::GameConsole::Get().SetQuitHandler([this]() {
    app_context().CallInUIThreadDeferred([this]() { SaveAndExit("quit from the console"); });
  });

  // A World at War name changed a port setting (sensitivity, r_mode ...):
  // save the settings file like F2's Save does.
  cod3::ui::GameConsole::Get().SetSettingsChangedHandler([this]() {
    // [rexglue-native thread2] 2026-12-01 A line typed in the console is a person's change: a cod3.toml that
    // couldn't be read at start is saved over from now on (SDK 0325; kept as cod3.toml.bad).
    cod3::Engine::NoteSettingChangedByPerson();
    try {
      rex::cvar::SaveConfig(config_path_);
    } catch (const std::exception& e) {
      REXLOG_WARN("cod3: couldn't save {}: {}", cod3::PathToUtf8(config_path_), e.what());
    }
  });
  // The pause menu's QUIT TO DESKTOP, confirmed (game thread): save and end
  // like the window's close button.
  cod3::pcmenu::SetQuitToDesktopHandler([this]() {
    app_context().CallInUIThreadDeferred([this]() { SaveAndExit("quit to desktop from the game's menu"); });
  });
  // A video setting changed in the game's own Options menus, or another port
  // setting outside F2 (game thread): save the settings file on the UI
  // thread, like F2's Save.
  auto save_on_ui_thread = [this]() {
    app_context().CallInUIThreadDeferred([this]() {
      try {
        rex::cvar::SaveConfig(config_path_);
      } catch (const std::exception& e) {
        REXLOG_WARN("cod3: couldn't save {}: {}", cod3::PathToUtf8(config_path_), e.what());
      }
    });
  };
  // [rexglue-native thread2] 2026-12-01 The Options menus' saves come from a row a player stepped (any player in
  // split-screen): a person's change, which lifts SDK 0325's hold on an unreadable cod3.toml. settings::RequestSave
  // and the sound device's save stay plain: they also come from code on its own (the frame limit taken over from
  // the console config at start, a device that came or went), which must never write the defaults over that file.
  auto save_by_person_on_ui_thread = [save_on_ui_thread]() {
    cod3::Engine::NoteSettingChangedByPerson();
    save_on_ui_thread();
  };
  cod3::videomenu::SetSaveHandler(save_by_person_on_ui_thread);
  cod3::settings::SetSaveHandler(save_on_ui_thread);
  // [movement] A movement setting changed in the game's Options menus (game
  // thread): the same save (game/movement/settings.h, game/protected_dvars.h).
  cod3::protected_dvars::SetSaveHandler(save_by_person_on_ui_thread);
  // The sound output moved with a switch in the system's sound settings
  // (SDK patch 0050 sets audio_device on the audio thread): saved like F2's
  // choice, so the next start (a mission change restarts the game) keeps it.
  rex::cvar::RegisterChangeCallback("audio_device",
                                    [save_on_ui_thread](std::string_view, std::string_view) { save_on_ui_thread(); });

  // Screenshots for the debug log and bug reports (game/screenshot.h): the
  // game's own picture, read back from the GPU emulation's output, never
  // the screen or the window.
  cod3::shot::Start(userdata_dir_ / "logs" / "screenshots", [this](rex::ui::RawImage& image) {
    auto* graphics = runtime() ? runtime()->graphics_system() : nullptr;
    auto* presenter = graphics ? graphics->presenter() : nullptr;
    return presenter && presenter->CaptureGuestOutput(image);
  });

  // [rexglue-native] 2026-11-09: the native renderer's live A/B compare (render/native_compare.h; cod3_native_compare,
  // Ctrl+Home): a drawer on the presenter, under ImGui's, and its keys, first of all listeners (only Ctrl+Home, and
  // Ctrl+arrows while the compare is on, are taken, so the PC menus' arrows don't take them first); never while the
  // console or the settings window has the input.
  if (auto* graphics = runtime() ? runtime()->graphics_system() : nullptr) {
    cod3::compare::Attach(window(), graphics->presenter(), graphics->provider(), 202, [this]() {
      return cod3::ui::GameConsole::IsOpen() || settings_ != nullptr;
    });
  }

  // Master volume (F2 > Audio, snd_volume in the console).
  rex::audio::SetOutputGain(float(REXCVAR_GET(cod3_volume)));
  rex::cvar::RegisterChangeCallback("cod3_volume", [](std::string_view, std::string_view value) {
    rex::audio::SetOutputGain(std::clamp(std::strtof(std::string(value).c_str(), nullptr), 0.0f, 2.0f));
  });
  // A 5.1 output without the LFE slot's copy of the rear channels (cod3_audio_lfe).
  auto set_lfe = [](bool on) {
    rex::audio::SurroundMix mix;  // center and surround as the game mixes them
    mix.lfe = on ? 1.0f : 0.0f;
    rex::audio::SetSurroundMix(mix);
  };
  set_lfe(REXCVAR_GET(cod3_audio_lfe));
  rex::cvar::RegisterChangeCallback("cod3_audio_lfe", [set_lfe](std::string_view, std::string_view value) {
    set_lfe(value == "true" || value == "1");
  });

  cod3::ui::GameConsole::Get().Print(
      cod3::ui::ConsoleChannel::kSystem,
      "Call of Duty 3 static recomp. Press ~ for the console, Shift+~ for the full console, "
      "type help for console commands.\n");
}

// The port's own windows take the game's look (ui/theme.h) instead of the
// SDK's green debug style.
void Cod3App::OnConfigureFonts(ImFontAtlas* atlas) { cod3::ui::ConfigureFonts(atlas); }

void Cod3App::OnConfigureStyle(ImGuiStyle& imgui_style, rex::ui::Style& ui_style) {
  cod3::ui::ApplyTheme(imgui_style);
  const auto& p = cod3::ui::CurrentPalette();
  ui_style.settings.warning = p.warn;
  ui_style.console.completion_highlight = ImVec4(p.accent.x, p.accent.y, p.accent.z, 0.45f);
}

void Cod3App::OnCreateDialogs(rex::ui::ImGuiDrawer* drawer) {
  // [pkg-1215] 2026-12-15 (owner: "the window's name for each game needs to just be the title of the game. This
  // includes launching MP"): the SDK titles the window "<program> <build stamp>" when it makes it; from here on it
  // is only the game's title (xplat/game_title.h), the same for the campaign and multiplayer.
  if (auto* win = window()) win->SetTitle(xplat_game_title("cod3"));
  (void)drawer;
  // The SDK log console defaults to the backtick key; give that key to the
  // game console and move the log viewer to F10.
  if (rex::cvar::GetFlagByName("bind_console") == "Backtick")
    rex::cvar::SetFlagByName("bind_console", "F10");

  key_listener_.on_toggle = [this](bool shift) { ToggleConsole(shift); };
  key_listener_.on_close = [this]() { CloseConsole(); };
  key_listener_.on_settings = [this]() { ToggleSettings(); };
  key_listener_.on_fullscreen = []() { cod3::ToggleFullscreenSetting(); };  // [win-builds] 2026-12-01 res-fix rev 3.2
  // [claude-9b-think] UNTESTED The PC's film picture, drawn behind every ImGui window (game/native_movies.h).
  film_ = std::make_unique<cod3::movies::FilmLayer>(imgui_drawer(), immediate_drawer());
  hud_ = std::make_unique<cod3::ui::HudOverlay>(imgui_drawer());
  hud_->on_frame = [this]() {
    // [claude-9b-think] While the PC plays a film, a paint at every UI frame: the film moves even when the game
    // presents seldom (a level loading behind its briefing).
    if (cod3::movies::FilmActive()) {
      auto* graphics = runtime() ? runtime()->graphics_system() : nullptr;
      if (auto* presenter = graphics ? graphics->presenter() : nullptr) presenter->RequestUIPaintFromUIThread();
    }
    UpdateMouseCapture();
    cod3::mousetest::UiTick();  // [rexglue-native thread2 mousehz] nothing unless a mouse test switch is set
    // The OS cursor over the game's menus (game/pc_menu.h).
    if (!mouse_listener_.captured) cod3::pcmenu::UpdateCursor(window());
    // The picture follows the window's shape live (game/ultrawide.h).
    if (auto* win = window()) {
      cod3::UpdateDisplayAspect(win->GetActualPhysicalWidth(), win->GetActualPhysicalHeight());
      // [rexglue-native thread2] 2026-11-24 (SDK 0322): with the native renderer, a named resolution is the window's
      // own size (game/render_resolution.h)
      cod3::NamedResolutionSizesWindow(win);
      // A new instance (mission end, quit to menu, multiplayer) opens the same way (game/relaunch.h).
      cod3::NoteWindowState(win->IsFullscreen(), win->GetActualLogicalWidth(), win->GetActualLogicalHeight(),
                            win->HasFocus());
    }
    // windows-fps: one log line on the frame pacing (game/frame_rate.h).
    cod3::LogFramePacingOnce(window());
    // [keybinds] Keys held when an overlay opens or the window loses focus are let go.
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
  // Mouse and keyboard in the game's menus (game/pc_menu.h): below the two
  // above, above ImGui and the keyboard/mouse driver; never while the console
  // or the settings window has the input.
  cod3::pcmenu::Attach(window(), 198,
                       [this]() { return cod3::ui::GameConsole::IsOpen() || settings_ != nullptr; });
  // Keys in the game's button prompts (game/button_prompts.h): first of all
  // listeners, it only watches which device is in use and takes nothing.
  cod3::prompts::Attach(window(), 201);
  // [keybinds] Keys of the port's own actions (binoculars, sprint / hold
  // breath; game/keybinds/binds.h): below the PC menus, above ImGui and the
  // keyboard/mouse driver, which then never sees them; nothing while the
  // console or the settings window is open, or while another ImGui window
  // (the SDK's F3/F4/F10 overlays) has the mouse or a text box: the same rule
  // as the game's own input (SetActiveCallback in OnPostSetup).
  cod3::binds::Attach(window(), 197, [this]() {
    if (cod3::ui::GameConsole::IsOpen() || settings_ != nullptr) return true;
    auto* drawer = imgui_drawer();
    return drawer && drawer->HasDialogs() && (drawer->GetIO().WantCaptureMouse || drawer->GetIO().WantTextInput);
  });
  // The decomp trace build only: F8 notes a marker (game/decomp_trace.h).
  cod3::trace::AttachMarkerKey(window(), imgui_drawer());
  // Fullscreen refresh rate (F2 > Video; SDK patch 0013): an exclusive mode
  // at that rate, or borderless at the desktop's own mode when 0.
  // [win-builds] 2026-11-30 audit C1: and its size, when a resolution is chosen (SDK 0324), before the first frame
  // [rexglue-native thread2] 2026-12-01 first frame: the native renderer's largest picture first, from the device it
  // will draw on (the graphics system is set up by now, the runtime not yet), so the window and the fullscreen mode
  // are asked for the chosen size here, before the first picture, not after ngl_vk has started
  cod3::LearnNativeTargetLimit(runtime_config_ ? runtime_config_->graphics.get() : nullptr);
  cod3::NamedResolutionSizesWindow(window());
  window()->SetFullscreenRefreshRate(REXCVAR_GET(cod3_refresh_rate));
}

void Cod3App::ToggleConsole(bool full) {
  if (!imgui_drawer()) return;
  if (!console_) {
    console_ = std::make_unique<cod3::ui::GameConsoleDialog>(imgui_drawer(), full);
  } else if (full && !console_->full()) {
    console_->SetFull(true);
  } else {
    CloseConsole();
  }
}

void Cod3App::CloseConsole() {
  console_.reset();
}

void Cod3App::ToggleSettings() {
  if (!imgui_drawer()) return;
  if (settings_) {
    settings_->SaveIfDirty();
    settings_.reset();
    return;
  }
  settings_ = std::make_unique<cod3::ui::SettingsWindow>(imgui_drawer(), config_path_, [this]() {
    // Closed with its own [x]: destroy it after the current ImGui frame.
    app_context().CallInUIThreadDeferred([this]() { settings_.reset(); });
  });
  settings_->set_window(window());
}

// ---------------------------------------------------------------------------
// Raw mouse aim: hold the pointer (relative mode) only while gameplay is
// building usercmds and no overlay needs the cursor.
// ---------------------------------------------------------------------------
void MouseLookListener::OnMouseMove(rex::ui::MouseEvent& e) {
  if (!captured) return;
  // While aiming, the motion is ours alone: stopping it here keeps a
  // high-polling-rate mouse (1000-8000 events a second) from also running
  // through the overlay and the keyboard/mouse driver for every event. The
  // counts are only added up here and applied once per game frame
  // (MouseLook::ApplyToGuest), so the event rate never changes the game's
  // speed or frame rate, only how finely the turn is measured.
  e.set_handled(true);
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
  // No pointer lock available: measure from the window center and put the
  // cursor back there.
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

void Cod3App::UpdateMouseCapture() {
  auto* win = window();
  if (!win) return;
  // A game menu (the pause menu over gameplay too) gets the pointer back.
  // [rexglue-native thread2 mousehitch] cod3_test_mouse_virtual_capture: held without focus, nothing grabbed
  const bool virtual_capture = cod3::mousetest::VirtualCapture();
  bool want = cod3::MouseLook::Get().WantsCapture() && (win->HasFocus() || virtual_capture) &&
              !cod3::ui::GameConsole::IsOpen() && !settings_ && !cod3::pcmenu::MenuActive();
  auto& m = mouse_listener_;
  if (want == m.captured) return;
  // [rexglue-native thread2 mousehz M3] the filter stops handing motion over before the mouse is let go
  if (!want) cod3::mousefilter::SetCapturing(false);
  // Motion from before the switch belongs to the menu or the previous session
  // of gameplay, not to the view.
  cod3::MouseLook::Get().ClearPending();
  static bool virtual_held = false;  // [mousehitch] the hold below grabbed nothing, so the release lets nothing go
  if (want && virtual_capture) {
    m.relative = true;  // the listener's relative branch: the filter consumes, else the event's own dx/dy
    cod3::mousefilter::SetCapturing(true);
    m.captured = true;
    virtual_held = true;
    REXLOG_INFO("cod3: mouse held for aiming without focus or grab (cod3_test_mouse_virtual_capture)");
    return;
  }
  if (!want && virtual_held) {
    m.captured = false;
    m.relative = false;
    virtual_held = false;
    REXLOG_INFO("cod3: mouse let go (cod3_test_mouse_virtual_capture)");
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
  } else {
    if (m.relative) win->SetRelativeMouseMode(false);
    win->ReleaseMouse();
    win->SetCursorVisibility(m.prev_cursor);
    m.captured = false;
    m.relative = false;
  }
}

void Cod3App::SaveAll() {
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
      REXLOG_WARN("cod3: couldn't save {}: {}", cod3::PathToUtf8(config_path_), e.what());
    }
  }
  cod3::Engine::Get().SaveConfig();
  cod3::trace::Flush();  // the decomp trace build's files (game/decomp_trace.h)
}

// UI thread: saves the settings and ends the process (EndProcess).
void Cod3App::SaveAndExit(const char* why) {
  SaveAll();
  EndProcess(why);
}

// The close button (also Alt+F4 and the desktop session ending). The SDK
// would stop the game's threads and then end the process the same way
// (ReXApp::OnClosing: TerminateTitle, std::_Exit); ending here, before any
// of the window's closing work, leaves nothing that can stall.
bool Cod3App::OnWindowCloseRequested() { SaveAndExit("window closed"); }

// The game's main thread ended by itself: its reboot to the main menu (Quit
// in the pause menu, the end of a mission), the hand-over to multiplayer
// (game/multiplayer.h: cod3mp starts) or the dashboard. The SDK would
// then run its teardown, which hangs (EndProcess), so the process ends here,
// on the UI thread, ahead of the quit the SDK queues after this returns.
void Cod3App::OnGuestThreadExit(rex::system::XThread* thread) {
  (void)thread;
  const bool relaunch = cod3::RelaunchRequested();
  StartExitWatchdog("game exited");  // in case the UI thread never runs the call below
  app_context().CallInUIThread([this, relaunch]() {
    SaveAll();
    // The reboot: a new instance starts with the game's launch data
    // (game/relaunch.h) and takes over.
    if (relaunch && cod3::Relaunch(userdata_dir_)) EndProcess("the new instance takes over");
    EndProcess("the game ended");
  });
}

// Before the game's first instruction: a relaunch hands the game's launch
// data back (game/relaunch.h).
void Cod3App::OnPostLaunchModule(rex::system::XThread* thread) {
  (void)thread;
  cod3::RestoreLaunchData(userdata_dir_);
}

void Cod3App::OnShutdown() {
  StartExitWatchdog("shutting down");
  cod3::ngl_side::StopPictureQueue();  // [microstutter] 2026-12-21: before the presenter goes
  cod3::shot::Stop();  // before the GPU emulation's presenter goes
  cod3::compare::Detach(window());  // [rexglue-native] 2026-11-09: the same
  console_.reset();
  if (settings_) settings_->SaveIfDirty();
  settings_.reset();
  // [claude-9b-think] UNTESTED The PC's film ends here, before the SDK's audio goes (its host sound stream and
  // decode threads), and no new one starts (game/native_movies.h).
  cod3::movies::EndSession("shutting down", true);
  film_.reset();
  hud_.reset();
  if (window()) {
    if (mouse_listener_.captured) {
      window()->SetRelativeMouseMode(false);
      window()->ReleaseMouse();
    }
    cod3::pcmenu::Detach(window());
    cod3::prompts::Detach(window());
    cod3::binds::Detach(window());  // [keybinds]
    window()->RemoveInputListener(&mouse_listener_);
    window()->RemoveInputListener(&key_listener_);
  }
  cod3::Engine::Get().SaveConfig();
}
