#include "texture_uploads.h"

#include <stdio.h>
#include <string.h>

#include <new>

#include "../ngl_vk_functions.h"

namespace {

void TextureUploads::destroy()
{
    free_staging();
    batching_ = false;
    waiting_count_ = 0;
    half_ = 0;
    half_used_ = 0;
    left_for_a_draw_ = flushes_ = 0;
}

bool TextureUploads::set_batching(bool on)
{
    if (!on) {
        batching_ = false;
        return true;
    }
    if (!gpu_.device() || (!staging_.mapped && !make_staging()))
        return false;
    batching_ = true;
    return true;
}

bool TextureUploads::make_staging()
{
    waiting_ = new (std::nothrow) Waiting[MOST_WAITING];
    if (!waiting_ || gpu_.make_host_buffer(2 * HALF_BYTES, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, &staging_)) {
        fprintf(stderr, "[ngl_vk] no room for the textures' staging buffer: each texture is copied in on its own\n");
        free_staging();
        return false;
    }
    return true;
}

void TextureUploads::free_staging()
{
    gpu_.destroy(&staging_);
    delete[] waiting_;
    waiting_ = nullptr;
}

uint64_t TextureUploads::take_counts(uint64_t *flushes)
{
    const uint64_t textures = left_for_a_draw_;

    if (flushes)
        *flushes = flushes_;
    left_for_a_draw_ = flushes_ = 0;
    return textures;
}

bool TextureUploads::can_wait(VkDeviceSize bytes) const
{
    return batching_ && bytes <= HALF_BYTES && !commands_.game_frame_open();
}

bool TextureUploads::leave_for_next_draw(VkImage image, const TexturePixels &pixels)
{
    if ((half_used_ + pixels.bytes() > HALF_BYTES || waiting_count_ == MOST_WAITING) && !copy_waiting_now())
        return false;

    const VkDeviceSize start = half_ * HALF_BYTES + half_used_;
    Waiting &waiting = waiting_[waiting_count_++];

    pixels.copy_to(static_cast<uint8_t *>(staging_.mapped) + start);
    waiting.image = image;
    waiting.level_count = pixels.level_count();
    for (uint32_t level = 0; level < waiting.level_count; level++) {
        waiting.copies[level] = pixels.copies()[level];
        waiting.copies[level].bufferOffset += start;
    }
    half_used_ += (pixels.bytes() + 15) & ~(VkDeviceSize)15;    // the next one starts at a multiple of 16 bytes
    left_for_a_draw_++;
    return true;
}

bool TextureUploads::copy_now(const StagingBuffer &staging, VkImage image, const TexturePixels &pixels,
                              VkPipelineStageFlags read_in)
{
    if (commands_.begin() != VK_SUCCESS)
        return false;
    record_copy(staging.handle(), image, pixels.level_count(), pixels.copies(), pixels.copy_count(), read_in);
    return commands_.submit_and_wait() == VK_SUCCESS;
}

void TextureUploads::record()
{
    if (!waiting_count_)
        return;
    for (uint32_t i = 0; i < waiting_count_; i++)
        record_copy(staging_.handle, waiting_[i].image, waiting_[i].level_count,
                    waiting_[i].copies, waiting_[i].level_count,
                    VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
    forget_all();
    half_ ^= 1;     // (free: its frame is done, as only one frame is ever on its way)
}

bool TextureUploads::copy_waiting_now()
{
    last_frame_.finish();       // the draws' command buffer and fence are free
    if (commands_.begin() != VK_SUCCESS)
        return false;
    record();
    if (commands_.submit_and_wait() != VK_SUCCESS)
        return false;
    flushes_++;
    return true;
}

// The image's old pixels are given up (its layout is taken as undefined): every copy writes whole levels.
void TextureUploads::record_copy(VkBuffer from, VkImage image, uint32_t level_count, const VkBufferImageCopy *copies,
                                 uint32_t copy_count, VkPipelineStageFlags read_in) const
{
    const uint32_t faces = copy_count / level_count;    // (a cube's six, else one)

    commands_.layers_barrier(image, level_count, faces, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                             0, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                             VK_PIPELINE_STAGE_TRANSFER_BIT);
    vkCmdCopyBufferToImage(commands_.buffer(), from, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, copy_count, copies);
    commands_.layers_barrier(image, level_count, faces, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                             VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT,
                             VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, read_in);
}

void TextureUploads::forget(VkImage image)
{
    uint32_t kept = 0;

    for (uint32_t i = 0; i < waiting_count_; i++)
        if (waiting_[i].image != image)
            waiting_[kept++] = waiting_[i];
    waiting_count_ = kept;
}

void TextureUploads::forget_all()
{
    waiting_count_ = 0;
    half_used_ = 0;
}

}  // namespace
