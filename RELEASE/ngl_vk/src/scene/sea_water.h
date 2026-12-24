// The sea as World at War draws it (ngl_vk/sea_water.h): the far sheet and the moving tiles near the eye, between the
// opaque scene and everything blended.
//
// The water shows the scene behind it, so a frame that has any records a copy of the picture first (SceneCopy) and
// reads it and the scene's depth. All that draws it is made when a game first hands over some water; a game that never
// does pays for none of it.
#pragma once

#include <stdint.h>

#include "../device/frame_commands.h"
#include "../device/gpu_device.h"
#include "../device/growing_buffer.h"
#include "../device/last_frame.h"
#include "../device/pipeline_cache_file.h"
#include "../meshes/geometry_buffers.h"
#include "../meshes/mesh_store.h"
#include "../textures/draw_sampling.h"
#include "../textures/picture_sets.h"
#include "../textures/samplers.h"
#include "../vulkan_types.h"
#include "cut_outs.h"
#include "depth_direction.h"
#include "ngl_vk.h"
#include "scene_copy.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

class SeaWater {
public:
    // The picture that the frame is being drawn into.
    struct Picture {
        VkImage image;                  // a color attachment now
        VkImageView depth;              // the opaque scene's, readable by shaders
        VkExtent2D size;
        VkViewport viewport;            // where in it the game's screen is
        VkRenderPass render_pass;       // the one that the water is drawn in, or one like it
    };

    constexpr SeaWater(GpuDevice &gpu, FrameCommands &commands, LastFrame &last_frame,
                       PipelineCacheFile &pipeline_cache, const DepthDirection &depth_direction,
                       PictureSetLayout &picture_set_layout, const Samplers &samplers, DrawSampling &draw_sampling,
                       const GeometryBuffers &geometry, const MeshStore &meshes, CutOuts &cut_outs)
        : gpu_(gpu), commands_(commands), last_frame_(last_frame), pipeline_cache_(pipeline_cache),
          depth_direction_(depth_direction), picture_set_layout_(picture_set_layout), samplers_(samplers),
          draw_sampling_(draw_sampling), geometry_(geometry), meshes_(meshes), cut_outs_(cut_outs),
          scene_copy_(gpu, commands) {}
    // At ngl_vk_shutdown, with the GPU idle and the device still there.
    void destroy();

    // The water of the frames from here on (ngl_vk_set_sea_water).
    void take(const ngl_vk_sea_water_frame *frame);

    // Once the opaque scene is drawn, between two render passes: gets everything ready and copies the scene.
    void record_scene_copy(const Picture &picture);
    // In the next pass, before anything blended. Leaves the scissor, the buffers, the sets and the pipeline changed.
    void draw();

    // What became of the water since this was last asked.
    ngl_vk_sea_water_counts take_counts();

private:
    enum Kind : uint32_t { SHEET = NGL_VK_SEA_SHEET, TILE = NGL_VK_SEA_TILE, KINDS };
    struct DrawNumbers;                 // the shaders' SeaWaterDraw
    struct CornerLayout;                // how a kind's corners lie in memory

    bool keep(const ngl_vk_sea_water_frame &frame);
    static bool fits(const ngl_vk_sea_water_draw &draw, const ngl_vk_sea_water_frame &frame);

    bool get_ready(const Picture &picture);
    bool make_sets();
    bool make_pipeline_layout();
    bool make_pipelines(VkRenderPass render_pass);
    bool make_pipeline(Kind kind, VkRenderPass render_pass);
    void destroy_pipelines();
    bool record_cut_outs(const Picture &picture);
    void point_scene_set(const Picture &picture, bool has_cut_outs);
    static DrawNumbers numbers_of(const ngl_vk_sea_water_draw &draw, const Picture &picture, bool has_cut_outs);
    static VkRect2D view_of(const ngl_vk_sea_water_draw &draw, const Picture &picture);

    void bind_corners(Kind kind) const;
    bool draw_one(uint32_t number);

    GpuDevice &gpu_;
    FrameCommands &commands_;
    LastFrame &last_frame_;
    PipelineCacheFile &pipeline_cache_;
    const DepthDirection &depth_direction_;
    PictureSetLayout &picture_set_layout_;
    const Samplers &samplers_;
    DrawSampling &draw_sampling_;
    const GeometryBuffers &geometry_;
    const MeshStore &meshes_;
    CutOuts &cut_outs_;                 // what the sea stays out of

    // ----- The game's water

    ngl_vk_sea_water_draw *draws_ = nullptr;
    uint32_t draw_count_ = 0, draw_room_ = 0;
    GrowingBuffer tile_corners_{ gpu_, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT };
    GrowingBuffer tile_indices_{ gpu_, VK_BUFFER_USAGE_INDEX_BUFFER_BIT };

    // ----- What it is drawn with

    SceneCopy scene_copy_;
    GrowingBuffer numbers_{ gpu_, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT };     // a DrawNumbers for each draw
    VkSampler depth_sampler_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout scene_set_layout_ = VK_NULL_HANDLE;
    VkDescriptorPool pool_ = VK_NULL_HANDLE;
    VkDescriptorSet scene_set_ = VK_NULL_HANDLE;                            // set 0; sets 1 and 2: the draw's textures
    VkPipelineLayout pipeline_layout_ = VK_NULL_HANDLE;
    VkPipeline pipelines_[KINDS] = {};
    bool made_for_reversed_depth_ = false;
    bool failed_ = false;               // something could not be made (said once): there is no water from then on

    // ----- This frame's

    Picture picture_ = {};
    bool is_ready_ = false;             // from record_scene_copy() to draw()
    bool was_drawn_ = true;             // the water taken last got as far as draw()
    ngl_vk_sea_water_counts counts_ = {};
};

}  // namespace
