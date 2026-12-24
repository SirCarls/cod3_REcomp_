// cod3 - the game's films played by the PC (FFmpeg, rex/audio/host_movie.h) in place of its XMEDIA player.
// [claude-9b-think] 2026-10-27 UNTESTED (FINDINGS-NATIVE-MOVIES). Campaign only. v5/v6 [acct2-ocr] 2026-11-14;
// the shared film player [acct2-decomp] (SDK 0336). [native1201] 2026-12-01: the only film player (no setting, no
// fallback to the game's XMEDIA player; native_movies.cpp's header).
#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>

#include <rex/ui/imgui_dialog.h>

namespace rex::ui {
class ImGuiDrawer;
class ImmediateDrawer;
class ImmediateTexture;
}  // namespace rex::ui

namespace cod3::movies {

// Where the films are (assets/: movies/, movies60/).
void SetFilmsRoot(const std::filesystem::path& root);

// [acct2-ocr] v5: Game_PlayCinematic's film name, before the game opens it (ui/film_text.cpp's hook calls it
// first). Game thread.
void NoteFilmName(const std::string& name);

// True while the PC plays a film (the UI thread asks for a paint at every frame then).
bool FilmActive();

// Ends the PC's film now (its sound stream and decode threads stop) and logs its A/V summary line. Cod3App::
// OnShutdown calls it with `shutting_down` true, before the SDK's audio goes; no film starts after that.
void EndSession(const char* why, bool shutting_down = false);

// [native1201] A guard on the translated player was reached (a critical line, once per place). The guards' hooks.
void GuardReached(const char* what);

// v3 (claude-9b-test's s154 link fix 2): one text line drawn by 0x82134F70 (nglListAddString), passed on by
// ultrawide.cpp's hook of it with the game's own arguments, before ultrawide's scaling: r4 text, f1 x, f2 y,
// f3 depth, f4 x scale, f5 y scale, r8 color. Kept while 0x824D0038 draws the film screens' lines and the PC
// plays a film. (0x82134F70 is named nglListAddString in config/names.toml and ultrawide.cpp hooks it, so a hook
// here as sub_82134F70 can't link: there is no __imp__sub_82134F70.) Game thread.
void CaptureFilmTextLine(uint8_t* base, uint32_t text, double x, double y, double depth, double x_scale,
                         double y_scale, uint32_t color);

// Draws the film over the game's picture (behind every other ImGui window), letterboxed, with the game's own
// text lines of the film screens drawn again over it. UI thread. [native1201] Only without the native renderer:
// with it, the pictures go to the native side (ngl_side KeepFilmPicture) and this draws nothing.
class FilmLayer : public rex::ui::ImGuiDialog {
 public:
  FilmLayer(rex::ui::ImGuiDrawer* drawer, rex::ui::ImmediateDrawer* immediate);
  ~FilmLayer() override;
  // Only while a film plays. The layer exists for the whole session, and asking always kept the window's thread in
  // its wait between two repaints, where each of the game's pictures then waited too (up to a display refresh).
  bool WantsContinuousRepaint() const override { return FilmActive(); }

 protected:
  void OnDraw(ImGuiIO& io) override;

 private:
  rex::ui::ImmediateDrawer* immediate_;
  std::unique_ptr<rex::ui::ImmediateTexture> texture_;
  uint64_t serial_ = 0;
  uint64_t session_ = 0;
};

}  // namespace cod3::movies
