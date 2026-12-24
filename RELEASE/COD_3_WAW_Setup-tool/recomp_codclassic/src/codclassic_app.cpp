// codclassic - Call of Duty Classic (Xbox Live Arcade) recompiled for PC: paths and graphics.
// [acct2-uo]
//
// The game's folder looks like Call of Duty 3's:
//   <root>/assets           the package's files (game_data_root), read only
//   <root>/userdata         saves, caches and logs (userdata/logs/codclassic.log, codclassicmp.log)
//   <root>/codclassic.toml  the port's settings (codclassicmp.toml for multiplayer)
// The program sits in <root> or in its bin/ folder. Built twice: codclassic (the campaign,
// default.xex) and, with CODCLASSIC_MP, codclassicmp (cod_mp.xex; mp/).

#include "codclassic_app.h"
#include <xplat/game_title.h>  // [pkg-1215] 2026-12-15 the window title every game shares

#include <algorithm>
#include <cctype>
#include <cstdlib>  // [waw-decomp] 2026-12-07 antigrav2: std::getenv
#include <filesystem>
#include <memory>
#include <functional>  // [f2-function] the F2 window's deferred calls
#include <string>
#include <system_error>
#include <vector>
#if defined(__linux__)
#include <sys/prctl.h>  // [codclassic] 2026-12-08 hang stacks: CODCLASSIC_ALLOW_PTRACE
#endif

#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/filesystem/devices/host_path_device.h>
#include <rex/filesystem/vfs.h>
#include <rex/input/input_system.h>  // [f2-function]
#include <rex/logging.h>
#include <rex/runtime.h>
#include <rex/system/gpu_plugin.h>
#include <rex/system/kernel_state.h>
#include <rex/ui/presenter.h>  // [f2-function] F2 screenshots

#include "codclassic_f2.h"  // [f2-function] 2026-12-08 the F2 settings window
#include "f2/f2_screenshot.h"  // [f2-function] F2 > CONSOLE > Logs > Take a screenshot
#include "game/codclassic_mouse.h"  // [bo1-mouse] 2026-12-08 the game's own PC mouse look
#include "game/port_defaults.h"

#if defined(CODCLASSIC_MP)
#include "generated/cod_mp/codclassicmp_init.h"
#define XPLAT_DISC_PROGRAM_FILE "generated/codclassicmp_disc_program.inc"  // [portable-1221] written by the setup tool
#else
#include "generated/default/codclassic_init.h"
#define XPLAT_DISC_PROGRAM_FILE "generated/codclassic_disc_program.inc"  // [portable-1221] written by the setup tool
#endif
#include <xplat/disc_program_rex.hpp>  // [portable-1221] 2026-12-22 is the game folder from the disc this was made from?

REXCVAR_DEFINE_STRING(codclassic_graphics_api, "auto", "codclassic/Display",
                      "Windows: the graphics API: auto (Vulkan, or Direct3D 12 when Vulkan can't start), "
                      "vulkan or d3d12. Linux has Vulkan only.");
REXCVAR_DEFINE_BOOL(codclassic_no_gpu, false, "codclassic",
                    "Start without the GPU emulation (tests only: no picture)");

// [bo1-mouse] 2026-12-08 The window's mouse for the game's own mouse look (game/codclassic_mouse.h).
static codclassic::mouse::Listener g_mouse_listener;

namespace {

#if defined(CODCLASSIC_MP)
constexpr const char* kProgram = "codclassicmp";
constexpr const char* kXex = "cod_mp.xex";
#else
constexpr const char* kProgram = "codclassic";
constexpr const char* kXex = "default.xex";
#endif

// The folder that holds assets/<this program's xex>: the program's own, or the one above it (a
// setup tool puts the program in bin/).
// [waw-decomp] 2026-12-07 antigrav2: an AppImage's own folder first, as bo1_app.cpp (the executable's
// folder is then the read-only mount the AppImage runs from).
std::filesystem::path FindRoot() {
  const auto exe_dir = rex::filesystem::GetExecutableFolder();
  std::vector<std::filesystem::path> candidates;
  if (const char* appimage = std::getenv("APPIMAGE"); appimage && *appimage)
    candidates.push_back(std::filesystem::path(appimage).parent_path());
  candidates.push_back(exe_dir);
  candidates.push_back(exe_dir.parent_path());
  for (const auto& candidate : candidates) {
    std::error_code ec;
    if (std::filesystem::exists(candidate / "assets" / kXex, ec)) return candidate;
  }
  return candidates.front();
}

// A GPU plugin is loaded by name from the program's folder, so only a plain name is taken (a
// shared settings file never loads one from elsewhere).
bool IsPlainName(const std::string& name) {
  return !name.empty() && name.size() <= 32 &&
         std::all_of(name.begin(), name.end(), [](char c) {
           return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-';
         });
}

}  // namespace

