#include "geometry_buffers.h"

#include <stdio.h>
#include <string.h>

#include <new>

#include "../ngl_vk_functions.h"

namespace {

int GeometryBuffers::make()
{
    if (!in_host_memory_ && make_on_gpu())
        return 0;
    if (gpu_.make_host_buffer((MESH_CORNERS + 2 * FRAME_CORNERS) * BYTES_PER_CORNER, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                              &corners_))
        return -1;
    return gpu_.make_host_buffer(INDICES * sizeof(uint16_t), VK_BUFFER_USAGE_INDEX_BUFFER_BIT, &indices_);
}

// Both buffers and the staging buffer that fills them; false when one can't be made, and then none is left.
bool GeometryBuffers::make_on_gpu()
{
    waiting_ = new (std::nothrow) WaitingCopies;
    if (waiting_ &&
        gpu_.make_device_buffer((MESH_CORNERS + 2 * FRAME_CORNERS) * BYTES_PER_CORNER,
                                VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, &corners_) == 0 &&
        gpu_.make_device_buffer(INDICES * sizeof(uint16_t), VK_BUFFER_USAGE_INDEX_BUFFER_BIT, &indices_) == 0 &&
        gpu_.make_host_buffer(2 * HALF_BYTES, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, &staging_) == 0) {
        forget_copies();
        return true;
    }
    fprintf(stderr, "[ngl_vk] the meshes' corners don't fit in the GPU's own memory: kept where the host sees them\n");
    destroy();
    return false;
}

void GeometryBuffers::destroy()
{
    gpu_.destroy(&corners_);
    gpu_.destroy(&indices_);
    gpu_.destroy(&staging_);
    delete waiting_;
    waiting_ = nullptr;
    half_ = 0;
    half_used_ = 0;
    staged_bytes_ = flushes_ = 0;
}

bool GeometryBuffers::write_corners(uint32_t first, const float *corners, uint32_t count)
{
    const VkDeviceSize offset = first * BYTES_PER_CORNER, bytes = count * BYTES_PER_CORNER;

    if (waiting_)
        return stage(&waiting_->corners, offset, corners, bytes);
    memcpy(static_cast<uint8_t *>(corners_.mapped) + offset, corners, bytes);
    return true;
}

bool GeometryBuffers::write_indices(uint32_t first, const uint16_t *indices, uint32_t count)
{
    const VkDeviceSize offset = first * sizeof *indices, bytes = count * sizeof *indices;

    if (waiting_)
        return stage(&waiting_->indices, offset, indices, bytes);
    memcpy(static_cast<uint8_t *>(indices_.mapped) + offset, indices, bytes);
    return true;
}

// The data into this frame's half, as much as fits at a time, and a copy for it on the list.
bool GeometryBuffers::stage(Copies *copies, VkDeviceSize offset, const void *data, VkDeviceSize bytes)
{
    const uint8_t *from = static_cast<const uint8_t *>(data);

    while (bytes) {
        const VkDeviceSize room = HALF_BYTES - half_used_;

        if (!room || copies->count == Copies::MOST) {
            if (!copy_waiting_now())
                return false;
            continue;
        }
        const VkDeviceSize part = bytes < room ? bytes : room;
        const VkDeviceSize at = half_ * HALF_BYTES + half_used_;
        VkBufferCopy *last = copies->count ? &copies->list[copies->count - 1] : nullptr;

        memcpy(static_cast<uint8_t *>(staging_.mapped) + at, from, part);
        if (last && last->srcOffset + last->size == at && last->dstOffset + last->size == offset)
            last->size += part;         // it goes on where the last copy ends, in both buffers
        else
            copies->list[copies->count++] = { at, offset, part };
        half_used_ += part;
        staged_bytes_ += part;
        from += part;
        offset += part;
        bytes -= part;
    }
    return true;
}

void GeometryBuffers::record_copies()
{
    if (!waiting_ || (!waiting_->corners.count && !waiting_->indices.count))
        return;
    if (waiting_->corners.count)
        vkCmdCopyBuffer(commands_.buffer(), staging_.handle, corners_.handle, waiting_->corners.count,
                        waiting_->corners.list);
    if (waiting_->indices.count)
        vkCmdCopyBuffer(commands_.buffer(), staging_.handle, indices_.handle, waiting_->indices.count,
                        waiting_->indices.list);

    // the draws after them read what was copied
    VkMemoryBarrier copied = { VK_STRUCTURE_TYPE_MEMORY_BARRIER };

    copied.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    copied.dstAccessMask = VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_INDEX_READ_BIT;
    vkCmdPipelineBarrier(commands_.buffer(), VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_VERTEX_INPUT_BIT, 0, 1,
                         &copied, 0, nullptr, 0, nullptr);
    forget_copies();
    half_ ^= 1;
}

bool GeometryBuffers::copy_waiting_now()
{
    last_frame_.finish();       // the draws' command buffer and fence are free
    if (commands_.begin() != VK_SUCCESS)
        return false;
    record_copies();
    if (commands_.submit_and_wait() != VK_SUCCESS)
        return false;
    flushes_++;
    return true;
}

void GeometryBuffers::forget_copies()
{
    if (waiting_)
        waiting_->corners.count = waiting_->indices.count = 0;
    half_used_ = 0;
}

uint64_t GeometryBuffers::take_counts(uint64_t *flushes)
{
    const uint64_t bytes = staged_bytes_;

    if (flushes)
        *flushes = flushes_;
    staged_bytes_ = flushes_ = 0;
    return bytes;
}

void GeometryBuffers::bind() const
{
    const VkDeviceSize from_the_start = 0;

    vkCmdBindVertexBuffers(commands_.buffer(), 0, 1, &corners_.handle, &from_the_start);
    vkCmdBindIndexBuffer(commands_.buffer(), indices_.handle, 0, VK_INDEX_TYPE_UINT16);
}

}  // namespace
