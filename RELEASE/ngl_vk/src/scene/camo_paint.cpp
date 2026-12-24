#include "camo_paint.h"

#include <stdio.h>
#include <string.h>

#include "../ngl_vk_functions.h"
#include "../shader_code.h"

namespace {

void CamoPaint::make(const VkPipelineLayoutCreateInfo &mesh, uint32_t sets_taken)
{
    const uint32_t most_sets = bound_sets_limit();

    if (mesh.setLayoutCount != SETS_BEFORE || most_sets < SETS_BEFORE + 1 + sets_taken) {
        fprintf(stderr, "[ngl_vk] camo: the device binds %u descriptor sets, %u of them taken by its checks, and a "
                "painted gun needs %u: no camo is drawn\n", most_sets, sets_taken, SETS_BEFORE + 1);
        return;
    }
    if (make_set_layout() && make_layout(mesh) && make_sets())
        return;
    fprintf(stderr, "[ngl_vk] camo: its layout or its sets couldn't be made: no camo is drawn\n");
    destroy();
}

// How many descriptor sets a pipeline may use at once.
uint32_t CamoPaint::bound_sets_limit() const
{
    VkPhysicalDeviceProperties properties;

    vkGetPhysicalDeviceProperties(gpu_.physical_device(), &properties);
    return properties.limits.maxBoundDescriptorSets;
}

bool CamoPaint::make_set_layout()
{
    VkDescriptorSetLayoutBinding maps[MAPS] = {};
    VkDescriptorSetLayoutCreateInfo info = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };

    for (uint32_t i = 0; i < MAPS; i++) {
        maps[i].binding = i;
        maps[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        maps[i].descriptorCount = 1;
        maps[i].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    }
    info.bindingCount = MAPS;
    info.pBindings = maps;
    return vkCreateDescriptorSetLayout(gpu_.device(), &info, nullptr, &set_layout_) == VK_SUCCESS;
}

bool CamoPaint::make_layout(const VkPipelineLayoutCreateInfo &mesh)
{
    VkDescriptorSetLayout sets[SETS_BEFORE + 1];
    VkPipelineLayoutCreateInfo info = mesh;     // (its push constants too: sets stay bound only when they are the same)

    memcpy(sets, mesh.pSetLayouts, SETS_BEFORE * sizeof sets[0]);
    sets[SETS_BEFORE] = set_layout_;
    info.setLayoutCount = SETS_BEFORE + 1;
    info.pSetLayouts = sets;
    return vkCreatePipelineLayout(gpu_.device(), &info, nullptr, &layout_) == VK_SUCCESS;
}

bool CamoPaint::make_sets()
{
    const VkDescriptorPoolSize size = { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, MOST_CAMOS * MAPS };
    VkDescriptorPoolCreateInfo pool_info = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
    VkDescriptorSetAllocateInfo set_info = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };

    pool_info.maxSets = MOST_CAMOS;
    pool_info.poolSizeCount = 1;
    pool_info.pPoolSizes = &size;
    if (vkCreateDescriptorPool(gpu_.device(), &pool_info, nullptr, &pool_) != VK_SUCCESS)
        return false;
    set_info.descriptorPool = pool_;
    set_info.descriptorSetCount = 1;
    set_info.pSetLayouts = &set_layout_;
    for (CamoSet &camo : sets_)
        if (vkAllocateDescriptorSets(gpu_.device(), &set_info, &camo.set) != VK_SUCCESS)
            return false;
    return true;
}

void CamoPaint::destroy()
{
    destroy(&one_sample_);
    destroy(&multisampled_);
    vkDestroyPipelineLayout(gpu_.device(), layout_, nullptr);
    vkDestroyDescriptorPool(gpu_.device(), pool_, nullptr);
    vkDestroyDescriptorSetLayout(gpu_.device(), set_layout_, nullptr);
    vkDestroySampler(gpu_.device(), sampler_, nullptr);
    layout_ = VK_NULL_HANDLE;
    pool_ = VK_NULL_HANDLE;
    set_layout_ = VK_NULL_HANDLE;
    sampler_ = VK_NULL_HANDLE;
    sampler_anisotropy_ = 0.0f;
    memset(sets_, 0, sizeof sets_);
    sets_in_use_ = 0;
    frame_ = 0;
    said_no_room_ = false;
    painted_draws_ = 0;
}

