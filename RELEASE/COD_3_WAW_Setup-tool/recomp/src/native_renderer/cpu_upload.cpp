// Shared by the native renderers of the Xbox 360 games' ports - [nglvk-oop] 2026-12-23: see cpu_upload.h.

#if defined(NATIVE_RENDERER_NGL_VK)

#include "native_renderer/cpu_upload.h"

#include <cstring>
#include <utility>

#include <rex/ui/vulkan/util.h>

namespace native_renderer {

using rex::ui::vulkan::VulkanPresenter;

bool CpuUpload::Ready(const rex::ui::vulkan::VulkanDevice* device, VkDeviceSize bytes) {
  if (device_) return device_ == device && bytes_ >= bytes;
  const auto& dfn = device->functions();
  const VkDevice vk_device = device->device();
  VkCommandPoolCreateInfo pool_info{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
  pool_info.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;  // begun again each frame
  pool_info.queueFamilyIndex = device->queue_family_graphics_compute();
  if (dfn.vkCreateCommandPool(vk_device, &pool_info, nullptr, &pool_) != VK_SUCCESS) return false;
  VkCommandBufferAllocateInfo allocate_info{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
  allocate_info.commandPool = pool_;
  allocate_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  allocate_info.commandBufferCount = 1;
  if (dfn.vkAllocateCommandBuffers(vk_device, &allocate_info, &commands_) != VK_SUCCESS) return false;
  VkFenceCreateInfo fence_info{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
  if (dfn.vkCreateFence(vk_device, &fence_info, nullptr, &fence_) != VK_SUCCESS) return false;
  VkBufferCreateInfo buffer_info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
  buffer_info.size = bytes;
  buffer_info.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
  buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
  if (dfn.vkCreateBuffer(vk_device, &buffer_info, nullptr, &buffer_) != VK_SUCCESS) return false;
  VkMemoryRequirements requirements;
  dfn.vkGetBufferMemoryRequirements(vk_device, buffer_, &requirements);
  memory_type_ =
      rex::ui::vulkan::util::ChooseHostMemoryType(device->memory_types(), requirements.memoryTypeBits, false);
  if (memory_type_ == UINT32_MAX) return false;
  VkMemoryAllocateInfo memory_info{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
  memory_info.allocationSize = requirements.size;
  memory_info.memoryTypeIndex = memory_type_;
  if (dfn.vkAllocateMemory(vk_device, &memory_info, nullptr, &memory_) != VK_SUCCESS) return false;
  if (dfn.vkBindBufferMemory(vk_device, buffer_, memory_, 0) != VK_SUCCESS) return false;
  void* mapped = nullptr;
  if (dfn.vkMapMemory(vk_device, memory_, 0, VK_WHOLE_SIZE, 0, &mapped) != VK_SUCCESS) return false;
  mapped_ = static_cast<uint32_t*>(mapped);
  device_ = device;
  bytes_ = bytes;
  return true;
}

bool CpuUpload::Hand(rex::ui::Presenter& presenter, const uint8_t* rgba, uint32_t width, uint32_t height,
                     const uint8_t table[3][256], WindowPainter& painter) {
  const auto& dfn = device_->functions();
  if (pending_) {  // the last copy is done before its buffer is filled again
    dfn.vkWaitForFences(device_->device(), 1, &fence_, VK_TRUE, UINT64_MAX);
    dfn.vkResetFences(device_->device(), 1, &fence_);
    pending_ = false;
  }
  Fill(rgba, width, height, table);
  rex::ui::vulkan::util::FlushMappedMemoryRange(device_, memory_, memory_type_);
  return presenter.RefreshGuestOutput(
      width, height, 16, 9, [&](rex::ui::Presenter::GuestOutputRefreshContext& context) -> bool {
        context.SetIs8bpc(true);
        return Copy(static_cast<VulkanPresenter::VulkanGuestOutputRefreshContext&>(context), width, height);
      },
      [&painter](rex::ui::Presenter::GuestOutputRefreshTail tail) { painter.Run(std::move(tail)); });
}

void CpuUpload::Fill(const uint8_t* rgba, uint32_t width, uint32_t height, const uint8_t table[3][256]) {
  // Each channel's 10-bit word in place, made once a picture, so a pixel is three look-ups and three ORs
  const auto widen = [](uint32_t v) { return v << 2 | v >> 6; };  // 8 bits to 10
  uint32_t words[3][256];
  for (uint32_t channel = 0; channel < 3; ++channel) {
    for (uint32_t i = 0; i < 256; ++i) words[channel][i] = widen(table[channel][i]) << (10 * channel);
  }
  constexpr uint32_t kOpaque = 3u << 30;
  const size_t pixels = size_t{width} * height;
  for (size_t i = 0; i < pixels; ++i) {
    uint32_t word;
    std::memcpy(&word, rgba + 4 * i, 4);  // bytes r, g, b, a: little-endian, r in the low byte
    mapped_[i] = words[0][word & 0xFF] | words[1][(word >> 8) & 0xFF] | words[2][(word >> 16) & 0xFF] | kOpaque;
  }
}

bool CpuUpload::Copy(VulkanPresenter::VulkanGuestOutputRefreshContext& context, uint32_t width, uint32_t height) {
  const auto& dfn = device_->functions();
  VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
  begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  if (dfn.vkBeginCommandBuffer(commands_, &begin) != VK_SUCCESS) return false;
  VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
  barrier.srcAccessMask = 0;  // all of it is written: what was there goes (after the presenter's last read)
  barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
  barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
  barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  barrier.image = context.image();
  barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
  dfn.vkCmdPipelineBarrier(commands_,
                           context.image_ever_written_previously() ? VulkanPresenter::kGuestOutputInternalStageMask
                                                                   : VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                           VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);
  VkBufferImageCopy region{};
  region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
  region.imageExtent = {width, height, 1};
  dfn.vkCmdCopyBufferToImage(commands_, buffer_, context.image(), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
  barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;  // then as the presenter reads it
  barrier.dstAccessMask = VulkanPresenter::kGuestOutputInternalAccessMask;
  barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
  barrier.newLayout = VulkanPresenter::kGuestOutputInternalLayout;
  dfn.vkCmdPipelineBarrier(commands_, VK_PIPELINE_STAGE_TRANSFER_BIT, VulkanPresenter::kGuestOutputInternalStageMask,
                           0, 0, nullptr, 0, nullptr, 1, &barrier);
  if (dfn.vkEndCommandBuffer(commands_) != VK_SUCCESS) return false;
  VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
  submit.commandBufferCount = 1;
  submit.pCommandBuffers = &commands_;
  auto queue = device_->AcquireQueue(device_->queue_family_graphics_compute(), 0);
  if (dfn.vkQueueSubmit(queue.queue(), 1, &submit, fence_) != VK_SUCCESS) return false;
  pending_ = true;
  return true;
}

}  // namespace native_renderer

#endif  // NATIVE_RENDERER_NGL_VK
