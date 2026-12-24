// The renderer's command buffer (see frame_commands.h).
#include "frame_commands.h"

#include <stdio.h>

#include "../ngl_vk_functions.h"
#include "../vulkan_check.h"
#include "monotonic_clock.h"

namespace {

int FrameCommands::make()
{
    VkCommandPoolCreateInfo pool_info = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
    VkCommandBufferAllocateInfo buffer_info = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
    VkFenceCreateInfo fence_info = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };

    pool_info.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    pool_info.queueFamilyIndex = gpu_.queue_family();
    CHECK(vkCreateCommandPool(gpu_.device(), &pool_info, NULL, &pool_));
    buffer_info.commandPool = pool_;
    buffer_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    buffer_info.commandBufferCount = 1;
    CHECK(vkAllocateCommandBuffers(gpu_.device(), &buffer_info, &buffer_));
    CHECK(vkCreateFence(gpu_.device(), &fence_info, NULL, &done_));
    timer_.make();
    return 0;
}

void FrameCommands::destroy()
{
    timer_.destroy();
    vkDestroyFence(gpu_.device(), done_, NULL);
    vkDestroyCommandPool(gpu_.device(), pool_, NULL);   // and the command buffers made from it
    pool_ = VK_NULL_HANDLE;
    buffer_ = VK_NULL_HANDLE;
    done_ = VK_NULL_HANDLE;
    frame_pending_ = false;
    waited_ns_ = 0;
    waits_ = 0;
    frames_submitted_ = 0;
    recording_frame_ = false;
    game_frame_open_ = false;
}

VkResult FrameCommands::begin()
{
    VkCommandBufferBeginInfo info = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    VkResult result = vkResetFences(gpu_.device(), 1, &done_);

    if (result == VK_SUCCESS)
        result = vkResetCommandBuffer(buffer_, 0);
    info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    if (result == VK_SUCCESS)
        result = vkBeginCommandBuffer(buffer_, &info);
    if (result == VK_SUCCESS)
        timer_.frame_starts(buffer_);
    return result;
}

VkResult FrameCommands::submit_frame(VkSemaphore image_ready, VkSemaphore image_done)
{
    const VkPipelineStageFlags waiting_stage = VK_PIPELINE_STAGE_TRANSFER_BIT;
    VkSubmitInfo batch = { VK_STRUCTURE_TYPE_SUBMIT_INFO };
    VkResult result;

    timer_.frame_ends(buffer_);
    result = vkEndCommandBuffer(buffer_);
    batch.commandBufferCount = 1;
    batch.pCommandBuffers = &buffer_;
    if (image_ready) {
        batch.waitSemaphoreCount = 1;
        batch.pWaitSemaphores = &image_ready;
        batch.pWaitDstStageMask = &waiting_stage;
    }
    if (image_done) {
        batch.signalSemaphoreCount = 1;
        batch.pSignalSemaphores = &image_done;
    }
    if (result == VK_SUCCESS)
        result = gpu_.submit(batch, done_);
    if (result == VK_SUCCESS)
        frame_pending_ = true;
    return result;
}

VkResult FrameCommands::submit_and_wait()
{
    VkSubmitInfo batch = { VK_STRUCTURE_TYPE_SUBMIT_INFO };
    VkResult result = vkEndCommandBuffer(buffer_);

    batch.commandBufferCount = 1;
    batch.pCommandBuffers = &buffer_;
    if (result == VK_SUCCESS)
        result = gpu_.submit(batch, done_);
    if (result == VK_SUCCESS)
        result = wait_for_last_submit(GpuDevice::LONGEST_WAIT_NS);
    return result;
}

bool FrameCommands::wait_for_frame()
{
    uint64_t started;
    VkResult waited;

    if (!frame_pending_)
        return false;
    started = monotonic_clock_ns();
    waited = wait_for_last_submit(GpuDevice::LONGEST_WAIT_NS);
    if (waited != VK_SUCCESS)
        fprintf(stderr, "[ngl_vk] the last frame took over %llu s on the GPU\n",
                GpuDevice::LONGEST_WAIT_NS / 1000000000ull);
    gpu_.report_if_lost(waited, "the frame's fence");
    if (waited == VK_SUCCESS)
        timer_.frame_finished();
    waited_ns_ += monotonic_clock_ns() - started;
    waits_++;
    frame_pending_ = false;
    return true;
}

VkResult FrameCommands::wait_for_last_submit(uint64_t at_most_ns) const
{
    return vkWaitForFences(gpu_.device(), 1, &done_, VK_TRUE, at_most_ns);
}

uint64_t FrameCommands::take_waited_time(uint32_t *waits)
{
    const uint64_t waited = waited_ns_;

    if (waits)
        *waits = waits_;
    waited_ns_ = 0;
    waits_ = 0;
    return waited;
}

void FrameCommands::record_barrier(VkCommandBuffer commands, VkImageAspectFlags aspect, VkImage image,
                                   uint32_t levels, uint32_t layers, VkImageLayout from, VkImageLayout to,
                                   VkAccessFlags from_access, VkAccessFlags to_access,
                                   VkPipelineStageFlags from_stage, VkPipelineStageFlags to_stage)
{
    VkImageMemoryBarrier barrier = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER };

    barrier.srcAccessMask = from_access;
    barrier.dstAccessMask = to_access;
    barrier.oldLayout = from;
    barrier.newLayout = to;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = image;
    barrier.subresourceRange.aspectMask = aspect;
    barrier.subresourceRange.levelCount = levels;
    barrier.subresourceRange.layerCount = layers;
    vkCmdPipelineBarrier(commands, from_stage, to_stage, 0, 0, NULL, 0, NULL, 1, &barrier);
}

void FrameCommands::image_barrier(VkImage image, VkImageLayout from, VkImageLayout to, VkAccessFlags from_access,
                                  VkAccessFlags to_access, VkPipelineStageFlags from_stage,
                                  VkPipelineStageFlags to_stage) const
{
    image_barrier(buffer_, image, from, to, from_access, to_access, from_stage, to_stage);
}

void FrameCommands::image_barrier(VkCommandBuffer commands, VkImage image, VkImageLayout from, VkImageLayout to,
                                  VkAccessFlags from_access, VkAccessFlags to_access,
                                  VkPipelineStageFlags from_stage, VkPipelineStageFlags to_stage)
{
    record_barrier(commands, VK_IMAGE_ASPECT_COLOR_BIT, image, 1, 1, from, to, from_access, to_access, from_stage,
                   to_stage);
}

void FrameCommands::layers_barrier(VkImage image, uint32_t levels, uint32_t layers, VkImageLayout from,
                                   VkImageLayout to, VkAccessFlags from_access, VkAccessFlags to_access,
                                   VkPipelineStageFlags from_stage, VkPipelineStageFlags to_stage) const
{
    record_barrier(buffer_, VK_IMAGE_ASPECT_COLOR_BIT, image, levels, layers, from, to, from_access, to_access,
                   from_stage, to_stage);
}

void FrameCommands::depth_barrier(VkImage image, VkImageLayout from, VkImageLayout to, VkAccessFlags from_access,
                                  VkAccessFlags to_access, VkPipelineStageFlags from_stage,
                                  VkPipelineStageFlags to_stage) const
{
    record_barrier(buffer_, VK_IMAGE_ASPECT_DEPTH_BIT, image, 1, 1, from, to, from_access, to_access, from_stage,
                   to_stage);
}

}  // namespace
