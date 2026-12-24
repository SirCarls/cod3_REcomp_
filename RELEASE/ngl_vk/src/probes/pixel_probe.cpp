#include "pixel_probe.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../ngl_vk_functions.h"

namespace {

void PixelProbe::ask(bool on, uint32_t x, uint32_t y, bool borrowed_device_stores)
{
    wanted_ = on;
    pixel_[0] = x;
    pixel_[1] = y;
    borrowed_device_stores_ = borrowed_device_stores;
    if (on && !gpu_.device())
        asked_before_start_ = true;
}

uint32_t PixelProbe::results(ngl_vk_zprobe_record *records, uint32_t at_most, uint32_t *fragments,
                             uint64_t *frame) const
{
    const uint32_t count = result_count_ < at_most ? result_count_ : at_most;

    if (records && count)
        memcpy(records, results_, (size_t)count * sizeof records[0]);
    if (fragments)
        *fragments = result_fragments_;
    if (frame)
        *frame = result_frame_;
    return records ? count : 0;
}

bool PixelProbe::device_can_store() const
{
    return gpu_.is_borrowed() ? borrowed_device_stores_ : gpu_.enabled_features().fragmentStoresAndAtomics != VK_FALSE;
}

bool PixelProbe::should_be_in_use()
{
    if (!wanted_)
        return false;
    if (!device_can_store()) {
        if (!said_device_cannot_)
            fprintf(stderr, "[ngl_vk] weapon-p1: the depth probe needs fragmentStoresAndAtomics, which this device "
                    "doesn't have on: it stays off\n");
        said_device_cannot_ = true;
        return false;
    }
    return true;
}

int PixelProbe::make_buffer()
{
    results_ = (ngl_vk_zprobe_record *)malloc(NGL_VK_ZPROBE_RECORDS * sizeof *results_);
    if (!results_ || gpu_.make_host_buffer(sizeof(Contents), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &buffer_)) {
        fprintf(stderr, "[ngl_vk] weapon-p1: no buffer for the depth probe: it stays off\n");
        free(results_);
        results_ = nullptr;
        buffer_ = {};
        return -1;
    }
    contents_ = static_cast<Contents *>(buffer_.mapped);
    return 0;
}

void PixelProbe::point(VkDescriptorSet shadow_set) const
{
    const VkDescriptorBufferInfo whole_buffer = { buffer_.handle, 0, VK_WHOLE_SIZE };
    VkWriteDescriptorSet write = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };

    if (!buffer_.handle || shadow_set == VK_NULL_HANDLE)
        return;
    write.dstSet = shadow_set;
    write.dstBinding = 4;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    write.pBufferInfo = &whole_buffer;
    vkUpdateDescriptorSets(gpu_.device(), 1, &write, 0, NULL);
}

void PixelProbe::destroy()
{
    gpu_.destroy(&buffer_);
    contents_ = nullptr;
    free(results_);
    frame_notes_ = false;
    noting_frame_ = 0;
    results_ = nullptr;
    result_count_ = result_fragments_ = 0;
    result_frame_ = 0;
    said_device_cannot_ = false;
}

void PixelProbe::begin_frame(uint64_t frame)
{
    frame_notes_ = in_use_ && contents_;
    if (!frame_notes_)
        return;
    contents_->header = { { pixel_[0], pixel_[1] }, 0u, NGL_VK_ZPROBE_RECORDS };
    noting_frame_ = frame;
}

void PixelProbe::end_frame() const
{
    VkMemoryBarrier to_host = { VK_STRUCTURE_TYPE_MEMORY_BARRIER };

    if (!frame_notes_)
        return;
    to_host.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
    to_host.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
    vkCmdPipelineBarrier(commands_.buffer(), VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1,
                         &to_host, 0, NULL, 0, NULL);
}

void PixelProbe::frame_finished()
{
    if (!frame_notes_)
        return;
    result_fragments_ = contents_->header.fragments;
    result_count_ = result_fragments_ < NGL_VK_ZPROBE_RECORDS ? result_fragments_ : NGL_VK_ZPROBE_RECORDS;
    for (uint32_t i = 0; i < result_count_; i++) {
        const Record &noted = contents_->records[i];
        ngl_vk_zprobe_record &result = results_[i];

        result.kind = noted.kind_and_samples & 255u;
        result.samples = (noted.kind_and_samples >> 8) & 255u;
        result.flags = noted.flags;
        result.depth = noted.depth;
        result.inverse_w = noted.inverse_w;
        result.tint = noted.tint;
        memcpy(result.where, noted.where, sizeof result.where);
    }
    result_frame_ = noting_frame_;
    frame_notes_ = false;
}

}  // namespace
