#include "window_readback.h"

#include <stdio.h>

#include "../ngl_vk_functions.h"

namespace {

bool WindowReadback::turn(bool on)
{
    if (on == on_)
        return false;
    on_ = on;
    if (!on && gpu_.device())
        free_buffer();              // nothing is kept while it is off
    return true;
}

bool WindowReadback::expect_pictures(bool can_be_copied_from)
{
    usable_ = on_ && can_be_copied_from;
    if (on_ && !usable_) {
        if (!said_not_usable_)
            fprintf(stderr, "[ngl_vk] the window's images can't be copied out: no window read-back\n");
        said_not_usable_ = true;
    }
    return usable_;
}

void WindowReadback::free_buffer()
{
    last_frame_.finish();           // a frame on its way may still be copying into it
    gpu_.destroy(&pixels_);
    size_ = 0;
    copied_ = false;
}

bool WindowReadback::make_buffer(VkDeviceSize size)
{
    free_buffer();
    if (gpu_.make_host_buffer_to_read(size, VK_BUFFER_USAGE_TRANSFER_DST_BIT, &pixels_)) {
        if (!said_no_buffer_)
            fprintf(stderr, "[ngl_vk] the window read-back's buffer (%llu bytes) couldn't be made\n",
                    (unsigned long long)size);
        said_no_buffer_ = true;
        free_buffer();
        return false;
    }
    size_ = size;
    return true;
}

// (the swapchain asks for 8 bits a color, but takes the surface's first format when there is no such one)
uint32_t WindowReadback::bytes_of_a_pixel(VkFormat format)
{
    switch (format) {
    case VK_FORMAT_B8G8R8A8_UNORM:
    case VK_FORMAT_B8G8R8A8_SRGB:
    case VK_FORMAT_R8G8B8A8_UNORM:
    case VK_FORMAT_R8G8B8A8_SRGB:
    case VK_FORMAT_A8B8G8R8_UNORM_PACK32:
    case VK_FORMAT_A2B10G10R10_UNORM_PACK32:
    case VK_FORMAT_A2R10G10B10_UNORM_PACK32:
        return 4;
    case VK_FORMAT_R16G16B16A16_SFLOAT:
        return 8;
    default:
        return 0;
    }
}

void WindowReadback::record(const WindowPictures &pictures, uint32_t index)
{
    const VkImage image = pictures.images[index];
    const uint32_t bytes = bytes_of_a_pixel(pictures.format);
    VkBufferImageCopy copy = {};
    VkBufferMemoryBarrier to_host = { VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER };

    if (!on_ || !usable_)
        return;
    if (!bytes) {
        if (!said_format_)
            fprintf(stderr, "[ngl_vk] the window read-back can't copy the window's format %d\n",
                    (int)pictures.format);
        said_format_ = true;
        return;
    }

    const VkDeviceSize size = (VkDeviceSize)pictures.size.width * pictures.size.height * bytes;

    if (size != size_ && !make_buffer(size))        // the window's size changed (the last frame is done)
        return;
    commands_.image_barrier(image, pictures.layout_to_show, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                            VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                            VK_ACCESS_TRANSFER_READ_BIT,
                            VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                            VK_PIPELINE_STAGE_TRANSFER_BIT);
    copy.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    copy.imageSubresource.layerCount = 1;
    copy.imageExtent.width = pictures.size.width;
    copy.imageExtent.height = pictures.size.height;
    copy.imageExtent.depth = 1;
    vkCmdCopyImageToBuffer(commands_.buffer(), image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, pixels_.handle, 1, &copy);
    commands_.image_barrier(image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, pictures.layout_to_show, 0, 0,
                            VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
    to_host.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    to_host.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
    to_host.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    to_host.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    to_host.buffer = pixels_.handle;
    to_host.size = VK_WHOLE_SIZE;
    vkCmdPipelineBarrier(commands_.buffer(), VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 0,
                         nullptr, 1, &to_host, 0, nullptr);
    copied_size_ = pictures.size;
    copied_format_ = pictures.format;
    copied_ = true;
}

const void *WindowReadback::pixels(bool has_a_window, uint32_t *width, uint32_t *height, uint32_t *format)
{
    if (!on_)
        return nullptr;
    if (!has_a_window) {            // whoever has the window shows the frames (Call of Duty 3: the SDK presenter)
        if (!said_no_window_)
            fprintf(stderr, "[ngl_vk] the window read-back has no window of ngl_vk's to read (a borrowed device or "
                    "none): nothing to give\n");
        said_no_window_ = true;
        return nullptr;
    }
    if (!usable_ || !copied_)       // (pictures that can't be copied from have been said once already)
        return nullptr;
    last_frame_.finish();           // the copy is done
    *width = copied_size_.width;
    *height = copied_size_.height;
    *format = (uint32_t)copied_format_;
    return pixels_.mapped;
}

}  // namespace
