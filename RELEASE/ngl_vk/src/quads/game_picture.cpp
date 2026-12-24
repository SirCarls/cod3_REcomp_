#include "game_picture.h"

#include <stdio.h>
#include <string.h>

#include "../ngl_vk_functions.h"
#include "../picture_formats.h"
#include "../shader_code.h"
#include "../vulkan_check.h"

namespace {

int GamePicture::make(VkRenderPass render_pass)
{
    VkPipelineLayoutCreateInfo layout_info = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };

    CHECK(picture_sets_.allocate(&set_));
    layout_info.setLayoutCount = 1;
    layout_info.pSetLayouts = &set_layout_.handle();
    CHECK(vkCreatePipelineLayout(gpu_.device(), &layout_info, nullptr, &layout_));
    return pipelines_.make(shaders::quad_frag, layout_, render_pass, FullscreenPipelines::Blend::none, &pipeline_);
}

void GamePicture::destroy()
{
    free_image();
    vkDestroyPipeline(gpu_.device(), pipeline_, nullptr);
    vkDestroyPipelineLayout(gpu_.device(), layout_, nullptr);
    pipeline_ = VK_NULL_HANDLE;
    layout_ = VK_NULL_HANDLE;
    set_ = VK_NULL_HANDLE;      // (it goes with the pool)
}

void GamePicture::free_image()
{
    gpu_.destroy(&pixels_);
    gpu_.destroy(&image_);
    size_ = {};
}

int GamePicture::resize(uint32_t width, uint32_t height)
{
    gpu_.wait_until_idle();
    free_image();
    if (gpu_.make_image(width, height, 1, PICTURE_FORMAT, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                        &image_) ||
        gpu_.make_host_buffer((VkDeviceSize)width * height * BYTES_PER_PIXEL, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                              &pixels_))
        return -1;
    size_ = { width, height };
    picture_sets_.point(set_, samplers_.plain(), image_.view);
    return 0;
}

int GamePicture::take(const void *pixels, uint32_t width, uint32_t height, uint32_t pitch)
{
    if ((width != size_.width || height != size_.height) && resize(width, height))
        return -1;

    const size_t row_bytes = (size_t)width * BYTES_PER_PIXEL;

    for (uint32_t row = 0; row < height; row++)
        memcpy(static_cast<uint8_t *>(pixels_.mapped) + row * row_bytes,
               static_cast<const uint8_t *>(pixels) + (size_t)row * pitch, row_bytes);
    return 0;
}

void GamePicture::record_upload() const
{
    VkBufferImageCopy whole = {};

    // (its old pixels are given up; the last frame, which read them, is finished)
    commands_.image_barrier(image_.handle, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
                            VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                            VK_PIPELINE_STAGE_TRANSFER_BIT);
    whole.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    whole.imageSubresource.layerCount = 1;
    whole.imageExtent = { size_.width, size_.height, 1 };
    vkCmdCopyBufferToImage(commands_.buffer(), pixels_.handle, image_.handle, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1,
                           &whole);
    commands_.image_barrier(image_.handle, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT,
                            VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                            VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
}

void GamePicture::draw() const
{
    vkCmdBindPipeline(commands_.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_);
    vkCmdBindDescriptorSets(commands_.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, layout_, 0, 1, &set_, 0, nullptr);
    vkCmdDraw(commands_.buffer(), 3, 1, 0, 0);
}

}  // namespace
