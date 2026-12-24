// Shared by the native renderers of the Xbox 360 games' ports - [nglvk-oop] 2026-12-23: the window host of a native
// picture, with the GPU emulation off.
//
// The GPU plugin's host backend is loaded in place of the emulation: it reads and answers the game's GPU commands
// (registers, fences, interrupts, swaps) as the emulation does, but draws nothing. The game's native renderer draws
// each frame with ngl_vk and hands it to the window here, through the game's gamma table. A game that needs to see the
// host backend's shaders, draws or swaps plugs its own callbacks in at Start (rex/graphics/host_renderer.h).
//
// The build defines NATIVE_RENDERER_NGL_VK when it has ngl_vk; without it Start always says no.
#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include <rex/runtime.h>  // rex::RuntimeConfig

struct RexHostRenderer;  // rex/graphics/host_renderer.h

namespace rex::ui {
class Window;
}

namespace native_renderer {

// The window a native renderer's pictures go to, with the GPU emulation off. One per program, made before the
// graphics start and alive until the program ends.
class NativeWindow {
 public:
  // `game`: the short name log lines start with ("waw").
  explicit NativeWindow(const char* game);
  ~NativeWindow();
  NativeWindow(const NativeWindow&) = delete;
  NativeWindow& operator=(const NativeWindow&) = delete;

  // Before the graphics start (the app's OnPreSetup). Loads the host backend into config.graphics and returns true
  // when this build and PC can draw natively; otherwise says why in the log, changes nothing and returns false.
  // `graphics_api`: the one chosen ("d3d12" keeps the native picture off on Windows). `renderer`: the game's own
  // callbacks on the host backend's shaders, draws and swaps, or null; it stays valid for the program's life.
  bool Start(rex::RuntimeConfig& config, const std::string& graphics_api, const RexHostRenderer* renderer = nullptr);

  // True once Start has returned true.
  bool On() const;

  // Starts ngl_vk for a width x height picture: on the window's own Vulkan device when it can, else on a device of
  // its own. Returns 0 when ngl_vk is ready (as ngl_vk_init does).
  int StartNglVk(uint32_t width, uint32_t height);

  // True when ngl_vk draws on the window's device, so the picture goes to the window on the GPU (ShowOnGpu); else it
  // is read back and handed over with ShowPixels.
  bool PictureOnGpu() const;

  // Hands ngl_vk's last picture to the window on the GPU, through `table` (each channel's 256 values, as shown).
  void ShowOnGpu(const uint8_t table[3][256]);

  // Hands a width x height picture (4 bytes a pixel: red, green, blue, unused) to the window through the CPU.
  void ShowPixels(const uint8_t* rgba, uint32_t width, uint32_t height, const uint8_t table[3][256]);

  // The picture's size from now on (after ngl_vk_set_target_size made the target that size).
  void SetPictureSize(uint32_t width, uint32_t height);

  // The window's size in pixels, followed from the app's OnPostSetup (Watch) to OnShutdown (Unwatch). WindowPixels
  // gives false, and 0 0, before the window has a size. Any thread may ask.
  void Watch(rex::ui::Window* window);
  void Unwatch(rex::ui::Window* window);
  bool WindowPixels(uint32_t& width, uint32_t& height) const;

 private:
  class Parts;  // the Vulkan side and the window's listener (native_window.cpp)
  std::unique_ptr<Parts> parts_;
};

}  // namespace native_renderer
