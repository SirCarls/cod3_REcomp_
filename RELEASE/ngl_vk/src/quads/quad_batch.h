// The 2D quads of a frame (ngl_vk_draw_quads): triangles in the pixels of the game's own screen, drawn over each other
// in the order the game hands them over.
//
// They are drawn in runs: corners one after the other that name the same texture and blend the same way. Most quads
// blend by their alpha; [rexglue-native-render] 2026-11-11 rn48l: those marked NGL_VK_QUAD_ADD are added.
//
// [rexglue-native] 2026-11-11 rn47i: a game may ask for the first ones to go under the frame's afterimage and film
// effects (ngl_vk_set_quads_under_effects). Those are drawn before these effects, and the rest after them.
#pragma once

#include <stdint.h>

#include "../device/frame_commands.h"
#include "../device/gpu_buffer.h"
#include "../device/gpu_device.h"
#include "../device/pipeline_cache_file.h"
#include "../textures/picture_sets.h"
#include "../vulkan_types.h"
#include "ngl_vk.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

class QuadBatch {
public:
    static constexpr uint32_t MOST_CORNERS = 8192 * 6;      // 8192 quads a frame

    constexpr QuadBatch(GpuDevice &gpu, FrameCommands &commands, PipelineCacheFile &pipeline_cache,
                        PictureSetLayout &set_layout)
        : gpu_(gpu), commands_(commands), pipeline_cache_(pipeline_cache), set_layout_(set_layout) {}

    // What they are drawn with, in this render pass or one like it: 0, or -1 (said on stderr).
    int make(VkRenderPass render_pass);
    // At ngl_vk_shutdown, with the GPU idle and the device still there.
    void destroy();

    // ----- The frame's quads

    // Its corners (at most MOST_CORNERS, three a triangle; they must stay where they are until the frame is
    // recorded), and the size of the game's screen. The last frame must be finished.
    void take(const ngl_vk_vertex *corners, uint32_t count, float screen_width, float screen_height);
    // Asked for the next frame alone: how many of its first corners go under the effects.
    void put_under_effects(uint32_t corner_count) { asked_under_effects_ = corner_count; }
    void forget_frame_settings() { asked_under_effects_ = 0; }

    // Whether the game asked for some of them to go under the effects.
    bool has_any_under_effects() const { return asked_under_effects_ && count_; }

    // ----- Drawing them

    // Binds what every run needs: before the first one, and again after anything else was drawn.
    void bind();
    // The first corner that is not drawn yet, and those to stop before: whole triangles under the effects, or all.
    uint32_t next() const { return next_; }
    uint32_t end_under_effects() const;
    uint32_t end() const { return count_; }
    // The texture number of the run that is next, and the run drawn, up to a corner to stop before, with the picture
    // that this number stands for.
    uint32_t next_texture() const { return corners_[next_].texture; }
    void draw_next_run(VkDescriptorSet picture, uint32_t stop_before);

private:
    // (textured is 0, 1 or 2, and NGL_VK_QUAD_ADD more for one that is added)
    static bool is_added(const ngl_vk_vertex &corner) { return corner.textured > NGL_VK_QUAD_ADD - 0.5f; }
    int make_pipelines(VkRenderPass render_pass);
    void bind_pipeline(bool adding);

    GpuDevice &gpu_;
    FrameCommands &commands_;
    PipelineCacheFile &pipeline_cache_;
    PictureSetLayout &set_layout_;

    VkPipelineLayout layout_ = VK_NULL_HANDLE;
    VkPipeline pipeline_ = VK_NULL_HANDLE;
    VkPipeline adding_pipeline_ = VK_NULL_HANDLE;   // (when it can't be made, the other one draws all of them)
    bool adding_is_bound_ = false;
    GpuBuffer vertices_;                            // the corners, where the GPU reads them

    const ngl_vk_vertex *corners_ = nullptr;        // the game's
    uint32_t count_ = 0, next_ = 0;
    uint32_t asked_under_effects_ = 0;
    float screen_size_[2] = {};
};

}  // namespace
