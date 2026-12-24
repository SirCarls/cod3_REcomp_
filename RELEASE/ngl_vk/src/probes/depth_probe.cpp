#include "depth_probe.h"

#include <stdio.h>
#include <string.h>

#include "../ngl_vk_functions.h"

namespace {

void DepthProbe::destroy()
{
    gpu_.destroy(&texels_);
    for (Slot &slot : slots_)
        slot = Slot();
    next_slot_ = 0;
    point_count_ = 0;
    points_frame_ = 0;
    depth_count_ = 0;
    depths_frame_ = 0;
}

uint64_t DepthProbe::ask(const float (*points)[2], uint32_t count, uint64_t next_frame)
{
    if (!gpu_.device() || !points || !count) {
        point_count_ = 0;
        return 0;
    }
    if (count > NGL_VK_DEPTH_PROBES)
        count = NGL_VK_DEPTH_PROBES;
    memcpy(points_, points, (size_t)count * sizeof points_[0]);
    point_count_ = count;
    points_frame_ = next_frame;
    return next_frame;
}

uint32_t DepthProbe::results(float *depths, uint32_t at_most, uint64_t *frame)
{
    const bool some_are_on_the_gpu = slots_[0].state == Slot::State::submitted ||
                                     slots_[1].state == Slot::State::submitted;
    uint32_t count;

    // the frame on the GPU, if it is done already: a wait of no time only asks
    if (some_are_on_the_gpu && commands_.frame_pending() && commands_.wait_for_last_submit(0) == VK_SUCCESS)
        frame_finished();
    count = depth_count_ < at_most ? depth_count_ : at_most;
    if (depths && count)
        memcpy(depths, depths_, (size_t)count * sizeof depths[0]);
    if (frame)
        *frame = depths_frame_;
    return depths ? count : 0;
}

int DepthProbe::make_buffer()
{
    if (gpu_.make_host_buffer_to_read(SLOTS * NGL_VK_DEPTH_PROBES * sizeof(float), VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                                      &texels_)) {
        fprintf(stderr, "[ngl_vk] no buffer for the depth probes: none are read\n");
        destroy();
        return -1;
    }
    return 0;
}

bool DepthProbe::take_a_free_slot(uint32_t *number)
{
    // a slot left recorded by a frame that was never submitted is free again; one on the GPU is not
    for (Slot &slot : slots_) {
        if (slot.state == Slot::State::recorded)
            slot.state = Slot::State::free;
    }
    *number = next_slot_;
    if (slots_[*number].state != Slot::State::free)
        *number ^= 1u;
    return slots_[*number].state == Slot::State::free;
}

void DepthProbe::record(VkImage depth, VkExtent2D size, const VkViewport &view, uint64_t frame)
{
    VkBufferImageCopy copies[NGL_VK_DEPTH_PROBES];
    VkBufferMemoryBarrier to_host = { VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER };
    uint32_t copy_count = 0, slot_number;

    if (!point_count_ || points_frame_ != frame)
        return;
    if (!texels_.handle && make_buffer())
        return;
    if (!take_a_free_slot(&slot_number))
        return;     // (cannot happen: LastFrame::finish takes the results before the next draw records)

    Slot &slot = slots_[slot_number];

    memset(copies, 0, sizeof copies);
    for (uint32_t point = 0; point < point_count_; point++) {
        // A point's pixel is the one its place falls in, as the rasterizer samples a pixel at its center: (x, y) = the
        // viewport's corner + (ndc x + 1) / 2 x its width and (1 - ndc y) / 2 x its height (Direct3D's y up, the
        // target's rows down, as mesh.vert turns y over).
        const float x = view.x + (points_[point][0] * 0.5f + 0.5f) * view.width;
        const float y = view.y + (0.5f - points_[point][1] * 0.5f) * view.height;

        // (written this way round, a NaN place is off the target too)
        slot.on_target[point] = x >= 0.0f && y >= 0.0f && x < (float)size.width && y < (float)size.height;
        if (!slot.on_target[point])
            continue;

        VkBufferImageCopy &copy = copies[copy_count++];

        // a depth aspect's buffer offset must be a multiple of 4: every float's is
        copy.bufferOffset = (first_texel(slot_number) + point) * sizeof(float);
        copy.imageSubresource.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
        copy.imageSubresource.layerCount = 1;
        copy.imageOffset = { (int32_t)x, (int32_t)y, 0 };
        copy.imageExtent = { 1, 1, 1 };
    }
    if (copy_count) {
        vkCmdCopyImageToBuffer(commands_.buffer(), depth, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, texels_.handle,
                               copy_count, copies);
        to_host.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        to_host.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
        to_host.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        to_host.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        to_host.buffer = texels_.handle;
        to_host.offset = first_texel(slot_number) * sizeof(float);
        to_host.size = NGL_VK_DEPTH_PROBES * sizeof(float);
        vkCmdPipelineBarrier(commands_.buffer(), VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 0, NULL,
                             1, &to_host, 0, NULL);
    }
    slot.frame = points_frame_;
    slot.point_count = point_count_;
    slot.state = Slot::State::recorded;
    next_slot_ = slot_number ^ 1u;
    point_count_ = 0;       // they were this frame's alone
}

void DepthProbe::frame_submitted()
{
    for (Slot &slot : slots_) {
        if (slot.state == Slot::State::recorded)
            slot.state = Slot::State::submitted;
    }
    point_count_ = 0;       // points given for a frame that read none (it had no meshes) are dropped with it
}

void DepthProbe::frame_finished()
{
    const uint32_t older = slots_[1].frame < slots_[0].frame ? 1u : 0u;

    take_results(older);            // first, so that the newer one's stay if both are in
    take_results(older ^ 1u);
}

void DepthProbe::take_results(uint32_t slot_number)
{
    Slot &slot = slots_[slot_number];

    if (slot.state != Slot::State::submitted)
        return;
    const float *const texels = static_cast<const float *>(texels_.mapped) + first_texel(slot_number);

    for (uint32_t point = 0; point < slot.point_count; point++)
        depths_[point] = slot.on_target[point] ? texels[point] : -1.0f;
    depth_count_ = slot.point_count;
    depths_frame_ = slot.frame;
    slot.state = Slot::State::free;
}

void DepthProbe::forget_results()
{
    for (Slot &slot : slots_) {
        slot.state = Slot::State::free;
        slot.point_count = 0;
    }
    depth_count_ = 0;
}

}  // namespace
