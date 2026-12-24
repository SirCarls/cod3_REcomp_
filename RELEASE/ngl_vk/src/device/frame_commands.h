// The renderer's command buffer: what a frame's work is recorded into, how it is handed to the GPU, and how the CPU
// knows the GPU has done it.
//
// One frame is on its way at a time. After submit_frame() the CPU goes on with the game's next frame while the GPU
// draws this one. The next call that writes memory the GPU may still be reading (the quads, a frame's corners and
// lights, the shadow's and the grass's constants, the picture) or records into the command buffer waits for it
// first (LastFrame::finish(), through wait_for_frame()).
//
// Between frames the same command buffer and fence make the copies a texture or a mesh needs at once: begin(),
// record them, submit_and_wait().
#pragma once

#include <stdint.h>

#include "../vulkan_types.h"
#include "gpu_device.h"
#include "gpu_frame_timer.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

class FrameCommands {
public:
    constexpr explicit FrameCommands(GpuDevice &gpu) : gpu_(gpu), timer_(gpu) {}

    // The pool, the command buffer and the fence, once there is a device (the renderer's own or a borrowed one).
    // 0, or -1 (said on stderr).
    int make();
    // At ngl_vk_shutdown, with the GPU idle and the device still there.
    void destroy();

    // What everything is recorded into, between begin() and the submit.
    VkCommandBuffer buffer() const { return buffer_; }
    // For a part that needs a command buffer of its own as well (ngl_vk_output).
    VkCommandPool pool() const { return pool_; }

    // ----- Recording and submitting. Each gives the first result that is not VK_SUCCESS, and stops there.

    // The command buffer emptied and open for recording. The last frame must be finished.
    VkResult begin();
    // The end of a frame. In a window the GPU waits with its copy into the window's image until image_ready, and
    // signals image_done after it; both VK_NULL_HANDLE without one.
    VkResult submit_frame(VkSemaphore image_ready, VkSemaphore image_done);
    // The end of anything that is not a frame: submitted, and waited for.
    VkResult submit_and_wait();

    // ----- Waiting

    // A submitted frame may still be on the GPU.
    bool frame_pending() const { return frame_pending_; }
    // Waits until the submitted frame is done; false when there is none.
    bool wait_for_frame();
    // Waits for the last submit, at most this long; 0 only asks whether it is done (VK_SUCCESS: it is).
    VkResult wait_for_last_submit(uint64_t at_most_ns) const;
    // side219: how long wait_for_frame() has waited since this was last asked, in nanoseconds, and (waits, when not
    // NULL) how many times.
    uint64_t take_waited_time(uint32_t *waits);
    // In the frame being recorded: what came since the last such mark was this part's work (GpuFrameTimer).
    void part_ends(ngl_vk_gpu_part part) { timer_.part_ends(buffer_, part); }
    // How long the GPU has worked, by part, on the frames waited for since this was last asked.
    ngl_vk_gpu_times take_gpu_times() { return timer_.take_times(); }

    // ----- Counting frames

    // The frames submitted since the start.
    uint64_t frames_submitted() const { return frames_submitted_; }
    // The number of the next one, from 1: what a mark is given that says "in this frame".
    uint64_t frame_being_built() const { return frames_submitted_ + 1; }
    void count_frame() { frames_submitted_++; }

    // ----- Who is using the command buffer

    // [rexglue-native thread2] 2026-11-24: a frame's commands are being recorded or submitted now (draw(), or
    // ngl_vk_end_frame()'s submit with its overlay). What such a frame uses can't be replaced meanwhile.
    bool recording_frame() const { return recording_frame_; }
    void set_recording_frame(bool on) { recording_frame_ = on; }
    // [acct2-bro] 2026-11-08: the game records a frame itself (ngl_vk_begin_frame() to ngl_vk_end_frame()).
    bool game_frame_open() const { return game_frame_open_; }
    void set_game_frame_open(bool open) { game_frame_open_ = open; }

    // ----- Layout changes of an image, recorded into the command buffer: what was done to it before (from_access,
    // from_stage) is finished and seen by what comes after (to_access, to_stage).

    void image_barrier(VkImage image, VkImageLayout from, VkImageLayout to, VkAccessFlags from_access,
                       VkAccessFlags to_access, VkPipelineStageFlags from_stage, VkPipelineStageFlags to_stage) const;
    // The same, recorded into a command buffer of the caller's.
    static void image_barrier(VkCommandBuffer commands, VkImage image, VkImageLayout from, VkImageLayout to,
                              VkAccessFlags from_access, VkAccessFlags to_access, VkPipelineStageFlags from_stage,
                              VkPipelineStageFlags to_stage);
    // [rexglue-native] rn34: the same for an image's first `levels` levels and `layers` layers (a cube has six).
    void layers_barrier(VkImage image, uint32_t levels, uint32_t layers, VkImageLayout from, VkImageLayout to,
                        VkAccessFlags from_access, VkAccessFlags to_access, VkPipelineStageFlags from_stage,
                        VkPipelineStageFlags to_stage) const;
    // A depth image's.
    void depth_barrier(VkImage image, VkImageLayout from, VkImageLayout to, VkAccessFlags from_access,
                       VkAccessFlags to_access, VkPipelineStageFlags from_stage, VkPipelineStageFlags to_stage) const;

private:
    static void record_barrier(VkCommandBuffer commands, VkImageAspectFlags aspect, VkImage image, uint32_t levels,
                               uint32_t layers, VkImageLayout from, VkImageLayout to, VkAccessFlags from_access,
                               VkAccessFlags to_access, VkPipelineStageFlags from_stage,
                               VkPipelineStageFlags to_stage);

    GpuDevice &gpu_;
    GpuFrameTimer timer_;
    VkCommandPool pool_ = VK_NULL_HANDLE;
    VkCommandBuffer buffer_ = VK_NULL_HANDLE;
    VkFence done_ = VK_NULL_HANDLE;     // signalled when the GPU has done the last submit
    bool frame_pending_ = false;
    uint64_t waited_ns_ = 0;
    uint32_t waits_ = 0;
    uint64_t frames_submitted_ = 0;
    bool recording_frame_ = false, game_frame_open_ = false;
};

}  // namespace
