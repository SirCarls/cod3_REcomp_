// codclassic / codclassicmp - Call of Duty Classic's F2 settings window: Call of Duty 3's window (../recomp/src/f2/)
// on this port. [f2-function] 2026-12-08
//
// Owner 2026-12-08 06:35 UTC: port the F2 menu's features from Call of Duty 3 so they work in each game. This port had
// no F2 window. Laid out as Black Ops' (../recomp_bo1/src/bo1_f2.h): the shared pages (f2::PortPages), plus this
// port's own settings that already exist (the frame limit, the film skip). Rows that need hooks in the game's code
// (CROSSHAIR, the game's console, the game's own options) come once the port has them (dev/agents/acct2-uo/PLAN.md).

#pragma once

#include <filesystem>
#include <functional>

struct ImFontAtlas;
struct ImGuiStyle;

namespace rex::ui {
class ImGuiDrawer;
class Window;
struct Style;
}  // namespace rex::ui

namespace codclassic::f2ui {

// CodClassicApp's hooks (the UI thread).
void ConfigureFonts(ImFontAtlas* atlas);
void ConfigureStyle(ImGuiStyle& imgui_style, rex::ui::Style& ui_style);
void Attach(rex::ui::ImGuiDrawer* drawer, rex::ui::Window* window, std::filesystem::path config_path,
            std::function<void(std::function<void()>)> defer);
void Detach();  // shutdown: saves what changed, before the ImGui drawer goes

// The game's input active callback: false while the F2 window is open (and while another Dear ImGui window has the
// mouse or a text box).
bool GameGetsInput();

}  // namespace codclassic::f2ui
