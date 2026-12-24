#include "sea_water.h"

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../ngl_vk_functions.h"
#include "../shader_code.h"

namespace {

// The shaders' SeaWaterDraw (shaders/sea_water_draw.glsl): the same fields in the same order. All are vectors of four,
// so the two languages lay them out alike.
struct SeaWater::DrawNumbers {
    float view_projection[16];
    float world[16];
    float view_part[4];
    float picture_lookup[4];
    float view_edges[4];
    float depth_to_distance[4];
    float tile[4];
    float shore[4];
    float bump[4];
    float foam[4];
    float mirror[4];
    float ripple[4];
    float ripple_drift[4];
    float sky_color[4];
    float sun_direction[4];
    float sun_color[4];
    float fog_color[4];
    float fog[4];
};

struct SeaWater::CornerLayout {
    uint32_t bytes;
    const VkVertexInputAttributeDescription *parts;
    uint32_t part_count;
};

// ----- The game's water

void SeaWater::take(const ngl_vk_sea_water_frame *frame)
{
    if (draw_count_ && !was_drawn_)
        counts_.left_out += draw_count_;
    draw_count_ = 0;
    was_drawn_ = true;
    if (!frame || !frame->draw_count || !gpu_.device())
        return;
    last_frame_.finish();       // it may still read the corners
    if (!keep(*frame)) {
        fprintf(stderr, "[ngl_vk] no room for this frame's water (%u draws)\n", frame->draw_count);
        counts_.left_out += frame->draw_count;
        return;
    }
    was_drawn_ = false;
}

// Copies the frame's arrays, less the draws that point outside them. false: there is no room for them.
bool SeaWater::keep(const ngl_vk_sea_water_frame &frame)
{
    const size_t corner_bytes = (size_t)frame.tile_corner_count * sizeof *frame.tile_corners;
    const size_t index_bytes = (size_t)frame.tile_index_count * sizeof *frame.tile_indices;

    if (frame.draw_count > draw_room_) {
        void *const more = realloc(draws_, (size_t)frame.draw_count * sizeof *draws_);

        if (!more)
            return false;
        draws_ = static_cast<ngl_vk_sea_water_draw *>(more);
        draw_room_ = frame.draw_count;
    }
    if (!tile_corners_.make_room(corner_bytes) || !tile_indices_.make_room(index_bytes))
        return false;
    if (corner_bytes)
        memcpy(tile_corners_.bytes(), frame.tile_corners, corner_bytes);
    if (index_bytes)
        memcpy(tile_indices_.bytes(), frame.tile_indices, index_bytes);
    for (uint32_t i = 0; i < frame.draw_count; i++) {
        if (fits(frame.draws[i], frame))
            draws_[draw_count_++] = frame.draws[i];
        else
            counts_.left_out++;
    }
    return true;
}

bool SeaWater::fits(const ngl_vk_sea_water_draw &draw, const ngl_vk_sea_water_frame &frame)
{
    if (draw.kind == NGL_VK_SEA_SHEET)
        return draw.mesh != 0;
    return draw.kind == NGL_VK_SEA_TILE && draw.first_corner < frame.tile_corner_count && draw.index_count &&
           (uint64_t)draw.first_index + draw.index_count <= frame.tile_index_count;
}

ngl_vk_sea_water_counts SeaWater::take_counts()
{
    const ngl_vk_sea_water_counts counts = counts_;

    counts_ = {};
    return counts;
}

// ----- Drawing it

void SeaWater::record_scene_copy(const Picture &picture)
{
    is_ready_ = false;
    if (!draw_count_ || failed_)
        return;                 // (water that isn't drawn is counted at the next take())
    if (!get_ready(picture)) {
        failed_ = true;
        fprintf(stderr, "[ngl_vk] the water can't be drawn: what it needs could not be made\n");
        return;
    }
    picture_ = picture;

    const bool has_cut_outs = record_cut_outs(picture);

    point_scene_set(picture, has_cut_outs);
    for (uint32_t i = 0; i < draw_count_; i++)
        static_cast<DrawNumbers *>(numbers_.bytes())[i] = numbers_of(draws_[i], picture, has_cut_outs);
    scene_copy_.record(picture.image);
    is_ready_ = true;
}

// The marks where the sea may not be drawn, when some of it asks for them. false: there are none.
bool SeaWater::record_cut_outs(const Picture &picture)
{
    bool is_asked = false;

    for (uint32_t i = 0; i < draw_count_; i++)
        is_asked = is_asked || draws_[i].spares_cut_outs;
    if (!is_asked)
        return false;

    const uint32_t drawn = cut_outs_.record({ picture.depth, picture.size, picture.viewport });

    counts_.cut_outs += drawn;
    return drawn != 0;
}

void SeaWater::draw()
{
    if (!is_ready_)
        return;
    is_ready_ = false;
    was_drawn_ = true;

    uint32_t bound = KINDS;

    for (uint32_t i = 0; i < draw_count_; i++) {
        const Kind kind = draws_[i].kind == NGL_VK_SEA_TILE ? TILE : SHEET;

        if (kind != bound) {
            vkCmdBindPipeline(commands_.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, pipelines_[kind]);
            bind_corners(kind);
            bound = kind;
        }
        if (!draw_one(i))
            counts_.left_out++;
        else if (kind == TILE)
            counts_.tiles++;
        else
            counts_.sheets++;
    }
}

void SeaWater::bind_corners(Kind kind) const
{
    const VkDeviceSize from_the_start = 0;

    if (kind == SHEET) {
        geometry_.bind();
        return;
    }
    vkCmdBindVertexBuffers(commands_.buffer(), 0, 1, &tile_corners_.handle(), &from_the_start);
    vkCmdBindIndexBuffer(commands_.buffer(), tile_indices_.handle(), 0, VK_INDEX_TYPE_UINT16);
}

// Its number tells the shaders which DrawNumbers are its own. false: its mesh or a texture isn't there.
bool SeaWater::draw_one(uint32_t number)
{
    const ngl_vk_sea_water_draw &draw = draws_[number];
    const VkDescriptorSet sets[3] = {
        scene_set_,
        draw_sampling_.set_for(draw.ripple_map, NGL_VK_SAMPLING_TOLD, NGL_VK_ADDRESS_WRAP, false, VK_NULL_HANDLE),
        draw_sampling_.set_for(draw.foam_map, NGL_VK_SAMPLING_TOLD, NGL_VK_ADDRESS_WRAP, false, VK_NULL_HANDLE),
    };
    const VkRect2D view = view_of(draw, picture_);

    if (!sets[1] || !sets[2] || (draw.kind == NGL_VK_SEA_SHEET && !meshes_.has(draw.mesh)))
        return false;
    vkCmdSetScissor(commands_.buffer(), 0, 1, &view);
    vkCmdBindDescriptorSets(commands_.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_layout_, 0, 3, sets, 0,
                            nullptr);
    if (draw.kind == NGL_VK_SEA_TILE) {
        vkCmdDrawIndexed(commands_.buffer(), draw.index_count, 1, draw.first_index, (int32_t)draw.first_corner,
                         number);
    } else {
        ngl_vk_mesh_draw sheet = {};

        sheet.mesh = draw.mesh;
        meshes_.draw(sheet, number);
    }
    return true;
}

// The view's part of the picture, in whole pixels.
VkRect2D SeaWater::view_of(const ngl_vk_sea_water_draw &draw, const Picture &picture)
{
    const VkViewport &screen = picture.viewport;
    const float left = fmaxf(floorf(screen.x + draw.view_left * screen.width + 0.5f), 0.0f);
    const float top = fmaxf(floorf(screen.y + draw.view_top * screen.height + 0.5f), 0.0f);
    const float right = fminf(floorf(screen.x + (draw.view_left + draw.view_width) * screen.width + 0.5f),
                              (float)picture.size.width);
    const float bottom = fminf(floorf(screen.y + (draw.view_top + draw.view_height) * screen.height + 0.5f),
                               (float)picture.size.height);
    VkRect2D view = {};

    view.offset = { (int32_t)left, (int32_t)top };
    view.extent = { (uint32_t)fmaxf(right - left, 0.0f), (uint32_t)fmaxf(bottom - top, 0.0f) };
    return view;
}

SeaWater::DrawNumbers SeaWater::numbers_of(const ngl_vk_sea_water_draw &draw, const Picture &picture,
                                           bool has_cut_outs)
{
    const VkViewport &screen = picture.viewport;
    const float width = (float)picture.size.width, height = (float)picture.size.height;
    const float middle_x = draw.view_left + draw.view_width * 0.5f;
    const float middle_y = draw.view_top + draw.view_height * 0.5f;
    const VkRect2D view = view_of(draw, picture);
    const float *const projection = draw.view_projection;
    DrawNumbers numbers = {};

    memcpy(numbers.view_projection, projection, sizeof numbers.view_projection);
    memcpy(numbers.world, draw.world, sizeof numbers.world);

    // the view's clip space, y up, is a part of the picture's, and that a part of its texture, y down
    numbers.view_part[0] = draw.view_width;
    numbers.view_part[1] = draw.view_height;
    numbers.view_part[2] = 2.0f * middle_x - 1.0f;
    numbers.view_part[3] = 1.0f - 2.0f * middle_y;
    numbers.picture_lookup[0] = 0.5f * draw.view_width * screen.width / width;
    numbers.picture_lookup[1] = -0.5f * draw.view_height * screen.height / height;
    numbers.picture_lookup[2] = (screen.x + middle_x * screen.width) / width;
    numbers.picture_lookup[3] = (screen.y + middle_y * screen.height) / height;

    // half a texel inside the view's edges, so that filtering never brings in a neighboring view
    numbers.view_edges[0] = ((float)view.offset.x + 0.5f) / width;
    numbers.view_edges[1] = ((float)view.offset.y + 0.5f) / height;
    numbers.view_edges[2] = ((float)view.offset.x + (float)view.extent.width - 0.5f) / width;
    numbers.view_edges[3] = ((float)view.offset.y + (float)view.extent.height - 0.5f) / height;

    // A stored depth is d = z / w, and z = w * scale + shift along the view: w = shift / (d - scale). The scale is read
    // where the way ahead weighs most in w, so the division loses nothing.
    int row = 0;

    for (int i = 1; i < 3; i++) {
        if (fabsf(projection[i * 4 + 3]) > fabsf(projection[row * 4 + 3]))
            row = i;
    }
    if (projection[row * 4 + 3] != 0.0f) {
        const float scale = projection[row * 4 + 2] / projection[row * 4 + 3];

        numbers.depth_to_distance[0] = fabsf(projection[14] - scale * projection[15]);
        numbers.depth_to_distance[1] = scale;
    }

    numbers.tile[0] = draw.step_share;
    numbers.tile[1] = draw.tiles_end;
    numbers.tile[2] = draw.height;
    numbers.tile[3] = has_cut_outs && draw.spares_cut_outs ? 1.0f : 0.0f;
    memcpy(numbers.shore, draw.shore, sizeof draw.shore);
    memcpy(numbers.bump, draw.bump, sizeof draw.bump);
    memcpy(numbers.bump + 2, draw.drift, sizeof draw.drift);
    memcpy(numbers.foam, draw.foam, sizeof draw.foam);
    memcpy(numbers.mirror, draw.mirror, sizeof draw.mirror);
    memcpy(numbers.ripple, draw.ripple, sizeof draw.ripple);
    memcpy(numbers.ripple + 2, draw.ripple_drift[0], sizeof draw.ripple_drift[0]);
    memcpy(numbers.ripple_drift, draw.ripple_drift[1], sizeof draw.ripple_drift[1]);
    memcpy(numbers.ripple_drift + 2, draw.ripple_drift[2], sizeof draw.ripple_drift[2]);
    memcpy(numbers.sky_color, draw.sky_color, sizeof draw.sky_color);
    numbers.sky_color[3] = draw.seconds;
    memcpy(numbers.sun_direction, draw.sun_direction, sizeof draw.sun_direction);
    numbers.sun_direction[3] = draw.glint[1];
    memcpy(numbers.sun_color, draw.sun_color, sizeof draw.sun_color);
    numbers.sun_color[3] = draw.glint[0];
    memcpy(numbers.fog_color, draw.fog_color, sizeof draw.fog_color);
    memcpy(numbers.fog, draw.fog, sizeof draw.fog);
    return numbers;
}

// ----- What it is drawn with

bool SeaWater::get_ready(const Picture &picture)
{
    if (!scene_set_ && !make_sets())
        return false;
    if (!pipeline_layout_ && !make_pipeline_layout())
        return false;
    if (pipelines_[SHEET] && made_for_reversed_depth_ != depth_direction_.is_reversed())
        destroy_pipelines();
    if (!pipelines_[SHEET] && !make_pipelines(picture.render_pass))
        return false;
    return scene_copy_.fit(picture.size) && numbers_.make_room((VkDeviceSize)draw_count_ * sizeof(DrawNumbers));
}

bool SeaWater::make_sets()
{
    const VkDescriptorSetLayoutBinding bindings[4] = {
        { 0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr },
        { 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr },
        { 2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr },
        { 3, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr },
    };
    const VkDescriptorPoolSize sizes[2] = {
        { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1 },
        { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 3 },
    };
    VkDescriptorSetLayoutCreateInfo layout_info = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
    VkDescriptorPoolCreateInfo pool_info = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
    VkDescriptorSetAllocateInfo set_info = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
    SamplerKind unmixed;        // two depths mixed are the depth of neither surface

    unmixed.texels = VK_FILTER_NEAREST;
    unmixed.levels = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    layout_info.bindingCount = 4;
    layout_info.pBindings = bindings;
    pool_info.maxSets = 1;
    pool_info.poolSizeCount = 2;
    pool_info.pPoolSizes = sizes;
    if (make_sampler(gpu_, unmixed, &depth_sampler_) != VK_SUCCESS ||
        vkCreateDescriptorSetLayout(gpu_.device(), &layout_info, nullptr, &scene_set_layout_) != VK_SUCCESS ||
        vkCreateDescriptorPool(gpu_.device(), &pool_info, nullptr, &pool_) != VK_SUCCESS)
        return false;
    set_info.descriptorPool = pool_;
    set_info.descriptorSetCount = 1;
    set_info.pSetLayouts = &scene_set_layout_;
    return vkAllocateDescriptorSets(gpu_.device(), &set_info, &scene_set_) == VK_SUCCESS;
}

bool SeaWater::make_pipeline_layout()
{
    const VkDescriptorSetLayout sets[3] = { scene_set_layout_, picture_set_layout_.handle(),
                                            picture_set_layout_.handle() };
    VkPipelineLayoutCreateInfo info = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };

