#include "cut_outs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../ngl_vk_functions.h"
#include "../shader_code.h"
#include "../textures/samplers.h"

namespace {

// 128 bytes, the push constants that every Vulkan device has room for.
struct CutOuts::ShapeNumbers {
    float world[16];
    float view_projection[16];
};

// ----- The game's shapes

void CutOuts::take(const ngl_vk_mesh_draw *shapes, uint32_t count)
{
    shape_count_ = 0;
    if (!shapes || !count || !gpu_.device())
        return;
    if (count > shape_room_) {
        void *const more = realloc(shapes_, (size_t)count * sizeof *shapes_);

        if (!more) {
            fprintf(stderr, "[ngl_vk] no room for this frame's cut-outs (%u shapes)\n", count);
            return;
        }
        shapes_ = static_cast<ngl_vk_mesh_draw *>(more);
        shape_room_ = count;
    }
    memcpy(shapes_, shapes, (size_t)count * sizeof *shapes);
    shape_count_ = count;
}

// ----- The marks

uint32_t CutOuts::record(const Scene &scene)
{
    if (!shape_count_ || failed_)
        return 0;
    if (!get_ready(scene.size)) {
        failed_ = true;
        fprintf(stderr, "[ngl_vk] the cut-outs can't be drawn: what they need could not be made\n");
        return 0;
    }
    sets_.point(depth_set_, depth_sampler_, scene.depth);

    const VkClearValue unmarked = {};
    VkRenderPassBeginInfo pass = { VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO };

    pass.renderPass = pass_;
    pass.framebuffer = framebuffer_;
    pass.renderArea.extent = size_;
    pass.clearValueCount = 1;
    pass.pClearValues = &unmarked;
    commands_.image_barrier(marks_.handle, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                            VK_ACCESS_SHADER_READ_BIT,
                            VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                            VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
    vkCmdBeginRenderPass(commands_.buffer(), &pass, VK_SUBPASS_CONTENTS_INLINE);
    const uint32_t drawn = draw_shapes(scene);

    vkCmdEndRenderPass(commands_.buffer());
    commands_.image_barrier(marks_.handle, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                            VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                            VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
    return drawn;
}

uint32_t CutOuts::draw_shapes(const Scene &scene) const
{
    uint32_t drawn = 0;

    vkCmdBindPipeline(commands_.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_);
    vkCmdSetViewport(commands_.buffer(), 0, 1, &scene.viewport);
    vkCmdBindDescriptorSets(commands_.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_layout_, 0, 1, &depth_set_, 0,
                            nullptr);
    geometry_.bind();
    for (uint32_t i = 0; i < shape_count_; i++) {
        const ngl_vk_mesh_draw &shape = shapes_[i];
        const VkRect2D view = view_of(shape, scene.size);
        ShapeNumbers numbers;

        if (!meshes_.has(shape.mesh) || !view.extent.width || !view.extent.height)
            continue;
        memcpy(numbers.world, shape.world, sizeof numbers.world);
        memcpy(numbers.view_projection, shape.view_projection, sizeof numbers.view_projection);
        vkCmdSetScissor(commands_.buffer(), 0, 1, &view);
        vkCmdPushConstants(commands_.buffer(), pipeline_layout_, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof numbers,
                           &numbers);
        meshes_.draw(shape, 0);
        drawn++;
    }
    return drawn;
}

// The part of the picture that the shape's scissor leaves it (ngl_vk_mesh_draw: no width or height is all of it).
VkRect2D CutOuts::view_of(const ngl_vk_mesh_draw &shape, VkExtent2D size)
{
    const auto within = [](int64_t edge, uint32_t most) {
        return edge < 0 ? (int64_t)0 : edge > (int64_t)most ? (int64_t)most : edge;
    };
    VkRect2D view = { { 0, 0 }, size };

    if (!shape.scissor_width || !shape.scissor_height)
        return view;
    const int64_t left = within(shape.scissor_x, size.width);
    const int64_t top = within(shape.scissor_y, size.height);
    const int64_t right = within((int64_t)shape.scissor_x + shape.scissor_width, size.width);
    const int64_t bottom = within((int64_t)shape.scissor_y + shape.scissor_height, size.height);

    view.offset = { (int32_t)left, (int32_t)top };
    view.extent = { (uint32_t)(right - left), (uint32_t)(bottom - top) };
    return view;
}

// ----- What they are drawn with

bool CutOuts::get_ready(VkExtent2D size)
{
    if (!pipeline_layout_ && !make_what_stays())
        return false;
    if (pipeline_ && made_for_reversed_depth_ != depth_direction_.is_reversed()) {
        vkDestroyPipeline(gpu_.device(), pipeline_, nullptr);
        pipeline_ = VK_NULL_HANDLE;
    }
    return (pipeline_ || make_pipeline()) && fit(size);
}

bool CutOuts::make_what_stays()
{
    const VkPushConstantRange numbers = { VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(ShapeNumbers) };
    VkPipelineLayoutCreateInfo info = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
    SamplerKind unmixed;        // two depths mixed are the depth of neither surface

    unmixed.texels = VK_FILTER_NEAREST;
    unmixed.levels = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    info.setLayoutCount = 1;
    info.pSetLayouts = &picture_set_layout_.handle();
    info.pushConstantRangeCount = 1;
    info.pPushConstantRanges = &numbers;
    return make_sampler(gpu_, unmixed, &depth_sampler_) == VK_SUCCESS && sets_.make(1) == VK_SUCCESS &&
           sets_.allocate(&depth_set_) == VK_SUCCESS &&
           gpu_.make_color_pass(MARKS_FORMAT, VK_ATTACHMENT_LOAD_OP_CLEAR, &pass_) == VK_SUCCESS &&
           vkCreatePipelineLayout(gpu_.device(), &info, nullptr, &pipeline_layout_) == VK_SUCCESS;
}

// The marks' picture for a scene of this size. The last frame is finished while a frame is recorded, so none uses it.
bool CutOuts::fit(VkExtent2D size)
{
    if (framebuffer_ && size.width == size_.width && size.height == size_.height)
        return true;
    drop_marks();
    if (gpu_.make_image(size.width, size.height, 1, MARKS_FORMAT,
                        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, &marks_) ||
        gpu_.make_framebuffer(pass_, marks_.view, size, &framebuffer_) != VK_SUCCESS)
        return false;
    size_ = size;
    return true;
}

void CutOuts::drop_marks()
{
    vkDestroyFramebuffer(gpu_.device(), framebuffer_, nullptr);
    framebuffer_ = VK_NULL_HANDLE;
    gpu_.destroy(&marks_);
    size_ = {};
}

bool CutOuts::make_pipeline()
{
    const VkVertexInputBindingDescription corner = { 0, NGL_VK_CORNER_FLOATS * sizeof(float),
                                                     VK_VERTEX_INPUT_RATE_VERTEX };
    const VkVertexInputAttributeDescription position = { 0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0 };
    const VkDynamicState dynamic_states[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    VkPipelineShaderStageCreateInfo stages[2] = {
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO },
    };
    VkPipelineVertexInputStateCreateInfo corners = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
    VkPipelineInputAssemblyStateCreateInfo assembly = {
        VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO };
    VkPipelineViewportStateCreateInfo viewport = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO };
    VkPipelineRasterizationStateCreateInfo raster = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
    VkPipelineMultisampleStateCreateInfo multisample = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO };
    VkPipelineColorBlendAttachmentState turn_over = {};
    VkPipelineColorBlendStateCreateInfo blending = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO };
    VkPipelineDynamicStateCreateInfo dynamic = { VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO };
    VkGraphicsPipelineCreateInfo info = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };
    VkShaderModule vertex = VK_NULL_HANDLE, fragment = VK_NULL_HANDLE;
    VkResult result = VK_ERROR_INITIALIZATION_FAILED;

    corners.vertexBindingDescriptionCount = 1;
    corners.pVertexBindingDescriptions = &corner;
    corners.vertexAttributeDescriptionCount = 1;
    corners.pVertexAttributeDescriptions = &position;
    assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    viewport.viewportCount = 1;
    viewport.scissorCount = 1;
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.cullMode = VK_CULL_MODE_NONE;        // near and far faces both count
    raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    raster.lineWidth = 1.0f;
    multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    // The shader's 1 x (1 - the mark) + the mark x 0: the mark turned over, exactly 0 or 1 for any number of faces.
    turn_over.blendEnable = VK_TRUE;
    turn_over.srcColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR;
    turn_over.dstColorBlendFactor = VK_BLEND_FACTOR_ZERO;
    turn_over.colorBlendOp = VK_BLEND_OP_ADD;
    turn_over.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    turn_over.dstAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
    turn_over.alphaBlendOp = VK_BLEND_OP_ADD;
    turn_over.colorWriteMask = VK_COLOR_COMPONENT_R_BIT;
    blending.attachmentCount = 1;
    blending.pAttachments = &turn_over;
    dynamic.dynamicStateCount = 2;
    dynamic.pDynamicStates = dynamic_states;

    if (!gpu_.make_shader(shaders::cut_out_vert.words, shaders::cut_out_vert.bytes, &vertex) &&
        !gpu_.make_shader(shaders::cut_out_frag.words, shaders::cut_out_frag.bytes, &fragment)) {
        stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
        stages[0].module = vertex;
        stages[0].pName = "main";
        stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
        stages[1].module = fragment;
        stages[1].pName = "main";
        stages[1].pSpecializationInfo = depth_direction_.shader_constants();
        info.stageCount = 2;
        info.pStages = stages;
        info.pVertexInputState = &corners;
        info.pInputAssemblyState = &assembly;
        info.pViewportState = &viewport;
        info.pRasterizationState = &raster;
        info.pMultisampleState = &multisample;
        info.pColorBlendState = &blending;
        info.pDynamicState = &dynamic;
        info.layout = pipeline_layout_;
        info.renderPass = pass_;
        result = pipeline_cache_.make_pipelines(1, &info, nullptr, &pipeline_);
        if (result != VK_SUCCESS) {
            pipeline_ = VK_NULL_HANDLE;
            fprintf(stderr, "[ngl_vk] vkCreateGraphicsPipelines (cut-outs) failed (%d)\n", (int)result);
        }
    }
    vkDestroyShaderModule(gpu_.device(), vertex, nullptr);
    vkDestroyShaderModule(gpu_.device(), fragment, nullptr);
    made_for_reversed_depth_ = depth_direction_.is_reversed();
    return result == VK_SUCCESS;
}

void CutOuts::destroy()
{
    drop_marks();
    vkDestroyPipeline(gpu_.device(), pipeline_, nullptr);
    vkDestroyPipelineLayout(gpu_.device(), pipeline_layout_, nullptr);
    vkDestroyRenderPass(gpu_.device(), pass_, nullptr);
    vkDestroySampler(gpu_.device(), depth_sampler_, nullptr);
    sets_.destroy();                            // its set goes with it
    pipeline_ = VK_NULL_HANDLE;
    pipeline_layout_ = VK_NULL_HANDLE;
    pass_ = VK_NULL_HANDLE;
    depth_sampler_ = VK_NULL_HANDLE;
    depth_set_ = VK_NULL_HANDLE;
    free(shapes_);
    shapes_ = nullptr;
    shape_count_ = shape_room_ = 0;
    failed_ = false;
}

}  // namespace