std::unique_ptr<rex::ui::WindowedApp> CodClassicApp::Create(rex::ui::WindowedAppContext& ctx) {
  return std::unique_ptr<CodClassicApp>(new CodClassicApp(ctx, kProgram, PPCImageConfig));
}

void CodClassicApp::OnConfigurePaths(rex::PathConfig& paths) {
  const auto root = FindRoot();
  root_dir_ = root;  // [f2-function] the F2 window's settings file
  std::error_code ec;
  if (paths.game_data_root.empty() && std::filesystem::exists(root / "assets" / kXex, ec))
    paths.game_data_root = root / "assets";
  if (rex::cvar::GetFlagByName("user_data_root").empty()) {
    paths.user_data_root = root / "userdata";
    paths.cache_root = root / "userdata" / "cache";
  }
  paths.config_path = root / (std::string(kProgram) + ".toml");
  userdata_dir_ = paths.user_data_root;
  if (userdata_dir_.empty()) {
    const std::string flag{rex::cvar::GetFlagByName("user_data_root")};
    userdata_dir_ = flag.empty() ? root / "userdata"  // [waw-decomp] 2026-12-07 antigrav2: the setting is UTF-8 text
                                 : std::filesystem::path(std::u8string(flag.begin(), flag.end()));
  }

  // The log goes to userdata/logs/<program>.log unless the command line names one (the SDK's
  // default, <program folder>/logs, may be read only).
  if (const auto source = rex::cvar::GetFlagSource("log_file");
      source != rex::cvar::Source::kCommandLine && source != rex::cvar::Source::kEnvironment) {
    const auto logs = userdata_dir_ / "logs";
    std::filesystem::create_directories(logs, ec);
    // [waw-decomp] 2026-12-07 antigrav2: UTF-8, as waw_app.cpp and cod4_app.cpp (generic_string() is the ANSI
    // code page on Windows and throws for a character outside it, so a user folder named outside it stopped
    // the program at its start)
    rex::cvar::SetFlagByName("log_file", [](const std::filesystem::path& p) { const auto u8 = p.generic_u8string(); return std::string(u8.begin(), u8.end()); }(logs / (std::string(kProgram) + ".log")));
  }
}

// The SDK starts game:\default.xex, the campaign. codclassicmp is built from cod_mp.xex and has
// to run that one (with the campaign's program loaded, its threads would start at the campaign's
// addresses: acct2-cod2 met this with cod2mp).
void CodClassicApp::OnLoadXexImage(std::string& xex_image) { xex_image = std::string("game:\\") + kXex; }

void CodClassicApp::OnPreSetup(rex::RuntimeConfig& config) {
  // [portable-1221] 2026-12-22: first of all, are the game's files from the disc this build was made from?
  xplat::StopUnlessDiscProgramFits(kProgram, xplat_this_disc_program, game_data_root());
  // The keyboard as a controller, before the input drivers start.
  codclassic::port_defaults::ApplyInputDefaults();
  if (!config.gpu_plugin.empty() && !IsPlainName(config.gpu_plugin)) {
    REXLOG_WARN("{}: gpu_plugin '{}' isn't a plain plugin name; using xenos", kProgram, config.gpu_plugin);
    config.gpu_plugin = "xenos";
  }
  // The Xenos GPU emulation unless the user picked another plugin (or none).
  if (config.gpu_plugin.empty() && !REXCVAR_GET(codclassic_no_gpu)) config.gpu_plugin = "xenos";
#ifdef _WIN32
  // Windows builds have Direct3D 12 and Vulkan; "auto" tries Vulkan first, as on Linux, and the
  // SDK falls back to Direct3D 12 when it can't start.
  if (std::string api = REXCVAR_GET(codclassic_graphics_api);
      !config.graphics && !config.gpu_plugin.empty() && (api == "auto" || api == "d3d12" || api == "vulkan")) {
    const bool automatic = api == "auto";
    if (automatic) api = "vulkan";
    config.graphics = rex::system::LoadGpuPlugin(config.gpu_plugin, api);
    if (config.graphics)
      REXLOG_INFO("{}: graphics API {} ({})", kProgram, api, automatic ? "automatic" : "chosen in the settings");
    else
      REXLOG_WARN("{}: the {} renderer couldn't start; using the other one", kProgram, api);
  }
#endif
}

