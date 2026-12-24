// How a texture's pixels get into its image on the GPU.
//
// A texture is copied in at once: the CPU waits for the last frame, has the GPU make the copy and waits for that too
// (copy_now()). A game that makes textures while it plays switches batching on (ngl_vk_set_batched_textures). Then the
// pixels only go into a staging buffer, and the copies are recorded at the start of the next draw's commands, before
// any draw (leave_for_next_draw(), record()).
//
// [rexglue-native] 2026-11-09: that buffer has two halves, as the meshes' staging has (side220). The new textures go
// into this frame's half; the draw that records their copies then owns the half until its frame is done, and the next
// textures go into the other one. When a half or its list is full, what waits is copied in at once.
#pragma once

#include <stdint.h>

#include "../device/frame_commands.h"
#include "../device/gpu_buffer.h"
#include "../device/gpu_device.h"
#include "../device/last_frame.h"
#include "../vulkan_types.h"
#include "staging_buffer.h"
#include "texture.h"
#include "texture_pixels.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

class TextureUploads {
public:
    constexpr TextureUploads(GpuDevice &gpu, FrameCommands &commands, LastFrame &last_frame)
        : gpu_(gpu), commands_(commands), last_frame_(last_frame) {}
    // At ngl_vk_shutdown, with the GPU idle and the device still there.
    void destroy();

    // false when it can't be switched on: no device yet, or no room for the staging buffer (said on stderr); every
    // texture is then copied in on its own. What waits when it is switched off is recorded at the next draw all the
    // same.
    bool set_batching(bool on);
    // How many textures were left for a draw since this was last asked, and how often a full half was copied in at
    // once.
    uint64_t take_counts(uint64_t *flushes);

    // ----- One texture's pixels. read_in: the shader stages that read the texture.

    // Whether this many bytes can be left for the next draw. Not while the game records a frame itself: that frame's
    // copies have been recorded.
    bool can_wait(VkDeviceSize bytes) const;
    bool leave_for_next_draw(VkImage image, const TexturePixels &pixels);
    // The last frame must be finished (this records into its command buffer). staging: filled with the pixels; it may
    // be freed afterwards.
    bool copy_now(const StagingBuffer &staging, VkImage image, const TexturePixels &pixels,
                  VkPipelineStageFlags read_in);

    // ----- What waits

    // Into the frame's commands, before its draws.
    void record();
    // An image that is about to be destroyed takes its waiting pixels with it.
    void forget(VkImage image);
    void forget_all();

private:
    static constexpr VkDeviceSize HALF_BYTES = (VkDeviceSize)48 << 20;
    static constexpr uint32_t MOST_WAITING = 1024;      // textures in one half

    struct Waiting {
        VkImage image;
        uint32_t level_count;
        VkBufferImageCopy copies[MAX_TEXTURE_LEVELS];   // out of the staging buffer
    };

    bool make_staging();
    void free_staging();
    bool copy_waiting_now();
    void record_copy(VkBuffer from, VkImage image, uint32_t level_count, const VkBufferImageCopy *copies,
                     uint32_t copy_count, VkPipelineStageFlags read_in) const;

    GpuDevice &gpu_;
    FrameCommands &commands_;
    LastFrame &last_frame_;

    bool batching_ = false;
    GpuBuffer staging_;                     // two halves
    Waiting *waiting_ = nullptr;            // room for MOST_WAITING, made with the buffer
    uint32_t waiting_count_ = 0;
    uint32_t half_ = 0;                     // the half that new textures go into, and the bytes used in it
    VkDeviceSize half_used_ = 0;
    uint64_t left_for_a_draw_ = 0, flushes_ = 0;        // since take_counts()
};

}  // namespace
