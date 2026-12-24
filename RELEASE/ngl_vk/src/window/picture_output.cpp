#include "picture_output.h"

#include "../ngl_vk_functions.h"
#include "../vulkan_check.h"

namespace {

// The color table that changes nothing.
struct PlainColorTable {
    uint32_t colors[ColorTablePass::ENTRIES];

    constexpr PlainColorTable() : colors()
    {
        for (uint32_t value = 0; value < ColorTablePass::ENTRIES; value++)
            colors[value] = value | value << 8 | value << 16 | 0xFF000000u;
    }
};

static constexpr PlainColorTable plain_color_table;

int PictureOutput::make_commands()
{
    VkCommandBufferAllocateInfo buffer_info = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
    const VkFenceCreateInfo fence_info = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };

    buffer_info.commandPool = commands_.pool();
    buffer_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    buffer_info.commandBufferCount = 1;
    if (!buffer_)
        CHECK(vkAllocateCommandBuffers(gpu_.device(), &buffer_info, &buffer_));
    if (!done_)
        CHECK(vkCreateFence(gpu_.device(), &fence_info, nullptr, &done_));
    return 0;
}

// What it draws with, for images of this format, and the last one done with all of it.
int PictureOutput::make_ready(VkImageView picture, VkFormat format)
{
    if (!pass_.is_made_for(format)) {               // the pass goes, and its framebuffer with it
        wait_for_last();
        is_pending_ = false;                        // (also when the wait failed: there is nothing more to wait for)
        vkDestroyFramebuffer(gpu_.device(), framebuffer_, nullptr);
        framebuffer_ = VK_NULL_HANDLE;
    }
    if (pass_.make(picture, format) || make_commands())
        return -1;
    CHECK(wait_for_last());
    vkDestroyFramebuffer(gpu_.device(), framebuffer_, nullptr);
    framebuffer_ = VK_NULL_HANDLE;
    return 0;
}

int PictureOutput::draw(const FinishedPicture &picture, const Image &image, const uint32_t *table)
{
    VkCommandBufferBeginInfo begin = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    VkSubmitInfo batch = { VK_STRUCTURE_TYPE_SUBMIT_INFO };
    ColorTablePass::Canvas canvas;

    if (!image.image || !image.view || !image.size.width || !image.size.height)
        return -1;
    fit_.say_if_too_large_to_center(picture.size, "the output image", image.size, &said_too_large_to_center_);
    if (make_ready(picture.view, image.format))
        return -1;
    CHECK(gpu_.make_framebuffer(pass_.render_pass(), image.view, image.size, &framebuffer_));
    canvas.image = image.image;
    canvas.framebuffer = framebuffer_;
    canvas.size = image.size;
    canvas.last_used_in = image.last_used_in;
    if (!canvas.last_used_in)
        canvas.last_used_in = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
    canvas.layout_after = image.layout_after;
    canvas.next_use = image.next_use;
    canvas.next_used_in = image.next_used_in;
    if (!canvas.next_used_in)
        canvas.next_used_in = VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT;

    CHECK(vkResetFences(gpu_.device(), 1, &done_));
    CHECK(vkResetCommandBuffer(buffer_, 0));
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    CHECK(vkBeginCommandBuffer(buffer_, &begin));
    // (the place the program maps the mouse with too, INTEGER's whole multiple included)
    pass_.record(buffer_, picture, table ? table : plain_color_table.colors, canvas,
                 fit_.place_in_use(picture.size, image.size));
    CHECK(vkEndCommandBuffer(buffer_));
    batch.commandBufferCount = 1;
    batch.pCommandBuffers = &buffer_;
    CHECK(gpu_.submit(batch, done_));
    is_pending_ = true;
    return 0;
}

VkResult PictureOutput::wait_for_last()
{
    if (!is_pending_)
        return VK_SUCCESS;

    const VkResult result = vkWaitForFences(gpu_.device(), 1, &done_, VK_TRUE, GpuDevice::LONGEST_WAIT_NS);

    if (result == VK_SUCCESS)
        is_pending_ = false;
    return result;
}

void PictureOutput::destroy()
{
    vkDestroyFramebuffer(gpu_.device(), framebuffer_, nullptr);
    vkDestroyFence(gpu_.device(), done_, nullptr);
    framebuffer_ = VK_NULL_HANDLE;
    done_ = VK_NULL_HANDLE;
    buffer_ = VK_NULL_HANDLE;                       // (freed with its pool)
    is_pending_ = false;
}

}  // namespace