    info.setLayoutCount = 3;
    info.pSetLayouts = sets;
    return vkCreatePipelineLayout(gpu_.device(), &info, nullptr, &pipeline_layout_) == VK_SUCCESS;
}

// The last frame is finished while a frame is recorded, so the set can be pointed anew.
void SeaWater::point_scene_set(const Picture &picture, bool has_cut_outs)
{
    const VkDescriptorBufferInfo numbers = { numbers_.handle(), 0, VK_WHOLE_SIZE };
    VkWriteDescriptorSet write = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };

    write.dstSet = scene_set_;
    write.dstBinding = 0;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    write.pBufferInfo = &numbers;
    vkUpdateDescriptorSets(gpu_.device(), 1, &write, 0, nullptr);
    gpu_.point_image(scene_set_, 1, samplers_.plain(), scene_copy_.view(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    gpu_.point_image(scene_set_, 2, depth_sampler_, picture.depth, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    // (without marks the shader doesn't read them, but a picture has to be there)
    gpu_.point_image(scene_set_, 3, depth_sampler_, has_cut_outs ? cut_outs_.marks() : scene_copy_.view(),
                     VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
}

bool SeaWater::make_pipelines(VkRenderPass render_pass)
{
    made_for_reversed_depth_ = depth_direction_.is_reversed();
    return make_pipeline(SHEET, render_pass) && make_pipeline(TILE, render_pass);
}

bool SeaWater::make_pipeline(Kind kind, VkRenderPass render_pass)
{
    // the shaders' inputs, by their locations
    const VkVertexInputAttributeDescription sheet_parts[] = {
        { 0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(ngl_vk_sea_sheet_corner, place) },
        { 1, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(ngl_vk_sea_sheet_corner, tangent) },
        { 2, 0, VK_FORMAT_B8G8R8A8_UNORM, offsetof(ngl_vk_sea_sheet_corner, color) },
        { 3, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(ngl_vk_sea_sheet_corner, normal) },
    };
    const VkVertexInputAttributeDescription tile_parts[] = {
        { 0, 0, VK_FORMAT_R8G8B8A8_UINT, offsetof(ngl_vk_sea_tile_corner, older_place) },
        { 1, 0, VK_FORMAT_R8G8B8A8_UINT, offsetof(ngl_vk_sea_tile_corner, older_slopes) },
        { 2, 0, VK_FORMAT_R8G8B8A8_UNORM, offsetof(ngl_vk_sea_tile_corner, color) },
        { 3, 0, VK_FORMAT_R8G8B8A8_UINT, offsetof(ngl_vk_sea_tile_corner, cell) },
        { 4, 0, VK_FORMAT_R8G8B8A8_UINT, offsetof(ngl_vk_sea_tile_corner, newer_place) },
        { 5, 0, VK_FORMAT_R8G8B8A8_UINT, offsetof(ngl_vk_sea_tile_corner, newer_slopes) },
    };
    const CornerLayout layouts[KINDS] = {
        { sizeof(ngl_vk_sea_sheet_corner), sheet_parts, sizeof sheet_parts / sizeof sheet_parts[0] },
        { sizeof(ngl_vk_sea_tile_corner), tile_parts, sizeof tile_parts / sizeof tile_parts[0] },
    };
    const ShaderCode &corner_shader = kind == TILE ? shaders::sea_tile_vert : shaders::sea_sheet_vert;
    const int32_t is_tile = kind == TILE;
    const VkSpecializationMapEntry constant = { 2, 0, sizeof is_tile };     // sea_water.frag's MOVING_TILE
    const VkSpecializationInfo constants = { 1, &constant, sizeof is_tile, &is_tile };
    const VkVertexInputBindingDescription corner = { 0, layouts[kind].bytes, VK_VERTEX_INPUT_RATE_VERTEX };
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
    VkPipelineDepthStencilStateCreateInfo depth = { VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO };
    VkPipelineColorBlendAttachmentState color = {};
    VkPipelineColorBlendStateCreateInfo blending = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO };
    VkPipelineDynamicStateCreateInfo dynamic = { VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO };
    VkGraphicsPipelineCreateInfo info = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };
    VkShaderModule vertex = VK_NULL_HANDLE, fragment = VK_NULL_HANDLE;
    VkResult result = VK_ERROR_INITIALIZATION_FAILED;

    corners.vertexBindingDescriptionCount = 1;
    corners.pVertexBindingDescriptions = &corner;
    corners.vertexAttributeDescriptionCount = layouts[kind].part_count;
    corners.pVertexAttributeDescriptions = layouts[kind].parts;
    assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    viewport.viewportCount = 1;
    viewport.scissorCount = 1;
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.cullMode = VK_CULL_MODE_NONE;        // the game shows the water from below too
    raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    raster.lineWidth = 1.0f;
    multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    depth.depthTestEnable = VK_TRUE;
    depth.depthWriteEnable = VK_TRUE;           // so what is drawn later is hidden below it
    depth.depthCompareOp = depth_direction_.nearer_or_level();
    color.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT |
                           VK_COLOR_COMPONENT_A_BIT;
    blending.attachmentCount = 1;
    blending.pAttachments = &color;
    dynamic.dynamicStateCount = 2;
    dynamic.pDynamicStates = dynamic_states;

    if (!gpu_.make_shader(corner_shader.words, corner_shader.bytes, &vertex) &&
        !gpu_.make_shader(shaders::sea_water_frag.words, shaders::sea_water_frag.bytes, &fragment)) {
        stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
        stages[0].module = vertex;
        stages[0].pName = "main";
        stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
        stages[1].module = fragment;
        stages[1].pName = "main";
        stages[1].pSpecializationInfo = &constants;
        info.stageCount = 2;
        info.pStages = stages;
        info.pVertexInputState = &corners;
        info.pInputAssemblyState = &assembly;
        info.pViewportState = &viewport;
        info.pRasterizationState = &raster;
        info.pMultisampleState = &multisample;
        info.pDepthStencilState = &depth;
        info.pColorBlendState = &blending;
        info.pDynamicState = &dynamic;
        info.layout = pipeline_layout_;
        info.renderPass = render_pass;
        result = pipeline_cache_.make_pipelines(1, &info, nullptr, &pipelines_[kind]);
        if (result != VK_SUCCESS) {
            pipelines_[kind] = VK_NULL_HANDLE;
            fprintf(stderr, "[ngl_vk] vkCreateGraphicsPipelines (water) failed (%d)\n", (int)result);
        }
    }
    vkDestroyShaderModule(gpu_.device(), vertex, nullptr);
    vkDestroyShaderModule(gpu_.device(), fragment, nullptr);
    return result == VK_SUCCESS;
}

void SeaWater::destroy_pipelines()
{
    for (VkPipeline &pipeline : pipelines_) {
        vkDestroyPipeline(gpu_.device(), pipeline, nullptr);
        pipeline = VK_NULL_HANDLE;
    }
}

void SeaWater::destroy()
{
    destroy_pipelines();
    vkDestroyPipelineLayout(gpu_.device(), pipeline_layout_, nullptr);
    vkDestroyDescriptorPool(gpu_.device(), pool_, nullptr);     // its set goes with it
    vkDestroyDescriptorSetLayout(gpu_.device(), scene_set_layout_, nullptr);
    vkDestroySampler(gpu_.device(), depth_sampler_, nullptr);
    pipeline_layout_ = VK_NULL_HANDLE;
    pool_ = VK_NULL_HANDLE;
    scene_set_ = VK_NULL_HANDLE;
    scene_set_layout_ = VK_NULL_HANDLE;
    depth_sampler_ = VK_NULL_HANDLE;
    scene_copy_.destroy();
    numbers_.destroy();
    tile_corners_.destroy();
    tile_indices_.destroy();
    free(draws_);
    draws_ = nullptr;
    draw_count_ = draw_room_ = 0;
    failed_ = is_ready_ = false;
    was_drawn_ = true;
    counts_ = {};
}

}  // namespace
