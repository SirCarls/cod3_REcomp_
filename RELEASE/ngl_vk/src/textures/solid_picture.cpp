#include "solid_picture.h"

#include "../ngl_vk_functions.h"
#include "../picture_formats.h"
#include "texture.h"

namespace {

bool SolidPicture::make(Shape shape, const VkClearColorValue &color, VkPipelineStageFlags read_in)
{
    const VkImageUsageFlags usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    const uint32_t faces = shape == Shape::cube ? CUBE_FACES : 1;
    const VkImageSubresourceRange all = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, faces };

    if (shape == Shape::cube ? gpu_.make_cube(1, 1, PICTURE_FORMAT, usage, &image_)
                             : gpu_.make_image(1, 1, 1, PICTURE_FORMAT, usage, &image_))
        return false;
    if (commands_.begin() != VK_SUCCESS)
        return false;
    commands_.layers_barrier(image_.handle, 1, faces, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                             0, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                             VK_PIPELINE_STAGE_TRANSFER_BIT);
    vkCmdClearColorImage(commands_.buffer(), image_.handle, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &color, 1, &all);
    commands_.layers_barrier(image_.handle, 1, faces, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                             VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT,
                             VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, read_in);
    return commands_.submit_and_wait() == VK_SUCCESS;
}

}  // namespace
