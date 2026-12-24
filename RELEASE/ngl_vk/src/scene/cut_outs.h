// Closed shapes that keep something out of themselves (ngl_vk/cut_outs.h): which pixels show a surface inside one, as a
// picture of marks for the shaders of what has to stay out.
//
// The marks are a picture of their own, not a stencil in the scene's depth: that depth is shared by every game, and a
// stencil in it would change its format, passes, copies and multisampling for all of them. All of this is made in the
// first frame that has shapes and something that asks for them; other games pay for none of it.
#pragma once

#include <stdint.h>

#include "../device/frame_commands.h"
#include "../device/gpu_device.h"
#include "../device/gpu_image.h"
#include "../device/pipeline_cache_file.h"
#include "../meshes/geometry_buffers.h"
#include "../meshes/mesh_store.h"
#include "../textures/picture_sets.h"
#include "../vulkan_types.h"
#include "depth_direction.h"
#include "ngl_vk.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

class CutOuts {
public:
    // The opaque scene that the shapes are held against.
    struct Scene {
        VkImageView depth;              // readable by the fragment shaders
        VkExtent2D size;
        VkViewport viewport;            // where in it the game's screen is
    };

    constexpr CutOuts(GpuDevice &gpu, FrameCommands &commands, PipelineCacheFile &pipeline_cache,
                      const DepthDirection &depth_direction, PictureSetLayout &picture_set_layout,
                      const GeometryBuffers &geometry, const MeshStore &meshes)
        : gpu_(gpu), commands_(commands), pipeline_cache_(pipeline_cache), depth_direction_(depth_direction),
          picture_set_layout_(picture_set_layout), geometry_(geometry), meshes_(meshes),
          sets_(gpu, picture_set_layout) {}
    // At ngl_vk_shutdown, with the GPU idle and the device still there.
    void destroy();

    // The shapes of the frames from here on (ngl_vk_set_cut_outs).
    void take(const ngl_vk_mesh_draw *shapes, uint32_t count);

    // Records the marks, between two render passes. How many shapes were drawn; 0: there are no marks to read.
    uint32_t record(const Scene &scene);
    // Then: 1 at a pixel whose surface is inside a shape, 0 elsewhere, one texel a pixel.
    VkImageView marks() const { return marks_.view; }

private:
    static constexpr VkFormat MARKS_FORMAT = VK_FORMAT_R8_UNORM;
    struct ShapeNumbers;                // the vertex shader's Shape

    bool get_ready(VkExtent2D size);
    bool make_what_stays();             // all that doesn't depend on the picture's size or the depth's direction
    bool make_pipeline();
    bool fit(VkExtent2D size);
    void drop_marks();
    uint32_t draw_shapes(const Scene &scene) const;
    static VkRect2D view_of(const ngl_vk_mesh_draw &shape, VkExtent2D size);

    GpuDevice &gpu_;
    FrameCommands &commands_;
    PipelineCacheFile &pipeline_cache_;
    const DepthDirection &depth_direction_;
    PictureSetLayout &picture_set_layout_;
    const GeometryBuffers &geometry_;
    const MeshStore &meshes_;

    ngl_vk_mesh_draw *shapes_ = nullptr;
    uint32_t shape_count_ = 0, shape_room_ = 0;

    GpuImage marks_;
    VkExtent2D size_ = {};
    VkFramebuffer framebuffer_ = VK_NULL_HANDLE;
    VkRenderPass pass_ = VK_NULL_HANDLE;
    VkSampler depth_sampler_ = VK_NULL_HANDLE;
    PictureSets sets_;
    VkDescriptorSet depth_set_ = VK_NULL_HANDLE;
    VkPipelineLayout pipeline_layout_ = VK_NULL_HANDLE;
    VkPipeline pipeline_ = VK_NULL_HANDLE;
    bool made_for_reversed_depth_ = false;
    bool failed_ = false;               // something could not be made (said once): there are no marks from then on
};

}  // namespace