CamoPaint::Pipelines CamoPaint::make_pipelines(const VkGraphicsPipelineCreateInfo &opaque_mesh,
                                               const Target &target) const
{
    static const VkCullModeFlags CULLS[3] = { VK_CULL_MODE_NONE, VK_CULL_MODE_FRONT_BIT, VK_CULL_MODE_BACK_BIT };
    VkGraphicsPipelineCreateInfo info = opaque_mesh;
    VkPipelineRasterizationStateCreateInfo raster = *opaque_mesh.pRasterizationState;
    VkPipelineMultisampleStateCreateInfo multisample = *opaque_mesh.pMultisampleState;
    VkPipelineShaderStageCreateInfo stages[2];
    VkShaderModule fragment_shader = VK_NULL_HANDLE;
    Pipelines made;
    int missing = 0;

    if (!layout_ || !target.pass || opaque_mesh.stageCount != 2)
        return made;
    if (gpu_.make_shader(shaders::mesh_camo_frag.words, shaders::mesh_camo_frag.bytes, &fragment_shader)) {
        fprintf(stderr, "[ngl_vk] camo: its shader couldn't be made: no camo is drawn\n");
        return made;
    }
    memcpy(stages, opaque_mesh.pStages, sizeof stages);
    stages[1].module = fragment_shader;
    multisample.rasterizationSamples = (VkSampleCountFlagBits)target.samples;
    info.pStages = stages;
    info.pRasterizationState = &raster;
    info.pMultisampleState = &multisample;
    info.layout = layout_;
    info.renderPass = target.pass;
    for (int i = 0; i < 3; i++) {
        raster.cullMode = CULLS[i];
        if (pipeline_cache_.make_pipelines(1, &info, nullptr, &made.by_cull[i]) == VK_SUCCESS)
            continue;
        made.by_cull[i] = VK_NULL_HANDLE;
        missing++;
    }
    vkDestroyShaderModule(gpu_.device(), fragment_shader, nullptr);
    if (missing)
        fprintf(stderr, "[ngl_vk] camo: %d of 3 pipelines (%u samples) couldn't be made: the guns that need them have "
                "no camo\n", missing, target.samples);
    return made;
}

void CamoPaint::destroy(Pipelines *pipelines) const
{
    for (VkPipeline &pipeline : pipelines->by_cull) {
        vkDestroyPipeline(gpu_.device(), pipeline, nullptr);
        pipeline = VK_NULL_HANDLE;
    }
}

CamoPaint::Pipelines CamoPaint::exchange(Pipelines *mine, const Pipelines &given)
{
    const Pipelines before = *mine;

    *mine = given;
    return before;
}

// An opaque draw that doesn't sway (its slot would hold the wind's numbers where a camo's go), with numbers that are
// finite and in the ranges ngl_vk.h gives (one that is no number fails every comparison).
bool CamoPaint::can_be_painted(const ngl_vk_mesh_draw &draw)
{
    const float slides[6] = { draw.camo_slide[0],       draw.camo_slide[1],       draw.camo_glow_slides[0],
                              draw.camo_glow_slides[1], draw.camo_glow_slides[2], draw.camo_glow_slides[3] };

    for (float slide : slides)
        if (!(slide >= -FARTHEST_SLIDE && slide <= FARTHEST_SLIDE))
            return false;
    return draw.camo_texture && draw.alpha == NGL_VK_ALPHA_OPAQUE && draw.wind[3] == 0.0f &&
           draw.camo_scale > 0.0f && draw.camo_scale <= LARGEST_SCALE && draw.camo_strength > 0.0f &&
           draw.camo_strength <= 1.0f;
}

CamoPaint::Paint CamoPaint::paint_for(const ngl_vk_mesh_draw &draw, bool multisampled, float *numbers)
{
    const int cull = draw.cull == NGL_VK_CULL_CW ? 1 : draw.cull == NGL_VK_CULL_CCW ? 2 : 0;
    Paint paint;

    if (!can_be_painted(draw))
        return paint;
    const Maps maps = maps_of(draw);

    paint.pipeline = (multisampled ? multisampled_ : one_sample_).by_cull[cull];
    if (!paint.pipeline || !maps.numbers[0])
        return Paint();
    paint.maps = set_for(maps);
    if (!paint.maps)
        return Paint();
    write_numbers(draw, maps, numbers);
    return paint;
}

