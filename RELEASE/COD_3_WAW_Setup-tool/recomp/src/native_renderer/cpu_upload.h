// Shared by the native renderers of the Xbox 360 games' ports - [nglvk-oop] 2026-12-23: a picture to the window
// through the CPU (part of native_window.h; built only with ngl_vk).
#pragma once

#include <cstdint>

#include <rex/ui/presenter.h>
#include <rex/ui/vulkan/presenter.h>
#include <rex/ui/vulkan/provider.h>

#include "native_renderer/window_painter.h"

namespace native_renderer {

// An upload buffer on the window's device, filled with the picture (as the window takes it: A2B10G10R10, each 8-bit
// value widened) and copied into the window's picture on its graphics queue; a copy is waited for before the buffer
// is filled again.
class CpuUpload {
 public:
  // False when the buffer and the rest can't be made for this device and size.
  bool Ready(const rex::ui::vulkan::VulkanDevice* device, VkDeviceSize bytes);

  // Fills the buffer with a width x height picture (red, green, blue, unused) through `table` and hands it to the
  // presenter, painted by `painter`. Ready must have said yes. Returns whether the presenter took it.
  bool Hand(rex::ui::Presenter& presenter, const uint8_t* rgba, uint32_t width, uint32_t height,
            const uint8_t table[3][256], WindowPainter& painter);

 private:
  void Fill(const uint8_t* rgba, uint32_t width, uint32_t height, const uint8_t table[3][256]);
  bool Copy(rex::ui::vulkan::VulkanPresenter::VulkanGuestOutputRefreshContext& context, uint32_t width,
            uint32_t height);

  const rex::ui::vulkan::VulkanDevice* device_ = nullptr;
  VkCommandPool pool_ = VK_NULL_HANDLE;
  VkCommandBuffer commands_ = VK_NULL_HANDLE;
  VkFence fence_ = VK_NULL_HANDLE;
  VkBuffer buffer_ = VK_NULL_HANDLE;
  VkDeviceMemory memory_ = VK_NULL_HANDLE;
  uint32_t memory_type_ = UINT32_MAX;
  uint32_t* mapped_ = nullptr;
  VkDeviceSize bytes_ = 0;
  bool pending_ = false;  // the fence waits on the last copy
};

}  // namespace native_renderer
