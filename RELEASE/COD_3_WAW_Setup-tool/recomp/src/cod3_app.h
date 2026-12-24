// cod3 - Call of Duty 3 (Xbox 360) static recompilation, host application.

#pragma once

#include <functional>
#include <memory>

#include <rex/rex_app.h>
#include <rex/ui/ui_event.h>
#include <rex/ui/virtual_key.h>
#include <rex/ui/window.h>
#include <rex/ui/window_listener.h>

#include "game/cutscene_skip.h"
#include "game/native_movies.h"  // [claude-9b-think] UNTESTED
#include "ui/game_console.h"
#include "ui/hud_overlay.h"

// Intercepts the console keys before ImGui or the game see them.
class ConsoleKeyListener : public rex::ui::WindowInputListener {
 public:
  std::function<void(bool shift)> on_toggle;
  std::function<void()> on_close;
  std::function<void()> on_settings;
  std::function<void()> on_fullscreen;  // [win-builds] 2026-12-01 res-fix rev 3.2: Alt+Enter

  void OnKeyDown(rex::ui::KeyEvent& e) override {
    // [win-builds] 2026-12-01 res-fix rev 3.2: Alt+Enter toggles fullscreen (once a press), and is neither a movie
    // skip nor an Enter for the game
    if (e.virtual_key() == rex::ui::VirtualKey::kReturn && e.is_alt_pressed()) {
      if (on_fullscreen && !e.prev_state()) on_fullscreen();
      e.set_handled(true);
      return;
    }
    // Space, Enter and Escape skip a movie (game/cutscene_skip.h); the key
    // still reaches its binds.
    // [claude-9b-think] 2026-10-27 UNTESTED held to skip (cod3_skip_hold_ms; a press with 0), and any key shows the
    // prompt again for a while (game/cutscene_skip.h).
    if (const uint32_t key = SkipKey(e); key && !cod3::ui::GameConsole::IsOpen())
      cod3::CutsceneSkip::Get().SkipKeyDown(key);
    cod3::CutsceneSkip::Get().AnyInput();
    if (e.virtual_key() == rex::ui::VirtualKey::kOem3) {  // ` and ~ on US layouts
      // [rexglue-native-f2] 2026-11-11 f2k1 a held key repeats (prev_state): toggle once, on the first press, as
      // cod3mp and the other ports do (a held F2 or ~ opened and closed its window on every repeat).
      if (on_toggle && !e.prev_state()) on_toggle(e.is_shift_pressed());
      e.set_handled(true);
    } else if (e.virtual_key() == rex::ui::VirtualKey::kF2) {
      if (on_settings && !e.prev_state()) on_settings();  // [rexglue-native-f2] 2026-11-11 f2k1 once a press
      e.set_handled(true);
    } else if (e.virtual_key() == rex::ui::VirtualKey::kEscape &&
               cod3::ui::GameConsole::IsOpen()) {
      if (on_close) on_close();
      e.set_handled(true);
    }
  }
  // [claude-9b-think] A skip key let go: a hold ends (also with the console open, so a hold can't stick).
  void OnKeyUp(rex::ui::KeyEvent& e) override {
    if (e.virtual_key() == rex::ui::VirtualKey::kReturn && e.is_alt_pressed()) return;  // [win-builds] rev 3.2
    if (const uint32_t key = SkipKey(e)) cod3::CutsceneSkip::Get().SkipKeyUp(key);
  }
  static uint32_t SkipKey(const rex::ui::KeyEvent& e) {
    using S = cod3::CutsceneSkip;
    switch (e.virtual_key()) {
      case rex::ui::VirtualKey::kSpace: return S::kSkipKeySpace;
      case rex::ui::VirtualKey::kReturn: return S::kSkipKeyReturn;
      case rex::ui::VirtualKey::kEscape: return S::kSkipKeyEscape;
      default: return 0;
    }
  }
  void OnKeyChar(rex::ui::KeyEvent& e) override {
    auto c = static_cast<unsigned>(e.virtual_key());
    if (c == '`' || c == '~') e.set_handled(true);  // never type the toggle key
  }
};

