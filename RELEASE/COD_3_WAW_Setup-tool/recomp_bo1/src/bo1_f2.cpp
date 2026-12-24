// bo1 / bo1mp - Black Ops' F2 settings window (see bo1_f2.h). [menus-native]
//
// Every row edits a setting the port or the SDK already has; the only new ones are the window's own look and the
// controller shortcut's switch. Laid out as Call of Duty 4's window (../recomp_cod4/src/cod4_f2.cpp), without the
// rows that need the game's console or hooks in its code.

#include "bo1_f2.h"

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

REXCVAR_DEFINE_STRING(bo1_ui_theme, "bo1", "bo1/Interface",
                      "Look of the F2 settings window: bo1 (Black Ops' own), or one of the shared themes");
REXCVAR_DEFINE_INT32(bo1_ui_text_size, 16, "bo1/Interface", "Text size of the F2 settings window, in pixels (14-24)")
    .range(14, 24);
REXCVAR_DEFINE_DOUBLE(bo1_ui_opacity, 0.94, "bo1/Interface",
                      "Opacity of the F2 settings window's background (0.6-1)")
    .range(0.6, 1.0);
// [menus-native] 2026-11-25 the shared F2 test script (f2::TestScript; Call of Duty 4's cod4_f2_test_script), for test
// runs: "SECONDS:ACTION|..." with open, close, page NAME, set NAME VALUE, save, shot. Black Ops has no console hook, so
// "console" steps do nothing here.
REXCVAR_DEFINE_STRING(bo1_f2_test_script, "", "bo1",
                      "Test runs: F2 window steps, \"SECONDS:ACTION|...\" (open, close, page NAME, set NAME VALUE, save, "
                      "shot)");
REXCVAR_DEFINE_BOOL(bo1_f2_pad_shortcut, true, "bo1/Interface",
                    "Open the F2 settings window with Back + Start held for 1 second on a controller");