void CodClassicApp::OnPostSetup() {
#if defined(__linux__)
  // [codclassic] 2026-12-08 Test runs only: lets the run script's watchdog read every thread's stack with gdb
  // when the game stops logging (the PC's ptrace_scope 1 allows only a parent otherwise). Off unless the
  // environment variable is set; never set by the setup tool or a player's start.
  if (const char* allow = std::getenv("CODCLASSIC_ALLOW_PTRACE"); allow && *allow == '1')
    prctl(PR_SET_PTRACER, PR_SET_PTRACER_ANY, 0, 0, 0);
#endif
  // The GPU plugin's settings exist once it is loaded (on Linux during the runtime's set-up); the
  // SDK reads the vblank rate every millisecond, so setting it here, before the game's first frame,
  // is in time (as Call of Duty 2's port does).
  codclassic::port_defaults::ApplyGpuDefaults();
  // [bo1-mouse] 2026-12-08 The game's own mouse look (game/codclassic_mouse.h): above the SDK's keyboard/mouse driver
  // (z 0), as World at War's and Black Ops', so the driver never turns the right stick with the same motion.
  if (auto* win = window()) {
    g_mouse_listener.window = win;
    win->AddInputListener(&g_mouse_listener, 199);
  }

  // [f2-function] 2026-12-08 the player's screenshots (F2 > CONSOLE > Logs, Call of Duty 3's row), read back
  // from the GPU's output as Black Ops' are.
  f2::shot::Start(userdata_dir_ / "logs" / "screenshots", [this](rex::ui::RawImage& image) {
    auto* graphics = runtime() ? runtime()->graphics_system() : nullptr;
    auto* presenter = graphics ? graphics->presenter() : nullptr;
    return presenter && presenter->CaptureGuestOutput(image);
  });
  // [f2-function] While the F2 settings window is open the game gets no input: no keys, mouse or controller.
  if (auto* input = static_cast<rex::input::InputSystem*>(runtime() ? runtime()->input_system() : nullptr))
    input->SetActiveCallback([]() { return codclassic::f2ui::GameGetsInput(); });
  MountCacheDrive();
}

// The game keeps its campaign checkpoints on the console's cache drive (cache:\main\cache\last.svg): run r6
// (2026-12-08) reached the training level's first checkpoint and stopped there with "SaveGame: save game
// failed!" (Com_Error), because nothing answers to cache: on this SDK (its Cache0/Cache1 partitions are a null
// device, and the game's own drive set-up never names one). So cache: is a folder in the user's data, which keeps
// the checkpoints between runs as the console's drive did. The link is registered before the game's first frame;
// the file system keeps the first link registered for a name.
void CodClassicApp::MountCacheDrive() {
  // UTF-8 for the log (string() is the ANSI code page on Windows and throws outside it, antigrav2).
  const auto PathText = [](const std::filesystem::path& p) {
    const auto u8 = p.generic_u8string();
    return std::string(u8.begin(), u8.end());
  };
  auto* kernel = rex::system::kernel_state();
  auto* vfs = kernel ? kernel->file_system() : nullptr;
  if (!vfs) {
    REXLOG_WARN("codclassic: cache: not mounted (the kernel isn't up); checkpoints won't save");
    return;
  }
  const std::filesystem::path folder = user_data_root() / "cache";
  std::error_code ec;
  std::filesystem::create_directories(folder, ec);
  constexpr const char* kDevice = "\\Device\\CodClassicCache";
  auto device = std::make_unique<rex::filesystem::HostPathDevice>(kDevice, folder, /*read_only=*/false);
  if (ec || !device->Initialize() || !vfs->RegisterDevice(std::move(device))) {
    REXLOG_WARN("codclassic: cache: not mounted ({}); checkpoints won't save", PathText(folder));
    return;
  }
  vfs->RegisterSymbolicLink("cache:", kDevice);
  REXLOG_INFO("codclassic: cache: is {}", PathText(folder));
}

// [f2-function] 2026-12-08 The F2 settings window (codclassic_f2.h): Call of Duty 3's window on this port.
void CodClassicApp::OnConfigureFonts(ImFontAtlas* atlas) { codclassic::f2ui::ConfigureFonts(atlas); }

void CodClassicApp::OnConfigureStyle(ImGuiStyle& imgui_style, rex::ui::Style& ui_style) {
  codclassic::f2ui::ConfigureStyle(imgui_style, ui_style);
}

void CodClassicApp::OnCreateDialogs(rex::ui::ImGuiDrawer* drawer) {
  // [pkg-1215] 2026-12-15 (owner: "the window's name for each game needs to just be the title of the game. This
  // includes launching MP"): the SDK titles the window "<program> <build stamp>" when it makes it; from here on it
  // is only the game's title (xplat/game_title.h), the same for the campaign and multiplayer.
  if (auto* win = window()) win->SetTitle(xplat_game_title(kProgram));
  // The window is made and closed after the frame that asks for it, outside the drawer's loop over its windows.
  codclassic::f2ui::Attach(drawer, window(), root_dir_ / (std::string(kProgram) + ".toml"),
                           [this](std::function<void()> fn) { app_context().CallInUIThreadDeferred(std::move(fn)); });
}

void CodClassicApp::OnShutdown() {
  if (auto* win = window()) win->RemoveInputListener(&g_mouse_listener);  // [bo1-mouse]
  codclassic::f2ui::Detach();  // saves what changed; before the ImGui drawer goes
  f2::shot::Stop();  // before the presenter goes
}
