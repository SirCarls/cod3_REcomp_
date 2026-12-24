// Shared by the native renderers of the Xbox 360 games' ports - [nglvk-oop] 2026-12-23: the thread that paints the
// window (part of native_window.h; from waw_native_window.cpp, through it from Call of Duty 2's and 3's).
#pragma once

#include <condition_variable>
#include <mutex>

#include <rex/ui/presenter.h>

namespace native_renderer {

// Paints handed-over pictures on a thread of its own. The presenter paints on the thread that hands a picture over,
// which held the game's thread for about a third of a second a frame (Call of Duty 3's side120b), so the tail of each
// hand-over (the completion signal, the mailbox and the paint) runs here, and a picture that comes while the last one
// is still being painted is dropped: the game never waits for the window.
class WindowPainter {
 public:
  WindowPainter() = default;
  WindowPainter(const WindowPainter&) = delete;
  WindowPainter& operator=(const WindowPainter&) = delete;

  // True while the last picture is still being painted.
  bool Busy();

  // Runs `tail` on the painting thread (started the first time). The painter must live as long as the program: its
  // thread isn't joined.
  void Run(rex::ui::Presenter::GuestOutputRefreshTail tail);

 private:
  void Loop();

  std::mutex mutex_;
  std::condition_variable wake_;
  rex::ui::Presenter::GuestOutputRefreshTail tail_;
  bool busy_ = false, started_ = false;
};

}  // namespace native_renderer
