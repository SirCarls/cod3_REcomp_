// Shared by the native renderers of the Xbox 360 games' ports - [nglvk-oop] 2026-12-23: see window_device.h.

#if defined(NATIVE_RENDERER_NGL_VK)

#include "native_renderer/window_device.h"

extern "C" {
#include "ngl_vk.h"
}

#include <rex/runtime.h>
#include <rex/system/interfaces/graphics.h>
#include <rex/system/kernel_state.h>

namespace native_renderer {

thread_local std::optional<rex::ui::vulkan::VulkanDevice::Queue::Acquisition> WindowDevice::queue_hold_;

rex::ui::Presenter* WindowDevice::Presenter() const {
  auto* kernel = rex::system::kernel_state();
  auto* runtime = kernel ? kernel->emulator() : nullptr;
  auto* graphics = runtime ? runtime->graphics_system() : nullptr;
  return graphics ? graphics->presenter() : nullptr;
}

const rex::ui::vulkan::VulkanDevice* WindowDevice::Device() const {
  auto* kernel = rex::system::kernel_state();
  auto* runtime = kernel ? kernel->emulator() : nullptr;
  auto* graphics = runtime ? runtime->graphics_system() : nullptr;
  auto* provider = graphics ? dynamic_cast<rex::ui::vulkan::VulkanProvider*>(graphics->provider()) : nullptr;
  return provider ? provider->vulkan_device() : nullptr;
}

bool WindowDevice::StartNglVk(uint32_t width, uint32_t height) {
  const rex::ui::vulkan::VulkanDevice* device = Device();
  return device &&
         ngl_vk_init_on_device(width, height, device->vulkan_instance()->instance(), device->physical_device(),
                               device->device(), device->queue_family_graphics_compute(), 0, HoldQueue, ReleaseQueue,
                               const_cast<void*>(static_cast<const void*>(device))) == 0;
}

void* WindowDevice::HoldQueue(void* user) {
  const auto* device = static_cast<const rex::ui::vulkan::VulkanDevice*>(user);
  queue_hold_.emplace(device->AcquireQueue(device->queue_family_graphics_compute(), 0));
  return queue_hold_->queue();
}

void WindowDevice::ReleaseQueue(void*) { queue_hold_.reset(); }

}  // namespace native_renderer

#endif  // NATIVE_RENDERER_NGL_VK
