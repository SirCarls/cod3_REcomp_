// codclassic / codclassicmp - Call of Duty Classic's F2 settings window (see codclassic_f2.h). [f2-function] 2026-12-08
//
// Laid out as Black Ops' window (../recomp_bo1/src/bo1_f2.cpp): the shared pages, Call of Duty 3's layout
// (f2::PortPages, f2_layout.h). Every row edits a setting the port or the SDK already has:
// - VIDEO > Frame rate: the frame limit (codclassic_max_fps, read before each Com_Frame in game/frame_rate.cpp).
// - INTERFACE > Prompts: "Skip cutscenes automatically" (codclassic_skip_films, read by game/film_log.cpp's
//   cinematic hook).
// The only new settings are the window's own look, the controller shortcut's switch and a test script, as in every
// other port.

#include "codclassic_f2.h"

#include <memory>
#include <string>
#include <utility>

#include <imgui.h>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/ui/style.h>

#include "f2/f2_common.h"
#include "f2/f2_console.h"
#include "f2/f2_rows.h"
#include "f2/f2_theme.h"
#include "f2/f2_window.h"

REXCVAR_DEFINE_STRING(codclassic_ui_theme, "codclassic", "codclassic/Interface",
                      "Look of the F2 settings window: codclassic (this game's own), or one of the shared themes");
REXCVAR_DEFINE_INT32(codclassic_ui_text_size, 16, "codclassic/Interface",
                     "Text size of the F2 settings window, in pixels (14-24)")
    .range(14, 24);
REXCVAR_DEFINE_DOUBLE(codclassic_ui_opacity, 0.94, "codclassic/Interface",
                      "Opacity of the F2 settings window's background (0.6-1)")
    .range(0.6, 1.0);
// The shared F2 test script (f2::TestScript), for test runs: "SECONDS:ACTION|..." with open, close, page NAME,
// set NAME VALUE, save, shot. No console hook yet, so "console" steps do nothing here.
REXCVAR_DEFINE_STRING(codclassic_f2_test_script, "", "codclassic",
                      "Test runs: F2 window steps, \"SECONDS:ACTION|...\" (open, close, page NAME, set NAME VALUE, "
                      "save, shot)");
REXCVAR_DEFINE_BOOL(codclassic_f2_pad_shortcut, true, "codclassic/Interface",
                    "Open the F2 settings window with Back + Start held for 1 second on a controller");

