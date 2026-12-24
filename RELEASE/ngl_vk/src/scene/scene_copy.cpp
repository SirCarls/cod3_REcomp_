#include "scene_copy.h"

#include "../ngl_vk_functions.h"
#include "../picture_formats.h"

namespace {

bool SceneCopy::fit(VkExtent2D size)
{
    if (image_.view && size.width == size_.width && size.height == size_.height)
        return true;
    destroy();
    if (gpu_.make_image(size.width, size.height, 1, TARGET_FORMAT,
                        VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, &image_)) {
        destroy();
        return false;
    }
    size_ = size;
    return true;
}

void SceneCopy::destroy()
{
    gpu_.destroy(&image_);
    size_ = {};
}

void SceneCopy::record(VkImage picture) const
{
    constexpr VkAccessFlags DRAWN = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    VkImageCopy whole = {};

    whole.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    whole.srcSubresource.layerCount = 1;
    whole.dstSubresource = whole.srcSubresource;
    whole.extent = { size_.width, size_.height, 1 };

    commands_.image_barrier(picture, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                            VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT,
                            VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
    commands_.image_barrier(image_.handle, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                            VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                            VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
    vkCmdCopyImage(commands_.buffer(), picture, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, image_.handle,
                   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &whole);
    commands_.image_barrier(image_.handle, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT,
                            VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                            VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
    commands_.image_barrier(picture, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                            VK_ACCESS_TRANSFER_READ_BIT, DRAWN, VK_PIPELINE_STAGE_TRANSFER_BIT,
                            VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
}

}  // namespace
