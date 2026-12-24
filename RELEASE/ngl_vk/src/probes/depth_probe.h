// The picture's depth at chosen points, read back for the game (ngl_vk.h, ngl_vk_probe_depth and
// ngl_vk_probe_results).
//
// [rexglue-native thread2] 2026-11-24: the texels are copied where copy_soft_depth copies the whole depth (the image
// already in its transfer layout, after the opaque half, its barriers covering the copy), into a host-cached buffer of
// two slots: the frame being recorded takes one, the frame on the GPU may hold the other. A slot's depths are read
// once its frame's fence has signalled: in LastFrame::finish, which waits for it anyway before the next draw records,
// or in results() when the fence is already signalled (asked without waiting). The depth is D32_SFLOAT (DEPTH_FORMAT),
// so a texel's copy is the float the depth test compared, 4 bytes, no unpacking.
//
// Nothing is made and nothing is recorded until a game gives points.
#pragma once

#include <stdint.h>

#include "../device/frame_commands.h"
#include "../device/gpu_buffer.h"
#include "../device/gpu_device.h"
#include "../vulkan_types.h"
#include "ngl_vk.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

class DepthProbe {
public:
    constexpr DepthProbe(GpuDevice &gpu, FrameCommands &commands) : gpu_(gpu), commands_(commands) {}
    // At ngl_vk_shutdown, with the GPU idle and the device still there: nothing is kept.
    void destroy();

    // ----- What the game calls

    // The points to read in the next frame drawn (its number: next_frame), instead of those given before; at most
    // NGL_VK_DEPTH_PROBES. Gives that number, or 0 when there is nothing to read.
    uint64_t ask(const float (*points)[2], uint32_t count, uint64_t next_frame);
    // The newest finished frame's depths, in the order of its points (-1: a point off the target); gives how many.
    uint32_t results(float *depths, uint32_t at_most, uint64_t *frame);

    // ----- What a frame does

    // The points' texels copied from the depth image (size; in its transfer source layout). A point is placed through
    // view, the meshes' viewport. frame: the number of the frame being recorded.
    void record(VkImage depth, VkExtent2D size, const VkViewport &view, uint64_t frame);
    // The frame's commands have been handed to the GPU.
    void frame_submitted();
    // The GPU has done the submitted frame.
    void frame_finished();

    // The target changed its size: depths not yet read were read at the old one. The points for the next frame stay.
    void forget_results();

private:
    static constexpr uint32_t SLOTS = 2;

    // One frame's texels on their way back.
    struct Slot {
        enum class State : uint8_t { free, recorded, submitted };   // recorded: in the commands being made

        State state = State::free;
        uint64_t frame = 0;
        uint32_t point_count = 0;
        bool on_target[NGL_VK_DEPTH_PROBES] = {};
    };

    int make_buffer();
    bool take_a_free_slot(uint32_t *number);
    void take_results(uint32_t slot_number);
    // Where a slot's texels are in the buffer, counted in floats.
    static size_t first_texel(uint32_t slot_number) { return (size_t)slot_number * NGL_VK_DEPTH_PROBES; }

    GpuDevice &gpu_;
    FrameCommands &commands_;

    float points_[NGL_VK_DEPTH_PROBES][2] = {};
    uint32_t point_count_ = 0;
    uint64_t points_frame_ = 0;         // the frame they are for

    Slot slots_[SLOTS];
    uint32_t next_slot_ = 0;            // they are taken in turn
    GpuBuffer texels_;                  // both slots', a float each

    float depths_[NGL_VK_DEPTH_PROBES] = {};
    uint32_t depth_count_ = 0;
    uint64_t depths_frame_ = 0;
};

}  // namespace
