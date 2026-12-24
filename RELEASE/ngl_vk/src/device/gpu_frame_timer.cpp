// The GPU's time on each frame (see gpu_frame_timer.h).
#include "gpu_frame_timer.h"

#include <stdio.h>

#include <vector>

#include "../ngl_vk_functions.h"

namespace {

void GpuFrameTimer::make()
{
    VkQueryPoolCreateInfo info = { VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO };
    VkPhysicalDeviceProperties properties;
    uint32_t family_count = 0;

    if (!vkCreateQueryPool || !vkDestroyQueryPool || !vkCmdResetQueryPool || !vkCmdWriteTimestamp ||
        !vkGetQueryPoolResults)
        return;
    vkGetPhysicalDeviceQueueFamilyProperties(gpu_.physical_device(), &family_count, NULL);
    std::vector<VkQueueFamilyProperties> families(family_count);
    vkGetPhysicalDeviceQueueFamilyProperties(gpu_.physical_device(), &family_count, families.data());
    vkGetPhysicalDeviceProperties(gpu_.physical_device(), &properties);
    const uint32_t family = gpu_.queue_family();
    const uint32_t bits = family < family_count ? families[family].timestampValidBits : 0;
    ns_per_tick_ = properties.limits.timestampPeriod;
    if (!bits || ns_per_tick_ <= 0.0) {
        fprintf(stderr, "[ngl_vk] this GPU has no time stamps: its time a frame is not measured\n");
        return;
    }
    counting_bits_ = bits >= 64 ? ~0ull : (1ull << bits) - 1;
    info.queryType = VK_QUERY_TYPE_TIMESTAMP;
    info.queryCount = STAMPS;
    if (vkCreateQueryPool(gpu_.device(), &info, NULL, &pool_) != VK_SUCCESS)
        pool_ = VK_NULL_HANDLE;
}

void GpuFrameTimer::destroy()
{
    if (pool_)
        vkDestroyQueryPool(gpu_.device(), pool_, NULL);
    pool_ = VK_NULL_HANDLE;
    stamped_ = 0;
    complete_ = false;
    times_ = {};
}

void GpuFrameTimer::stamp(VkCommandBuffer commands, VkPipelineStageFlagBits stage)
{
    vkCmdWriteTimestamp(commands, stage, pool_, stamped_);
    stamped_++;
}

void GpuFrameTimer::frame_starts(VkCommandBuffer commands)
{
    stamped_ = 0;
    complete_ = false;
    if (!pool_)
        return;
    vkCmdResetQueryPool(commands, pool_, 0, STAMPS);
    stamp(commands, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT);
}

void GpuFrameTimer::part_ends(VkCommandBuffer commands, ngl_vk_gpu_part part)
{
    // The last stamp is kept for the frame's end.
    if (!pool_ || !stamped_ || stamped_ >= STAMPS - 1)
        return;
    ended_[stamped_] = part;
    stamp(commands, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
}

void GpuFrameTimer::frame_ends(VkCommandBuffer commands)
{
    if (!pool_ || !stamped_)
        return;
    ended_[stamped_] = NGL_VK_GPU_PRESENT;
    stamp(commands, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
    complete_ = true;
}

void GpuFrameTimer::frame_finished()
{
    uint64_t stamps[STAMPS];

    if (!complete_)
        return;
    complete_ = false;
    if (vkGetQueryPoolResults(gpu_.device(), pool_, 0, stamped_, stamped_ * sizeof stamps[0], stamps,
                              sizeof stamps[0], VK_QUERY_RESULT_64_BIT) != VK_SUCCESS)
        return;
    for (uint32_t i = 1; i < stamped_; i++)
        times_.part_ns[ended_[i]] += (uint64_t)((double)((stamps[i] - stamps[i - 1]) & counting_bits_) * ns_per_tick_);
    times_.frames++;
}

ngl_vk_gpu_times GpuFrameTimer::take_times()
{
    const ngl_vk_gpu_times times = times_;

    times_ = {};
    return times;
}

}  // namespace
