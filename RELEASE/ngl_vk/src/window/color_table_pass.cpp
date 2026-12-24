#include "color_table_pass.h"

#include <string.h>

#include "../ngl_vk_functions.h"
#include "../shader_code.h"
#include "../vulkan_check.h"

namespace {

int ColorTablePass::make_table_and_sets(VkImageView picture)
{
    const VkDescriptorSetLayout layouts[SETS] = { picture_set_layout_.handle(), picture_set_layout_.handle() };
    VkDescriptorSet sets[SETS];
    VkPipelineLayoutCreateInfo layout_info = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };

    if (gpu_.make_image(ENTRIES, 1, 1, VK_FORMAT_R8G8B8A8_UNORM,
                        VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, &table_) ||
        gpu_.make_host_buffer(sizeof words_, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, &upload_))
        return -1;
    CHECK(picture_sets_.allocate_all(sets));
    picture_set_ = sets[0];
    table_set_ = sets[1];
    picture_sets_.point(picture_set_, samplers_.plain(), picture);
    picture_sets_.point(table_set_, samplers_.plain(), table_.view);
    layout_info.setLayoutCount = SETS;
    layout_info.pSetLayouts = layouts;
    CHECK(vkCreatePipelineLayout(gpu_.device(), &layout_info, nullptr, &layout_));
    return 0;
}

// The images are put in their attachment layout before the pass and taken out of it after, by record()'s barriers.
int ColorTablePass::make_render_pass(VkFormat format)
{
    vkDestroyPipeline(gpu_.device(), pipeline_, nullptr);
    vkDestroyRenderPass(gpu_.device(), render_pass_, nullptr);
    pipeline_ = VK_NULL_HANDLE;
    render_pass_ = VK_NULL_HANDLE;
    // [rexglue-native thread2] 2026-12-01 winfit: cleared (to the black record() gives), no longer DONT_CARE:
    // ngl_vk_output now draws only the fit's place, and the bars around it must be black every time, never what the
    // image held. The window's color table draws every pixel and gives black too. A clear at the pass's start costs
    // next to nothing on most GPUs (a fast clear, or free on tiled ones), less than clearing only the bars with
    // vkCmdClearAttachments, which ngl_vk's loader table doesn't have.
    CHECK(gpu_.make_color_pass(format, VK_ATTACHMENT_LOAD_OP_CLEAR, &render_pass_));
    format_ = format;
    if (pipelines_.make(shaders::output_frag, layout_, render_pass_, FullscreenPipelines::Blend::none, &pipeline_)) {
        vkDestroyRenderPass(gpu_.device(), render_pass_, nullptr);
        render_pass_ = VK_NULL_HANDLE;
        return -1;
    }
    return 0;
}

int ColorTablePass::make(VkImageView picture, VkFormat format)
{
    if (!layout_ && make_table_and_sets(picture))       // (the layout is the last of what that makes)
        return -1;
    return is_made_for(format) ? 0 : make_render_pass(format);
}

void ColorTablePass::upload(VkCommandBuffer commands, const uint32_t table[ENTRIES])
{
    VkBufferImageCopy copy = {};

    memcpy(words_, table, sizeof words_);
    memcpy(upload_.mapped, table, sizeof words_);
    FrameCommands::image_barrier(commands, table_.handle,
                                 is_filled_ ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED,
                                 VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT,
                                 VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
    copy.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    copy.imageSubresource.layerCount = 1;
    copy.imageExtent.width = ENTRIES;
    copy.imageExtent.height = 1;
    copy.imageExtent.depth = 1;
    vkCmdCopyBufferToImage(commands, upload_.handle, table_.handle, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
    FrameCommands::image_barrier(commands, table_.handle, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                 VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT,
                                 VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                 VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
    is_filled_ = true;
}

void ColorTablePass::record(VkCommandBuffer commands, const FinishedPicture &picture, const uint32_t table[ENTRIES],
                            const Canvas &canvas, const VkRect2D &place)
{
    VkRenderPassBeginInfo pass = { VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO };
    // [rexglue-native thread2] 2026-12-01 winfit: the viewport and the scissor are the picture's place, so the
    // full-screen triangle's picture_uv runs from 0 to 1 across it alone
    const VkViewport viewport = { (float)place.offset.x, (float)place.offset.y, (float)place.extent.width,
                                  (float)place.extent.height, 0.0f, 1.0f };
    const VkClearValue black = { { { 0.0f, 0.0f, 0.0f, 1.0f } } };
    const VkDescriptorSet sets[SETS] = { picture_set_, table_set_ };

    if (!is_filled_ || memcmp(words_, table, sizeof words_))    // (a game changes its gamma ramp rarely)
        upload(commands, table);
    // the picture as the draw left it (drawn, perhaps copied out), to be sampled; the canvas once its last users are
    // done with it
    FrameCommands::image_barrier(commands, picture.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                 VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                                 VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT,
                                 VK_ACCESS_SHADER_READ_BIT,
                                 VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
                                 VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
    FrameCommands::image_barrier(commands, canvas.image, VK_IMAGE_LAYOUT_UNDEFINED,
                                 VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, 0, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                                 canvas.last_used_in, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
    pass.renderPass = render_pass_;
    pass.framebuffer = canvas.framebuffer;
    pass.renderArea.extent = canvas.size;           // all of it cleared to black, bars included
    pass.clearValueCount = 1;
    pass.pClearValues = &black;
    vkCmdBeginRenderPass(commands, &pass, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdSetViewport(commands, 0, 1, &viewport);
    vkCmdSetScissor(commands, 0, 1, &place);
    vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_);
    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, layout_, 0, SETS, sets, 0, nullptr);
    vkCmdDraw(commands, 3, 1, 0, 0);
    vkCmdEndRenderPass(commands);
    // the canvas to where it is used next; the picture back to where it was
    FrameCommands::image_barrier(commands, canvas.image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                                 canvas.layout_after, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, canvas.next_use,
                                 VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, canvas.next_used_in);
    FrameCommands::image_barrier(commands, picture.image, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                                 VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, 0, 0, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                                 VK_PIPELINE_STAGE_TRANSFER_BIT);
}

void ColorTablePass::point_at(VkImageView picture) const
{
    picture_sets_.point(picture_set_, samplers_.plain(), picture);
}

void ColorTablePass::destroy()
{
    vkDestroyPipeline(gpu_.device(), pipeline_, nullptr);
    vkDestroyPipelineLayout(gpu_.device(), layout_, nullptr);
    vkDestroyRenderPass(gpu_.device(), render_pass_, nullptr);
    gpu_.destroy(&upload_);
    gpu_.destroy(&table_);
    pipeline_ = VK_NULL_HANDLE;
    layout_ = VK_NULL_HANDLE;
    render_pass_ = VK_NULL_HANDLE;
    is_filled_ = false;
    picture_set_ = table_set_ = VK_NULL_HANDLE;
}

}  // namespace
