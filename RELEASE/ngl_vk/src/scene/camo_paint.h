// The weapon camos: a gun drawn with a camo's pictures in place of its own color and shine (ngl_vk.h camo_texture).
//
// [camoconv-1221] 2026-12-22. A painted draw is the everyday mesh draw with another build of mesh.frag, which paints
// the gun before the light falls on it (shaders/camo_paint.glsl has the sums). Its pipelines' layout is the meshes'
// with one set more, the camo's four maps, so everything bound for the meshes stays bound.
#pragma once

#include <stdint.h>

#include "../device/frame_commands.h"
#include "../device/gpu_device.h"
#include "../device/pipeline_cache_file.h"
#include "../textures/samplers.h"
#include "../textures/texture_store.h"
#include "../vulkan_types.h"
#include "ngl_vk.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

class CamoPaint {
public:
    constexpr CamoPaint(GpuDevice &gpu, FrameCommands &commands, PipelineCacheFile &pipeline_cache, Samplers &samplers,
                        TextureStore &textures)
        : gpu_(gpu), commands_(commands), pipeline_cache_(pipeline_cache), samplers_(samplers), textures_(textures)
    {
    }

    // Where the camo's numbers are in a draw's slot: the wind's place, which a draw that doesn't sway leaves unread
    // (camo_paint.glsl's CAMO_AT x 4).
    static constexpr uint32_t FLOATS_AT = 92;
    static constexpr uint32_t FLOATS = 12;

    // One for each way a mesh draw drops faces: none, the front ones, the back ones.
    struct Pipelines {
        VkPipeline by_cull[3] = {};
    };
    // A half of the picture that is drawn into.
    struct Target {
        VkRenderPass pass;
        uint32_t samples;
    };

    // The layout and the camos' sets. mesh: the mesh pipelines' layout, whose sets come first. sets_taken: how many of
    // the sets that the GPU binds somebody else keeps for itself (the GPU-assisted checks). Where it can't be made
    // (fewer than eight sets left; said on stderr), guns are drawn without their camo.
    void make(const VkPipelineLayoutCreateInfo &mesh, uint32_t sets_taken);
    // At ngl_vk_shutdown, with the GPU idle and the device still there.
    void destroy();

    // The pipelines for one half of the picture, from the opaque mesh pipeline's (its shaders' stages, its state).
    // One that can't be made is left out (said on stderr): a gun drawn that way has no camo.
    Pipelines make_pipelines(const VkGraphicsPipelineCreateInfo &opaque_mesh, const Target &target) const;
    void destroy(Pipelines *pipelines) const;
    // The ones to draw with; each gives back those it had, which are the caller's then.
    Pipelines exchange_one_sample(const Pipelines &pipelines) { return exchange(&one_sample_, pipelines); }
    Pipelines exchange_multisampled(const Pipelines &pipelines) { return exchange(&multisampled_, pipelines); }

    // What a painted draw is drawn with. No pipeline: the draw has no camo, or one that can't be painted.
    struct Paint {
        VkPipeline pipeline = VK_NULL_HANDLE;
        VkDescriptorSet maps = VK_NULL_HANDLE;
    };
    // This draw's; numbers: in the draw's slot, at FLOATS_AT, where the camo's are written.
    Paint paint_for(const ngl_vk_mesh_draw &draw, bool multisampled, float *numbers);
    // Right before the draw, when its other sets are bound.
    void bind_maps(const Paint &paint);

    // How many draws were painted since the start.
    uint32_t painted_draws() const { return painted_draws_; }

private:
    static constexpr uint32_t SETS_BEFORE = 7;      // the meshes'
    static constexpr uint32_t MAPS = 4;             // the colors, the specular map, the environment map, the glow
    // Different camos in one frame: four players with a gun and a pair of gloves each are far fewer.
    static constexpr uint32_t MOST_CAMOS = 64;
    static constexpr float LARGEST_SCALE = 64.0f;
    static constexpr float FARTHEST_SLIDE = 1e4f;   // (past it a slide's fraction gets too coarse to look at)

    struct Maps {
        uint32_t numbers[MAPS];     // the textures'; 0: the camo has none
    };
    struct CamoSet {
        VkDescriptorSet set;
        Maps maps;
    };

    static Pipelines exchange(Pipelines *mine, const Pipelines &given);
    static bool can_be_painted(const ngl_vk_mesh_draw &draw);
    bool make_set_layout();
    bool make_layout(const VkPipelineLayoutCreateInfo &mesh);
    bool make_sets();
    uint32_t bound_sets_limit() const;
    Maps maps_of(const ngl_vk_mesh_draw &draw) const;
    static void write_numbers(const ngl_vk_mesh_draw &draw, const Maps &maps, float *numbers);
    VkDescriptorSet set_for(const Maps &maps);
    void begin_frame();
    bool follow_the_anisotropy();
    void point(VkDescriptorSet set, const Maps &maps) const;

    GpuDevice &gpu_;
    FrameCommands &commands_;
    PipelineCacheFile &pipeline_cache_;
    Samplers &samplers_;
    TextureStore &textures_;

    VkDescriptorSetLayout set_layout_ = VK_NULL_HANDLE;
    VkPipelineLayout layout_ = VK_NULL_HANDLE;
    VkDescriptorPool pool_ = VK_NULL_HANDLE;
    Pipelines one_sample_;
    Pipelines multisampled_;

    VkSampler sampler_ = VK_NULL_HANDLE;    // repeats the pattern; as anisotropic as the other textures'
    float sampler_anisotropy_ = 0.0f;

    CamoSet sets_[MOST_CAMOS] = {};         // the frame's first sets_in_use_ are pointed at its camos
    uint32_t sets_in_use_ = 0;
    uint64_t frame_ = 0;                    // the frame they are for
    bool said_no_room_ = false;
    uint32_t painted_draws_ = 0;
};

}  // namespace
