// How long the GPU works on each frame, and on which part of it: a time stamp as the first command of the frame's
// command buffer, one where each part ends and one as the last command, read once the frame's fence has signalled. The
// time from the first to the last is the GPU's work on the frame, with one caveat: in a window the frame's copies wait
// for the window's image, so when the display holds the image back that wait is in the time too.
//
// A GPU or queue without time stamps gets no pool: every call then does nothing, and no time is ever reported.
#pragma once

#include <stdint.h>

#include "ngl_vk.h"
#include "../vulkan_types.h"
#include "gpu_device.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

// Times the GPU's work on each part of each frame with time stamps.
class GpuFrameTimer {
public:
    constexpr explicit GpuFrameTimer(GpuDevice &gpu) : gpu_(gpu) {}

    // The pool of the stamps, once there is a device. Without one the renderer runs as before.
    void make();
    // With the GPU idle and the device still there.
    void destroy();

    // Recorded as the first command of the buffer.
    void frame_starts(VkCommandBuffer commands);
    // What was recorded since the last stamp was this part's work. Each part at most once a frame, in the parts' order.
    void part_ends(VkCommandBuffer commands, ngl_vk_gpu_part part);
    // Recorded as the last command before a frame is submitted: what follows the last part is the present.
    void frame_ends(VkCommandBuffer commands);
    // The frame's fence has signalled: its stamps are read.
    void frame_finished();

    // The GPU's time over the frames read since this was last asked.
    ngl_vk_gpu_times take_times();

private:
    static constexpr uint32_t STAMPS = NGL_VK_GPU_PARTS + 1;   // the frame's start and the end of each part

    void stamp(VkCommandBuffer commands, VkPipelineStageFlagBits stage);

    GpuDevice &gpu_;
    VkQueryPool pool_ = VK_NULL_HANDLE;
    double ns_per_tick_ = 0.0;
    uint64_t counting_bits_ = 0;    // the bits of a stamp that count; the rest are undefined
    uint32_t stamped_ = 0;          // the stamps in the buffer so far
    ngl_vk_gpu_part ended_[STAMPS] = {};   // the part each stamp after the first one ends
    bool complete_ = false;         // the buffer holds the frame's last stamp
    ngl_vk_gpu_times times_ = {};
};

}  // namespace