// Raw relative mouse motion for cod3::MouseLook while the game holds the mouse.
class MouseLookListener : public rex::ui::WindowInputListener {
 public:
  rex::ui::Window* window = nullptr;
  bool captured = false;
  bool relative = false;  // pointer lock / raw input active (else recentering)
  int32_t prev_x = 0;
  int32_t prev_y = 0;
  rex::ui::Window::CursorVisibility prev_cursor = rex::ui::Window::CursorVisibility::kVisible;

  void OnMouseMove(rex::ui::MouseEvent& e) override;
  // A left click skips a movie (game/cutscene_skip.h). [claude-9b-think] held, with cod3_skip_hold_ms.
  void OnMouseDown(rex::ui::MouseEvent& e) override {
    if (e.button() == rex::ui::MouseEvent::Button::kLeft)
      cod3::CutsceneSkip::Get().SkipKeyDown(cod3::CutsceneSkip::kSkipKeyMouse);
    cod3::CutsceneSkip::Get().AnyInput();
  }
  void OnMouseUp(rex::ui::MouseEvent& e) override {
    if (e.button() == rex::ui::MouseEvent::Button::kLeft)
      cod3::CutsceneSkip::Get().SkipKeyUp(cod3::CutsceneSkip::kSkipKeyMouse);
  }
};

class Cod3App : public rex::ReXApp {
 public:
  using rex::ReXApp::ReXApp;

  static std::unique_ptr<rex::ui::WindowedApp> Create(rex::ui::WindowedAppContext& ctx);

 protected:
  void OnConfigurePaths(rex::PathConfig& paths) override;
  void OnPreSetup(rex::RuntimeConfig& config) override;
  void OnPostSetup() override;
  void OnCreateDialogs(rex::ui::ImGuiDrawer* drawer) override;
  void OnConfigureFonts(ImFontAtlas* atlas) override;
  void OnConfigureStyle(ImGuiStyle& imgui_style, rex::ui::Style& ui_style) override;
  void OnShutdown() override;
  bool ConstructRuntime(const rex::PathConfig& paths) override;
  bool OnWindowCloseRequested() override;
  void OnGuestThreadExit(rex::system::XThread* thread) override;
  void OnPostLaunchModule(rex::system::XThread* thread) override;

 private:
  void ToggleConsole(bool full);
  void CloseConsole();
  void ToggleSettings();
  void UpdateMouseCapture();  // UI thread, every frame
  void SaveAll();             // F2 settings + console config
  [[noreturn]] void SaveAndExit(const char* why);  // UI thread: SaveAll, then end the process
  void ApplyGpuDefaults();    // the GPU plugin's settings, once it is loaded
  void ApplyRenderResolution();  // the game's own resolution and the GPU scale (render_resolution.h)
  bool gpu_defaults_logged_ = false;
  bool render_plan_applied_ = false;
  rex::RuntimeConfig* runtime_config_ = nullptr;  // ReXApp's, set in OnPreSetup

  ConsoleKeyListener key_listener_;
  MouseLookListener mouse_listener_;
  std::unique_ptr<cod3::ui::GameConsoleDialog> console_;
  std::unique_ptr<cod3::ui::HudOverlay> hud_;
  std::unique_ptr<cod3::movies::FilmLayer> film_;  // [claude-9b-think] the PC's film picture (game/native_movies.h)
  std::unique_ptr<cod3::ui::SettingsWindow> settings_;
  std::filesystem::path config_path_;
  std::filesystem::path root_dir_;      // the game folder: assets/, data/, userdata/ (OnConfigurePaths)
  std::filesystem::path userdata_dir_;  // <root>/userdata (OnConfigurePaths)
};
