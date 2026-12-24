#include "window_overlay.h"

#include <stdio.h>

#include "../ngl_vk_functions.h"
#include "../vulkan_handles.h"

namespace {

void WindowOverlay::set(ngl_vk_window_overlay_fn draw, void *user)
{
    draw_ = draw;
    user_ = user;
}

void WindowOverlay::forget_pictures()
{
    for (uint32_t i = 0; i < count_; i++) {
        vkDestroyFramebuffer(gpu_.device(), framebuffers_[i], nullptr);
        vkDestroyImageView(gpu_.device(), views_[i], nullptr);
        framebuffers_[i] = VK_NULL_HANDLE;
        views_[i] = VK_NULL_HANDLE;
    }
    count_ = 0;
    failed_ = false;
}

void WindowOverlay::destroy()
{
    forget_pictures();
    vkDestroyRenderPass(gpu_.device(), render_pass_, nullptr);
    render_pass_ = VK_NULL_HANDLE;
}

bool WindowOverlay::make_render_pass(const WindowPictures &pictures)
{
    VkAttachmentDescription attachment = {};
    const VkAttachmentReference color = { 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
    VkSubpassDescription subpass = {};
    VkSubpassDependency after_copy = {};
    VkRenderPassCreateInfo info = { VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO };

    attachment.format = pictures.format;
    attachment.samples = VK_SAMPLE_COUNT_1_BIT;
    attachment.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;         // the placed picture and its bars
    attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachment.initialLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    attachment.finalLayout = pictures.layout_to_show;       // shown straight after
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &color;
    // the window copy's blit (a transfer, made visible by record()'s barrier) before the draws
    after_copy.srcSubpass = VK_SUBPASS_EXTERNAL;
    after_copy.dstSubpass = 0;
    after_copy.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    after_copy.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    after_copy.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    info.attachmentCount = 1;
    info.pAttachments = &attachment;
    info.subpassCount = 1;
    info.pSubpasses = &subpass;
    info.dependencyCount = 1;
    info.pDependencies = &after_copy;
    if (vkCreateRenderPass(gpu_.device(), &info, nullptr, &render_pass_) != VK_SUCCESS) {
        render_pass_ = VK_NULL_HANDLE;
        return false;
    }
    format_ = pictures.format;
    layout_to_show_ = pictures.layout_to_show;
    return true;
}

// The view and the framebuffer of one of the pictures. nullptr when both are made, else which one couldn't be.
const char *WindowOverlay::make_framebuffer(const WindowPictures &pictures, uint32_t index)
{
    VkImageViewCreateInfo info = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };

    info.image = pictures.images[index];
    info.viewType = VK_IMAGE_VIEW_TYPE_2D;
    info.format = pictures.format;
    info.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    info.subresourceRange.levelCount = 1;
    info.subresourceRange.layerCount = 1;
    if (vkCreateImageView(gpu_.device(), &info, nullptr, &views_[index]) != VK_SUCCESS) {
        views_[index] = VK_NULL_HANDLE;
        return "an image view";
    }
    if (gpu_.make_framebuffer(render_pass_, views_[index], pictures.size, &framebuffers_[index]) != VK_SUCCESS) {
        vkDestroyImageView(gpu_.device(), views_[index], nullptr);
        views_[index] = VK_NULL_HANDLE;
        framebuffers_[index] = VK_NULL_HANDLE;
        return "a framebuffer";
    }
    return nullptr;
}

// The render pass for these pictures, and a view and a framebuffer for each of them, when they aren't there yet.
bool WindowOverlay::make_ready(const WindowPictures &pictures)
{
    const char *missing = nullptr;

    if (failed_)
        return false;
    if (!can_be_drawn_into_) {
        fprintf(stderr, "[ngl_vk] the window's images can't be drawn into: no window overlay\n");
        failed_ = true;
        return false;
    }
    if (render_pass_ && (format_ != pictures.format || layout_to_show_ != pictures.layout_to_show)) {
        forget_pictures();          // (nothing uses the old pass: its framebuffers went with the old pictures)
        vkDestroyRenderPass(gpu_.device(), render_pass_, nullptr);
        render_pass_ = VK_NULL_HANDLE;
    }
    if (!render_pass_ && !make_render_pass(pictures))
        missing = "its render pass";
    while (!missing && count_ < pictures.count) {
        missing = make_framebuffer(pictures, count_);
        if (!missing)
            count_++;
    }
    if (missing) {
        fprintf(stderr, "[ngl_vk] the window overlay's %s couldn't be made: frames are shown without it\n", missing);
        failed_ = true;             // (what was made is freed with the pictures)
        return false;
    }
    return true;
}

bool WindowOverlay::record(const WindowPictures &pictures, uint32_t index, const VkRect2D &place)
{
    VkRenderPassBeginInfo pass = { VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO };
    ngl_vk_window_overlay_frame frame;

    if (!draw_ || !make_ready(pictures))
        return false;
    commands_.image_barrier(pictures.images[index], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                            VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT,
                            VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                            VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
    pass.renderPass = render_pass_;
    pass.framebuffer = framebuffers_[index];
    pass.renderArea.extent = pictures.size;
    vkCmdBeginRenderPass(commands_.buffer(), &pass, VK_SUBPASS_CONTENTS_INLINE);
    frame.commands = (void *)commands_.buffer();
    frame.render_pass = bits_of_handle(render_pass_);
    frame.format = (uint32_t)pictures.format;
    frame.width = pictures.size.width;
    frame.height = pictures.size.height;
    frame.image_index = index;
    frame.image_count = pictures.count;
    frame.picture_x = place.offset.x;
    frame.picture_y = place.offset.y;
    frame.picture_width = place.extent.width;
    frame.picture_height = place.extent.height;
    draw_(&frame, user_);
    vkCmdEndRenderPass(commands_.buffer());         // the pass leaves the picture ready to be shown
    return true;
}

}  // namespace
