#include "shown_picture.h"

#include "../ngl_vk_functions.h"
#include "../picture_formats.h"
#include "../vulkan_check.h"
#include "ngl_vk.h"

namespace {

// ----- The sizes

static uint32_t at_least_one(double pixels)
{
    return pixels < 1.0 ? 1u : (uint32_t)pixels;
}

VkExtent2D ShownPicture::scene_size(VkExtent2D shown, uint32_t percent, VkExtent2D most)
{
    if (percent == WHOLE_SCALE)
        return shown;

    const double width = shown.width * (percent / 100.0), height = shown.height * (percent / 100.0);
    const double fits_width = most.width / width, fits_height = most.height / height;
    const double tighter = fits_width < fits_height ? fits_width : fits_height;
    const double shrink = tighter < 1.0 ? tighter : 1.0;
    const double nearest = shrink < 1.0 ? 0.0 : 0.5;     // (rounded, but never over the most)

    return { at_least_one(width * shrink + nearest), at_least_one(height * shrink + nearest) };
}

// ----- The images

int ShownPicture::make(VkExtent2D size, VkRenderPass render_pass)
{
    VkFramebufferCreateInfo info = { VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO };

    if (gpu_.make_image(size.width, size.height, 1, TARGET_FORMAT,
                        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                            VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                        &now_.color) ||
        gpu_.make_image(size.width, size.height, 1, DEPTH_FORMAT, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
                        &now_.depth))
        return -1;

    const VkImageView views[2] = { now_.color.view, now_.depth.view };

    info.renderPass = render_pass;
    info.attachmentCount = 2;
    info.pAttachments = views;
    info.width = size.width;
    info.height = size.height;
    info.layers = 1;
    CHECK(vkCreateFramebuffer(gpu_.device(), &info, nullptr, &now_.framebuffer));
    now_.size = size;
    return 0;
}

void ShownPicture::free(Images *images)
{
    vkDestroyFramebuffer(gpu_.device(), images->framebuffer, nullptr);
    gpu_.destroy(&images->color);
    gpu_.destroy(&images->depth);
    *images = Images();
}

int ShownPicture::begin_change(VkExtent2D shown, VkExtent2D scene, VkRenderPass render_pass)
{
    before_change_ = now_;
    now_ = Images();
    return same_size(shown, scene) ? 0 : make(shown, render_pass);
}

void ShownPicture::keep_change(uint32_t scale)
{
    free(&before_change_);
    scale_ = scale;
    enlarging_.forget_pictures();       // (the scene's target is another too)
}

void ShownPicture::undo_change()
{
    free(&now_);
    now_ = before_change_;
    before_change_ = Images();
}

void ShownPicture::destroy()
{
    free(&now_);
    enlarging_.destroy();
    scale_ = WHOLE_SCALE;
}

// ----- A frame

void ShownPicture::take_scene(const FinishedPicture &scene)
{
    // FSR 1 at most doubles a picture in one pass, and the smallest scene is a quarter of the picture each way
    static_assert(NGL_VK_SCENE_SCALE_LEAST * 4 >= WHOLE_SCALE, "two passes are not enough for the smallest scene");
    constexpr int MOST_DOUBLINGS = 2;
    constexpr float FSR_SHARPNESS_STOPS = 0.2f;     // AMD's own default: 0 is the sharpest, 2 the softest
    FinishedPicture from = scene;
    VkImageBlit blit = {};

    enlarging_.set(0.0f, FSR_SHARPNESS_STOPS, MOST_DOUBLINGS);

    const int doublings = enlarging_.easu_passes(scene.size, now_.size);

    if (doublings > 0 && !enlarging_.has_failed())
        enlarging_.record(scene, false, now_.size, doublings, &from);   // (when it can't: smooth, from the scene)

    commands_.image_barrier(now_.color.handle, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
                            VK_ACCESS_TRANSFER_WRITE_BIT,
                            VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT |
                                VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                            VK_PIPELINE_STAGE_TRANSFER_BIT);
    blit.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    blit.srcSubresource.layerCount = 1;
    blit.dstSubresource = blit.srcSubresource;
    blit.srcOffsets[1] = { (int32_t)from.size.width, (int32_t)from.size.height, 1 };
    blit.dstOffsets[1] = { (int32_t)now_.size.width, (int32_t)now_.size.height, 1 };
    vkCmdBlitImage(commands_.buffer(), from.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, now_.color.handle,
                   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit,
                   same_size(from.size, now_.size) ? VK_FILTER_NEAREST : VK_FILTER_LINEAR);
    commands_.image_barrier(now_.color.handle, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                            VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT,
                            VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT |
                                VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                            VK_PIPELINE_STAGE_TRANSFER_BIT,
                            VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
}

}  // namespace
