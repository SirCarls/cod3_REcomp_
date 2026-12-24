// Shared by the native renderers of the Xbox 360 games' ports - [nglvk-oop] 2026-12-23: the window's size in pixels
// (part of native_window.h; [waw-decomp/waw2] 2026-11-24 round 9, the owner's native-resolution rule).
#pragma once

#include <atomic>
#include <cstdint>

#include <rex/ui/window_listener.h>

namespace rex::ui {
class Window;
}

namespace native_renderer {

// Keeps the window's size as the window's events give it (on the UI thread) for the drawing thread to read: both
// halves in one word, so a reader never pairs a new width with an old height.
class WindowSize final : public rex::ui::WindowListener {
 public:
  void Watch(rex::ui::Window* window);
  void Unwatch(rex::ui::Window* window);
  // False, and 0 0, before the window has a size.
  bool Pixels(uint32_t& width, uint32_t& height) const;

  void OnOpened(rex::ui::UISetupEvent& e) override;
  void OnResize(rex::ui::UISetupEvent& e) override;
  void OnDpiChanged(rex::ui::UISetupEvent& e) override;
  void OnRestored(rex::ui::UIEvent& e) override;

 private:
  void Note(const rex::ui::Window* window);

  std::atomic<uint64_t> pixels_{0};
};

}  // namespace native_renderer