void CamoPaint::bind_maps(const Paint &paint)
{
    vkCmdBindDescriptorSets(commands_.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, layout_, SETS_BEFORE, 1, &paint.maps,
                            0, nullptr);
    painted_draws_++;
}

// As camo_paint.glsl's camo_paint() reads them, a line a vec4.
void CamoPaint::write_numbers(const ngl_vk_mesh_draw &draw, const Maps &maps, float *numbers)
{
    const auto is_there = [&maps](uint32_t map) { return maps.numbers[map] ? 1.0f : 0.0f; };
    const float written[FLOATS] = {
        draw.camo_scale,          draw.camo_slide[0],       draw.camo_slide[1],       draw.camo_strength,
        draw.camo_glow_slides[0], draw.camo_glow_slides[1], draw.camo_glow_slides[2], draw.camo_glow_slides[3],
        is_there(1),              is_there(2),              is_there(3),              draw.camo_is_paint ? 1.0f : 0.0f,
    };

    memcpy(numbers, written, sizeof written);
}

CamoPaint::Maps CamoPaint::maps_of(const ngl_vk_mesh_draw &draw) const
{
    Maps maps = { { draw.camo_texture, draw.camo_specular_texture, draw.camo_environment_texture,
                    draw.camo_glow_texture } };

    for (uint32_t &number : maps.numbers)
        if (!textures_.flat_with_picture(number))
            number = 0;
    return maps;
}

// The frame's set for these maps; VK_NULL_HANDLE when all are taken or it has no sampler.
VkDescriptorSet CamoPaint::set_for(const Maps &maps)
{
    if (frame_ != commands_.frame_being_built())
        begin_frame();
    if (!sampler_)
        return VK_NULL_HANDLE;
    for (uint32_t i = 0; i < sets_in_use_; i++)
        if (!memcmp(&sets_[i].maps, &maps, sizeof maps))
            return sets_[i].set;
    if (sets_in_use_ == MOST_CAMOS) {
        if (!said_no_room_)
            fprintf(stderr, "[ngl_vk] camo: more than %u different camos in one frame: the rest are not drawn (said "
                    "once)\n", MOST_CAMOS);
        said_no_room_ = true;
        return VK_NULL_HANDLE;
    }
    CamoSet &camo = sets_[sets_in_use_++];

    camo.maps = maps;
    point(camo.set, maps);
    return camo.set;
}

// The last frame is done with its sets and with the sampler: only one frame is on the GPU at a time, and it was waited
// for before this one's recording began.
void CamoPaint::begin_frame()
{
    frame_ = commands_.frame_being_built();
    sets_in_use_ = 0;
    if (!follow_the_anisotropy())
        fprintf(stderr, "[ngl_vk] camo: its sampler couldn't be made: no camo is drawn\n");
}

// The player may change the anisotropic filtering while the game runs. false: no sampler.
bool CamoPaint::follow_the_anisotropy()
{
    const float wanted = samplers_.anisotropy();

    if (sampler_ && sampler_anisotropy_ == wanted)
        return true;
    SamplerKind repeating;

    repeating.past_the_edge = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    repeating.anisotropy = wanted > 1.0f ? wanted : 0.0f;
    vkDestroySampler(gpu_.device(), sampler_, nullptr);
    make_sampler(gpu_, repeating, &sampler_);
    sampler_anisotropy_ = wanted;
    return sampler_ != VK_NULL_HANDLE;
}

void CamoPaint::point(VkDescriptorSet set, const Maps &maps) const
{
    for (uint32_t i = 0; i < MAPS; i++) {
        // (a map the camo doesn't have is never looked at, but its binding needs some picture)
        const Texture *const map = textures_.flat_with_picture(maps.numbers[i] ? maps.numbers[i] : maps.numbers[0]);

        gpu_.point_image(set, i, sampler_, map->image.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    }
}

}  // namespace
