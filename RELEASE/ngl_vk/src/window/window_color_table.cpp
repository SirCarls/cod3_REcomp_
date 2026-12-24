#include "window_color_table.h"

#include <stdio.h>
#include <string.h>

#include "../ngl_vk_functions.h"
#include "../picture_formats.h"

namespace {

void WindowColorTable::set(const uint32_t *table)
{
    is_on_ = table != nullptr;
    if (table)
        memcpy(table_, table, sizeof table_);
}

void WindowColorTable::free_image()
{
    vkDestroyFramebuffer(gpu_.device(), framebuffer_, nullptr);
    framebuffer_ = VK_NULL_HANDLE;
    gpu_.destroy(&image_);
    size_ = {};
}

// An image of the picture's size, and its framebuffer for the pass (which stays the same one: no other class draws with
// it on a device that has a window).
bool WindowColorTable::make_image(VkExtent2D size)
{
    free_image();
    if (gpu_.make_image(size.width, size.height, 1, TARGET_FORMAT,
                        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                            VK_IMAGE_USAGE_SAMPLED_BIT,             // [acct2-fh] 11-14: the sharpening samples it
                        &image_)) {
        fprintf(stderr, "[ngl_vk] no image for the window's color table: the window shows the target as drawn\n");
        return false;
    }
    size_ = size;
    fprintf(stderr, "[ngl_vk] the window shows the target through a color table (%ux%u)\n", size.width, size.height);
    if (gpu_.make_framebuffer(pass_.render_pass(), image_.view, size, &framebuffer_) != VK_SUCCESS) {
        fprintf(stderr, "[ngl_vk] no framebuffer for the window's color table: the target as drawn\n");
        return false;
    }
    return true;
}

bool WindowColorTable::record(const FinishedPicture &picture, FinishedPicture *through_table)
{
    ColorTablePass::Canvas canvas;

    if (!is_on_ || failed_)
        return false;
    if (pass_.make(picture.view, TARGET_FORMAT)) {
        fprintf(stderr, "[ngl_vk] the window's color table can't be drawn: the window shows the target as drawn\n");
        failed_ = true;
        return false;
    }
    if (!same_size(size_, picture.size))
        failed_ = !make_image(picture.size);
    if (failed_)
        return false;
    canvas.image = image_.handle;
    canvas.framebuffer = framebuffer_;
    canvas.size = size_;
    canvas.last_used_in = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
    canvas.layout_after = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;         // to be copied into the window
    canvas.next_use = VK_ACCESS_TRANSFER_READ_BIT;
    canvas.next_used_in = VK_PIPELINE_STAGE_TRANSFER_BIT;
    pass_.record(commands_.buffer(), picture, table_, canvas, { { 0, 0 }, picture.size });
    *through_table = { image_.handle, image_.view, size_ };
    return true;
}

}  // namespace
