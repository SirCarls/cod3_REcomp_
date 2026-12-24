// Shared by the native renderers of the Xbox 360 games' ports - [nglvk-oop] 2026-12-23: see window_painter.h.

#if defined(NATIVE_RENDERER_NGL_VK)

#include "native_renderer/window_painter.h"

#include <thread>
#include <utility>

namespace native_renderer {

bool WindowPainter::Busy() {
  std::lock_guard<std::mutex> lock(mutex_);
  return busy_;
}

void WindowPainter::Run(rex::ui::Presenter::GuestOutputRefreshTail tail) {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!started_) {
      std::thread([this] { Loop(); }).detach();  // for the program's life
      started_ = true;
    }
    tail_ = std::move(tail);
    busy_ = true;
  }
  wake_.notify_one();
}

void WindowPainter::Loop() {
  for (;;) {
    rex::ui::Presenter::GuestOutputRefreshTail tail;
    {
      std::unique_lock<std::mutex> lock(mutex_);
      wake_.wait(lock, [this] { return static_cast<bool>(tail_); });
      tail = std::move(tail_);
      tail_ = nullptr;
    }
    tail();
    std::lock_guard<std::mutex> lock(mutex_);
    busy_ = false;
  }
}

}  // namespace native_renderer

#endif  // NATIVE_RENDERER_NGL_VK