namespace codclassic::f2ui {

namespace {

// The window's own colors. Provisional: dark panels with a khaki accent, until acct2-uo reads the game's own menu
// colors from its menu files (as World at War's and Black Ops' were), which then replace these.
constexpr ImVec4 Rgb(int r, int g, int b, float a = 1.0f) {
  return ImVec4(r / 255.0f, g / 255.0f, b / 255.0f, a);
}
const f2::ThemeColors kCodClassicColors = {
    Rgb(22, 22, 20),          // window
    Rgb(28, 28, 25, 0.98f),
    Rgb(44, 44, 38),          // frame
    Rgb(62, 62, 52),          //   hovered
    Rgb(82, 82, 68),          //   pressed
    Rgb(52, 52, 44),          // button
    Rgb(70, 70, 58),
    Rgb(120, 104, 60),        //   pressed: the accent, darker
    Rgb(16, 16, 14),          // title
    Rgb(30, 30, 26),
    Rgb(90, 88, 74, 0.8f),    // border
    Rgb(230, 226, 210),       // text
    Rgb(170, 166, 150),       // descriptions
    Rgb(214, 186, 112),       // accent: khaki
    Rgb(236, 210, 140),       // headings and check marks
    Rgb(240, 236, 220, 0.04f),  // every other row
    Rgb(132, 200, 110),       // good
    Rgb(236, 210, 140),       // warn
    Rgb(230, 72, 56),         // bad
};

std::unique_ptr<f2::Overlay> g_overlay;

using f2::Applies;
using f2::Help;
using f2::PageContext;
using f2::Section;

// The pages are the shared ones (Call of Duty 3's layout; owner 2026-11-28 09:01: "Consider Cod3 the "MASTER""),
// with this port's own rows at their places. No CROSSHAIR page (no crosshair hooks yet) and no CONSOLE > Console
// subtab (no console hook yet): Problems and Logs only.
f2::PortSpec Spec() {
  f2::PortSpec s;
  // No Graphics API row: every game is Vulkan only (setup-layout 2026-12-01, c3w/x360_ports.py GRAPHICS_API), and
  // the other ports' row is a NO-OP for that reason (f2-function AUDIT.md).
  s.pad_shortcut_setting = "codclassic_f2_pad_shortcut";
  s.frame_rate = [](PageContext& c) {
    c.dirty |= f2::SliderInt("Frame rate limit", "codclassic_max_fps", 0, 1000, "%d fps", Applies::kAtOnce,
                             &c.restart);
    Help("The most frames a second the game draws, by a wait before each of the game's frames; 0 is no limit of "
         "this window's. Applies at once.");
  };
  s.video_settings = {"codclassic_max_fps"};
  s.prompts = [](PageContext& c) {
    Section("Cutscene skipping");
    c.dirty |= f2::Check("Skip cutscenes automatically", "codclassic_skip_films", Applies::kAtOnce, &c.restart);
    Help("Each film a level or the start-up starts stops after its first frame, as the game's own skip does. The "
         "menus' moving backgrounds keep playing. Applies to the next film.");
  };
  s.interface_settings = {"codclassic_skip_films"};
  s.crosshair = false;  // no crosshair hooks in this port yet
  // No SendGameNumbers (no console hook): the shared game-number rows stay hidden. Needs f2-function's
  // shared-gamerows (PortSpec::game_numbers) first.
  s.game_numbers = false;
  // [codclassic] 2026-12-08 The game's own mouse look (game/codclassic_mouse.cpp) has its own rows, as Call of Duty 2's:
  // the port writes codclassic_mouse_sensitivity into the game's sensitivity cvar itself (no console hook, so the
  // shared f2_mouse_sens row, which goes through SendGameNumbers, would reach nothing). One setting for the whole
  // screen: Classic has one local player.
  s.game_mouse_sensitivity = false;
  s.mouse_look_setting = "codclassic_mouse_look";
  s.mouse = [](PageContext& c) {
    if (!f2::Has("codclassic_mouse_look")) return;
    c.dirty |= f2::Check("Use my own mouse sensitivity in the game's mouse look", "codclassic_mouse_sens_own",
                         Applies::kAtOnce, &c.restart);
    Help("Off: the sensitivity from the game's own options.");
    if (f2::GetBool("codclassic_mouse_sens_own"))
      c.dirty |= f2::SliderDouble("Mouse sensitivity (game)", "codclassic_mouse_sensitivity", 0.5, 30.0, "%.2f",
                                  Applies::kAtOnce, &c.restart);
    Help("A mouse count turns the view 0.022 degrees times this, at any frame rate.");
  };
  s.controls_settings = {"codclassic_mouse_look", "codclassic_mouse_sens_own", "codclassic_mouse_sensitivity"};
  return s;
}

}  // namespace

void ConfigureFonts(ImFontAtlas* atlas) {
  f2::LookSettings look;
  look.theme_name = "codclassic_ui_theme";
  look.theme = &FLAGS_codclassic_ui_theme_storage_;
  look.text_size_name = "codclassic_ui_text_size";
  look.text_size = &FLAGS_codclassic_ui_text_size_storage_;
  look.opacity_name = "codclassic_ui_opacity";
  look.opacity = &FLAGS_codclassic_ui_opacity_storage_;
  look.own = {"codclassic", "Call of Duty Classic", "Dark panels, light text, khaki highlights.",
              &kCodClassicColors};
#if defined(CODCLASSIC_MP)
  f2::version::SetManifest("codclassicmp.json");  // INTERFACE's "Show the version number"
#else
  f2::version::SetManifest("codclassic.json");
#endif
  f2::InstallProblemLog();  // CONSOLE > Problems: this session's warnings and errors
  f2::ConfigureFonts(atlas);
  REXLOG_INFO("f2: look {} (text {} px, opacity {:.2f})", f2::CurrentTheme().id, REXCVAR_GET(codclassic_ui_text_size),
              REXCVAR_GET(codclassic_ui_opacity));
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
  options.spec.title = "CALL OF DUTY CLASSIC";
#if defined(CODCLASSIC_MP)
  options.spec.id = "codclassicmp_settings";
#else
  options.spec.id = "codclassic_settings";
#endif
  options.spec.pages = f2::PortPages(Spec());
  options.spec.config_path = std::move(config_path);
  options.pad_shortcut_setting = "codclassic_f2_pad_shortcut";
  options.defer = std::move(defer);
  options.on_frame = [](f2::Overlay& overlay) {  // codclassic_f2_test_script
    static f2::CommandQueue unused;  // no console hook: "console" steps are dropped
    static f2::TestScript script(REXCVAR_GET(codclassic_f2_test_script));
    script.Run(overlay, unused);
  };
  g_overlay = std::make_unique<f2::Overlay>(drawer, window, std::move(options));
  REXLOG_INFO("f2: ready (F2, or Back + Start held 1 s on a controller)");
}

void Detach() { g_overlay.reset(); }

bool GameGetsInput() { return !g_overlay || g_overlay->GameGetsInput(); }

}  // namespace codclassic::f2ui
