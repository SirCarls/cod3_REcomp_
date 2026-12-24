#include "quad_batch.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "../ngl_vk_functions.h"
#include "../shader_code.h"
#include "../vulkan_check.h"

namespace {

int QuadBatch::make(VkRenderPass render_pass)
{
    const VkPushConstantRange screen_size = { VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof screen_size_ };
    VkPipelineLayoutCreateInfo layout_info = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };

    layout_info.setLayoutCount = 1;
    layout_info.pSetLayouts = &set_layout_.handle();
    layout_info.pushConstantRangeCount = 1;
    layout_info.pPushConstantRanges = &screen_size;
    CHECK(vkCreatePipelineLayout(gpu_.device(), &layout_info, nullptr, &layout_));
    if (make_pipelines(render_pass))
        return -1;
    return gpu_.make_host_buffer(MOST_CORNERS * sizeof(ngl_vk_vertex), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, &vertices_);
}

int QuadBatch::make_pipelines(VkRenderPass render_pass)
{
    VkShaderModule vertex = VK_NULL_HANDLE, fragment = VK_NULL_HANDLE;
    VkPipelineShaderStageCreateInfo stages[2] = {
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO },
    };
    const VkVertexInputBindingDescription corner = { 0, sizeof(ngl_vk_vertex), VK_VERTEX_INPUT_RATE_VERTEX };
    const VkVertexInputAttributeDescription corner_parts[4] = {
        { 0, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(ngl_vk_vertex, x) },
        { 1, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(ngl_vk_vertex, u) },
        { 2, 0, VK_FORMAT_B8G8R8A8_UNORM, offsetof(ngl_vk_vertex, color) },
        { 3, 0, VK_FORMAT_R32_SFLOAT, offsetof(ngl_vk_vertex, textured) },
    };
    VkPipelineVertexInputStateCreateInfo vertices = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
    VkPipelineInputAssemblyStateCreateInfo assembly = {
        VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO };
    VkPipelineViewportStateCreateInfo viewport = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO };
    VkPipelineRasterizationStateCreateInfo raster = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
    VkPipelineMultisampleStateCreateInfo multisample = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO };
    VkPipelineColorBlendAttachmentState color = {};
    VkPipelineColorBlendStateCreateInfo blending = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO };
    const VkPipelineDepthStencilStateCreateInfo no_depth = {    // drawn over everything
        VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO };
    const VkDynamicState dynamic_states[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    VkPipelineDynamicStateCreateInfo dynamic = { VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO };
    VkGraphicsPipelineCreateInfo info = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };

    if (gpu_.make_shader(shaders::quad2d_vert.words, shaders::quad2d_vert.bytes, &vertex) ||
        gpu_.make_shader(shaders::quad2d_frag.words, shaders::quad2d_frag.bytes, &fragment)) {
        vkDestroyShaderModule(gpu_.device(), vertex, nullptr);
        return -1;
    }
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vertex;
    stages[0].pName = "main";
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fragment;
    stages[1].pName = "main";
    vertices.vertexBindingDescriptionCount = 1;
    vertices.pVertexBindingDescriptions = &corner;
    vertices.vertexAttributeDescriptionCount = sizeof corner_parts / sizeof corner_parts[0];
    vertices.pVertexAttributeDescriptions = corner_parts;
    assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    viewport.viewportCount = 1;
    viewport.scissorCount = 1;
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.cullMode = VK_CULL_MODE_NONE;
    raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    raster.lineWidth = 1.0f;
    multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    // over what is there, by the source's alpha
    color.blendEnable = VK_TRUE;
    color.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
    color.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    color.colorBlendOp = VK_BLEND_OP_ADD;
    color.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    color.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    color.alphaBlendOp = VK_BLEND_OP_ADD;
    color.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT |
                           VK_COLOR_COMPONENT_A_BIT;
    blending.attachmentCount = 1;
    blending.pAttachments = &color;
    dynamic.dynamicStateCount = 2;
    dynamic.pDynamicStates = dynamic_states;

    info.stageCount = 2;
    info.pStages = stages;
    info.pVertexInputState = &vertices;
    info.pInputAssemblyState = &assembly;
    info.pViewportState = &viewport;
    info.pRasterizationState = &raster;
    info.pMultisampleState = &multisample;
    info.pColorBlendState = &blending;
    info.pDepthStencilState = &no_depth;
    info.pDynamicState = &dynamic;
    info.layout = layout_;
    info.renderPass = render_pass;
    info.subpass = 0;
    const VkResult result = pipeline_cache_.make_pipelines(1, &info, nullptr, &pipeline_);

    if (result == VK_SUCCESS) {
        // the same for those that are added: the source by its alpha onto what is there, whose own alpha is kept
        color.dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
        color.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
        color.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        if (pipeline_cache_.make_pipelines(1, &info, nullptr, &adding_pipeline_) != VK_SUCCESS)
            adding_pipeline_ = VK_NULL_HANDLE;
    }
    vkDestroyShaderModule(gpu_.device(), vertex, nullptr);
    vkDestroyShaderModule(gpu_.device(), fragment, nullptr);
    if (result != VK_SUCCESS) {
        fprintf(stderr, "[ngl_vk] vkCreateGraphicsPipelines (quads) failed (%d)\n", (int)result);
        return -1;
    }
    return 0;
}

void QuadBatch::destroy()
{
    gpu_.destroy(&vertices_);
    vkDestroyPipeline(gpu_.device(), pipeline_, nullptr);
    vkDestroyPipeline(gpu_.device(), adding_pipeline_, nullptr);
    vkDestroyPipelineLayout(gpu_.device(), layout_, nullptr);
    pipeline_ = adding_pipeline_ = VK_NULL_HANDLE;
    layout_ = VK_NULL_HANDLE;
}

void QuadBatch::take(const ngl_vk_vertex *corners, uint32_t count, float screen_width, float screen_height)
{
    corners_ = corners;
    count_ = count;
    next_ = 0;
    screen_size_[0] = screen_width;
    screen_size_[1] = screen_height;
    if (count)
        memcpy(vertices_.mapped, corners, count * sizeof *corners);
}

uint32_t QuadBatch::end_under_effects() const
{
    const uint32_t corners = asked_under_effects_ < count_ ? asked_under_effects_ : count_;

    return corners - corners % 3;
}

void QuadBatch::bind()
{
    const VkDeviceSize from_the_start = 0;

    vkCmdBindPipeline(commands_.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_);
    adding_is_bound_ = false;
    vkCmdPushConstants(commands_.buffer(), layout_, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof screen_size_, screen_size_);
    vkCmdBindVertexBuffers(commands_.buffer(), 0, 1, &vertices_.handle, &from_the_start);
}

// (Both pipelines have the same layout, so what else is bound stays bound.)
void QuadBatch::bind_pipeline(bool adding)
{
    if (!adding_pipeline_ || adding == adding_is_bound_)
        return;
    vkCmdBindPipeline(commands_.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, adding ? adding_pipeline_ : pipeline_);
    adding_is_bound_ = adding;
}

void QuadBatch::draw_next_run(VkDescriptorSet picture, uint32_t stop_before)
{
    const uint32_t first = next_, texture = corners_[first].texture;
    const bool adding = is_added(corners_[first]);

    do
        next_++;
    while (next_ < stop_before && corners_[next_].texture == texture && is_added(corners_[next_]) == adding);
    bind_pipeline(adding);
    vkCmdBindDescriptorSets(commands_.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, layout_, 0, 1, &picture, 0, nullptr);
    vkCmdDraw(commands_.buffer(), next_ - first, 1, first, 0);
}

}  // namespace
