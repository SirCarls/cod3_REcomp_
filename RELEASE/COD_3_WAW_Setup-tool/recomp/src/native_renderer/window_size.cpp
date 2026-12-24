// Shared by the native renderers of the Xbox 360 games' ports - [nglvk-oop] 2026-12-23: see window_size.h.

#include "native_renderer/window_size.h"

#include <rex/ui/ui_event.h>
#include <rex/ui/window.h>

namespace native_renderer {

void WindowSize::Watch(rex::ui::Window* window) {
  if (!window) return;
  Note(window);
  window->AddListener(this);
}

void WindowSize::Unwatch(rex::ui::Window* window) {
  if (window) window->RemoveListener(this);
}

bool WindowSize::Pixels(uint32_t& width, uint32_t& height) const {
  const uint64_t both = pixels_.load(std::memory_order_relaxed);
  width = static_cast<uint32_t>(both >> 32);
  height = static_cast<uint32_t>(both);
  return width != 0 && height != 0;
}

void WindowSize::OnOpened(rex::ui::UISetupEvent& e) { Note(e.target()); }
void WindowSize::OnResize(rex::ui::UISetupEvent& e) { Note(e.target()); }
void WindowSize::OnDpiChanged(rex::ui::UISetupEvent& e) { Note(e.target()); }
void WindowSize::OnRestored(rex::ui::UIEvent& e) { Note(e.target()); }

void WindowSize::Note(const rex::ui::Window* window) {
  if (!window) return;
  const uint64_t width = window->GetActualPhysicalWidth(), height = window->GetActualPhysicalHeight();
  pixels_.store(width << 32 | height, std::memory_order_relaxed);
}

}  // namespace native_renderer
