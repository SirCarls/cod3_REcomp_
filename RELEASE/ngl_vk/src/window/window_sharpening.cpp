#include "window_sharpening.h"

#include <stdio.h>

#include "../ngl_vk_functions.h"
#include "../picture_formats.h"
#include "../shader_code.h"
#include "../vulkan_check.h"

namespace {

// ----- The settings

void WindowSharpening::set(float cas_sharpness, float fsr_reduction, int most_easu_passes)
{
    // (written so that a NaN is 0)
    cas_sharpness_ = !(cas_sharpness > 0.0f) ? 0.0f : cas_sharpness > 1.0f ? 1.0f : cas_sharpness;
    fsr_reduction_ = !(fsr_reduction > 0.0f) ? 0.0f : fsr_reduction > 2.0f ? 2.0f : fsr_reduction;
    // (8 is 256 times the size: 64 to 16384)
    most_easu_passes_ = most_easu_passes < 1 ? 1 : most_easu_passes > 8 ? 8 : most_easu_passes;
}

int WindowSharpening::easu_passes(VkExtent2D from, VkExtent2D to) const
{
    int passes = 0;

    while (passes < most_easu_passes_ &&
           ((from.width << passes) < to.width || (from.height << passes) < to.height))
        passes++;
    return passes;
}

// ----- What it draws with

int WindowSharpening::make_pipelines_and_sets()
{
    const VkPushConstantRange constants = { VK_SHADER_STAGE_FRAGMENT_BIT, 0, 4 * sizeof(float) };
    VkPipelineLayoutCreateInfo layout_info = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
    const FullscreenPipelines::Blend none = FullscreenPipelines::Blend::none;
    VkDescriptorSet sets[SETS];

    // (what an image held is dropped: every pixel of it that is read is drawn first)
    CHECK(gpu_.make_color_pass(TARGET_FORMAT, VK_ATTACHMENT_LOAD_OP_DONT_CARE, &render_pass_));
    layout_info.setLayoutCount = 1;
    layout_info.pSetLayouts = &picture_set_layout_.handle();
    layout_info.pushConstantRangeCount = 1;
    layout_info.pPushConstantRanges = &constants;
    CHECK(vkCreatePipelineLayout(gpu_.device(), &layout_info, nullptr, &layout_));
    if (pipelines_.make(shaders::window_cas_frag, layout_, render_pass_, none, &cas_) ||
        pipelines_.make(shaders::window_easu_frag, layout_, render_pass_, none, &easu_) ||
        pipelines_.make(shaders::window_rcas_frag, layout_, render_pass_, none, &rcas_))
        return -1;
    CHECK(picture_sets_.allocate_all(sets));
    as_drawn_.set = sets[0];
    steps_[0].set = sets[1];
    steps_[1].set = sets[2];
    through_color_table_.set = sets[3];
    return 0;
}

int WindowSharpening::make_images(VkExtent2D size)
{
    free_images();
    for (Step &step : steps_) {
        if (gpu_.make_image(size.width, size.height, 1, TARGET_FORMAT,
                            VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
                                VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                            &step.image))
            return -1;
        CHECK(gpu_.make_framebuffer(render_pass_, step.image.view, size, &step.framebuffer));
        picture_sets_.point(step.set, samplers_.plain(), step.image.view);
    }
    size_ = size;
    return 0;
}

void WindowSharpening::free_images()
{
    for (Step &step : steps_) {
        vkDestroyFramebuffer(gpu_.device(), step.framebuffer, nullptr);
        step.framebuffer = VK_NULL_HANDLE;
        gpu_.destroy(&step.image);
    }
    size_ = {};
}

void WindowSharpening::forget_pictures()
{
    as_drawn_.view = VK_NULL_HANDLE;
    through_color_table_.view = VK_NULL_HANDLE;
}

void WindowSharpening::destroy()
{
    free_images();
    vkDestroyPipeline(gpu_.device(), cas_, nullptr);
    vkDestroyPipeline(gpu_.device(), easu_, nullptr);
    vkDestroyPipeline(gpu_.device(), rcas_, nullptr);
    vkDestroyPipelineLayout(gpu_.device(), layout_, nullptr);
    vkDestroyRenderPass(gpu_.device(), render_pass_, nullptr);
    cas_ = easu_ = rcas_ = VK_NULL_HANDLE;
    layout_ = VK_NULL_HANDLE;
    render_pass_ = VK_NULL_HANDLE;
    as_drawn_ = through_color_table_ = Source();
    steps_[0].set = steps_[1].set = VK_NULL_HANDLE;
    failed_ = false;
}

// ----- A frame

// One pass: the pipeline reads a set's picture and draws the corner from (0, 0) to size of an image, which is left in
// COLOR_ATTACHMENT_OPTIMAL. What the image held is dropped, after the reads of an earlier pass of this frame.
void WindowSharpening::draw(const Step &into, VkPipeline pipeline, VkDescriptorSet from, VkExtent2D size,
                            const float constants[4]) const
{
    const VkCommandBuffer commands = commands_.buffer();
    const VkViewport viewport = { 0.0f, 0.0f, (float)size.width, (float)size.height, 0.0f, 1.0f };
    const VkRect2D area = { { 0, 0 }, size };
    VkRenderPassBeginInfo pass = { VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO };

    commands_.image_barrier(into.image.handle, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                            0, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                            VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
                            VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
    pass.renderPass = render_pass_;
    pass.framebuffer = into.framebuffer;
    pass.renderArea = area;
    vkCmdBeginRenderPass(commands, &pass, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdSetViewport(commands, 0, 1, &viewport);
    vkCmdSetScissor(commands, 0, 1, &area);
    vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, layout_, 0, 1, &from, 0, nullptr);
    vkCmdPushConstants(commands, layout_, VK_SHADER_STAGE_FRAGMENT_BIT, 0, 4 * sizeof(float), constants);
    vkCmdDraw(commands, 3, 1, 0, 0);
    vkCmdEndRenderPass(commands);
}

bool WindowSharpening::record(const FinishedPicture &picture, bool through_color_table, VkExtent2D size,
                              int easu_passes, FinishedPicture *sharpened)
{
    Source &source = through_color_table ? through_color_table_ : as_drawn_;

    if ((!as_drawn_.set && make_pipelines_and_sets()) ||        // (the sets are the last of what that makes)
        (!same_size(size, size_) && make_images(size))) {
        failed_ = true;
        free_images();
        fprintf(stderr, "[ngl_vk] the window's CAS / FSR 1 can't be made: the window shows the picture smooth\n");
        return false;
    }
    if (source.view != picture.view) {
        picture_sets_.point(source.set, samplers_.plain(), picture.view);
        source.view = picture.view;
    }
    commands_.image_barrier(picture.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                            VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT,
                            VK_ACCESS_SHADER_READ_BIT,
                            VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
                            VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);

    Step *into = &steps_[0];

    if (easu_passes > 0) {
        VkDescriptorSet from = source.set;
        VkExtent2D from_size = picture.size;

        for (int pass = 1; pass <= easu_passes; pass++) {
            const bool is_last = pass == easu_passes;
            const VkExtent2D to_size = {
                is_last || from_size.width * 2 > size.width ? size.width : from_size.width * 2,
                is_last || from_size.height * 2 > size.height ? size.height : from_size.height * 2,
            };
            const float sizes[4] = { (float)from_size.width, (float)from_size.height, (float)to_size.width,
                                     (float)to_size.height };

            draw(*into, easu_, from, to_size, sizes);
            commands_.image_barrier(into->image.handle, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                                    VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
            from = into->set;
            from_size = to_size;
            into = into == &steps_[0] ? &steps_[1] : &steps_[0];
        }
        // (the shader's sharpness is 2 to the minus fsr_reduction_)
        const float rcas[4] = { (float)size.width, (float)size.height, fsr_reduction_, 0.0f };

        draw(*into, rcas_, from, size, rcas);
    } else {
        // (its 3 x 3 pixels are read one shown pixel apart; the last is -1 / mix(8, 5, sharpness))
        const float cas[4] = { 1.0f / (float)size.width, 1.0f / (float)size.height,
                               -1.0f / (8.0f + (5.0f - 8.0f) * cas_sharpness_), 0.0f };

        draw(*into, cas_, source.set, size, cas);
    }
    commands_.image_barrier(into->image.handle, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                            VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                            VK_ACCESS_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                            VK_PIPELINE_STAGE_TRANSFER_BIT);
    commands_.image_barrier(picture.image, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                            VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, 0, 0, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                            VK_PIPELINE_STAGE_TRANSFER_BIT);
    *sharpened = { into->image.handle, into->image.view, size_ };
    return true;
}

}  // namespace
