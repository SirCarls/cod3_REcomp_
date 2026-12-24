// Shared by the native renderers of the Xbox 360 games' ports - [nglvk-oop] 2026-12-23: the window's own Vulkan device
// and presenter (part of native_window.h; built only with ngl_vk).
#pragma once

#include <cstdint>
#include <optional>
#include <type_traits>

#include <rex/ui/presenter.h>
#include <rex/ui/vulkan/presenter.h>
#include <rex/ui/vulkan/provider.h>

namespace native_renderer {

// The window's side of Vulkan, for ngl_vk to draw on: the running game's presenter and device, and the hold on the
// window's graphics queue, which the SDK guards with a mutex (VulkanDevice::AcquireQueue), so ngl_vk holds it around
// each use: taken and let go on the same thread.
class WindowDevice {
 public:
  // The window's presenter, or null before the graphics are up.
  rex::ui::Presenter* Presenter() const;
  // The window's Vulkan device, or null when the window isn't drawn by Vulkan.
  const rex::ui::vulkan::VulkanDevice* Device() const;
  // Starts ngl_vk on the window's device for a width x height picture. False when it can't.
  bool StartNglVk(uint32_t width, uint32_t height);

  // A Vulkan handle as the 64-bit value ngl_vk.h takes (a pointer on 64-bit builds).
  template <typename Handle>
  static uint64_t HandleBits(Handle handle) {
    if constexpr (std::is_pointer_v<Handle>) {
      return static_cast<uint64_t>(reinterpret_cast<uintptr_t>(handle));
    } else {
      return static_cast<uint64_t>(handle);
    }
  }

 private:
  static void* HoldQueue(void* user);
  static void ReleaseQueue(void* user);

  static thread_local std::optional<rex::ui::vulkan::VulkanDevice::Queue::Acquisition> queue_hold_;
};

}  // namespace native_renderer