namespace bo1::f2ui {

namespace {

// Black Ops' window colors until its disc's menus are counted (as dev/agents/f2-menus/tools/ff_colors.py did for
// Call of Duty 4): Call of Duty 4's black panels and white text, with an amber accent.
constexpr ImVec4 Rgb(int r, int g, int b, float a = 1.0f) {
  return ImVec4(r / 255.0f, g / 255.0f, b / 255.0f, a);
}
const f2::ThemeColors kBo1Colors = {
    Rgb(8, 9, 10),          // window
    Rgb(14, 15, 17, 0.98f),
    Rgb(28, 29, 32),        // frame
    Rgb(57, 61, 64),        //   hovered
    Rgb(80, 85, 89),        //   pressed
    Rgb(40, 42, 45),        // button
    Rgb(57, 61, 64),
    Rgb(102, 86, 52),       //   pressed: the accent at 0.4 over black
    Rgb(0, 0, 0),           // title
    Rgb(20, 21, 23),
    Rgb(57, 57, 64, 0.8f),  // border
    Rgb(255, 255, 255),     // text
    Rgb(176, 176, 176),     // descriptions
    Rgb(255, 176, 64),      // accent: amber
    Rgb(255, 204, 102),     // headings and check marks
    Rgb(230, 230, 255, 0.07f),  // every other row
    Rgb(132, 200, 110),     // good
    Rgb(255, 204, 102),     // warn
    Rgb(230, 72, 56),       // bad
};

std::unique_ptr<f2::Overlay> g_overlay;

using f2::Applies;
using f2::Help;
using f2::PageContext;
using f2::Section;

// [acct2-main] 2026-11-28 The pages are the shared ones (f2::PortPages, Call of Duty 3's layout; owner 09:01:
// "Consider Cod3 the "MASTER""): this game has no rows of its own but the graphics API. V-Sync is the shared
// present-mode row (the old "V-Sync" row set the SDK's vsync, the emulated console's VBlank: VIDEO > Frame rate, under
// its own name). LOGS is CONSOLE (Problems, Logs and reports; no Console subtab without a console hook).
f2::PortSpec Spec() {
  f2::PortSpec s;
  s.graphics_api_setting = "bo1_graphics_api";
  s.pad_shortcut_setting = "bo1_f2_pad_shortcut";
  s.display = [](PageContext& c) { f2::DrawGraphicsApiRow(c, "bo1_graphics_api"); };
  s.video_settings = {"bo1_graphics_api"};
  s.crosshair = false;  // no crosshair hooks in this port yet
  s.game_numbers = false;  // [f2-function] 2026-12-08 shared-gamerows: no SendGameNumbers (no console hook) here
  // [bo1-mouse] 2026-12-08 the game's own PC mouse look (bo1_mouse.cpp) is CONTROLS > Mouse's "Mouse aim", as World at
  // War's; with it the shared "Mouse sensitivity (game)" row (f2_mouse_sens) and the sensitivity scales apply.
  s.mouse_look_setting = "bo1_mouse_look";
  s.controls_settings = {"bo1_mouse_look"};
  return s;
}

}  // namespace

void ConfigureFonts(ImFontAtlas* atlas) {
  f2::LookSettings look;
  look.theme_name = "bo1_ui_theme";
  look.theme = &FLAGS_bo1_ui_theme_storage_;
  look.text_size_name = "bo1_ui_text_size";
  look.text_size = &FLAGS_bo1_ui_text_size_storage_;
  look.opacity_name = "bo1_ui_opacity";
  look.opacity = &FLAGS_bo1_ui_opacity_storage_;
  look.own = {"bo1", "Black Ops", "Black panels, white text, amber highlights.", &kBo1Colors};
  f2::SetLook(look);
  f2::version::SetManifest("bo1.json");  // [menus-native] 2026-11-25 INTERFACE's "Show the version number"
  f2::InstallProblemLog();  // [menus-native] 2026-11-25 CONSOLE > Problems: this session's warnings and errors
  f2::ConfigureFonts(atlas);
  REXLOG_INFO("f2: look {} (text {} px, opacity {:.2f})", f2::CurrentTheme().id, REXCVAR_GET(bo1_ui_text_size),
              REXCVAR_GET(bo1_ui_opacity));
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
  options.spec.title = "CALL OF DUTY: BLACK OPS";
#ifdef BO1_MP
  options.spec.id = "bo1mp_settings";
#else
  options.spec.id = "bo1_settings";
#endif
  options.spec.pages = f2::PortPages(Spec());  // [acct2-main] 2026-11-28 Call of Duty 3's layout (f2_layout.h)
  options.spec.config_path = std::move(config_path);
  options.pad_shortcut_setting = "bo1_f2_pad_shortcut";
  options.defer = std::move(defer);
  options.on_frame = [](f2::Overlay& overlay) {  // [menus-native] 2026-11-25 bo1_f2_test_script
    static f2::CommandQueue unused;  // no console hook: "console" steps are dropped
    static f2::TestScript script(REXCVAR_GET(bo1_f2_test_script));
    script.Run(overlay, unused);
  };
  g_overlay = std::make_unique<f2::Overlay>(drawer, window, std::move(options));
  // [bo1-mouse] 2026-12-08 bo1_mouse.cpp applies the acceleration and randomizer, and writes f2_mouse_sens into the
  // game's sensitivity (a count turns 0.022 degrees x it, m_yaw's default): "Sensitivity as another game counts it".
  f2::accel::SetSupported(true);
  f2::accel::SetGameSensitivity("f2_mouse_sens", "f2_mouse_sens_own", 0.022, 0.01, 100.0);
  REXLOG_INFO("f2: ready (F2, or Back + Start held 1 s on a controller)");
}

void Detach() { g_overlay.reset(); }

bool GameGetsInput() { return !g_overlay || g_overlay->GameGetsInput(); }

}  // namespace bo1::f2ui
