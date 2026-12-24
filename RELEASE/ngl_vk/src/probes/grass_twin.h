// The grass drawn into the multisampled half of the picture with a multisampled twin of its pipeline, instead of with
// one sample after the resolve: what the device-loss probe tries out (ngl_vk.h, ngl_vk_set_f1_probe's GRASS_TWIN and
// the switches after it, which change this twin only).
//
// Without those switches there is no twin and the grass is drawn as always.
#pragma once

#include <stdint.h>

#include "../device/gpu_buffer.h"
#include "../device/gpu_device.h"
#include "../device/pipeline_cache_file.h"
#include "../vulkan_types.h"
#include "device_loss_probe.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

class GrassTwin {
public:
    // The multisampled half of the picture: its render pass, and its samples a pixel.
    struct MultisampledHalf {
        VkRenderPass pass;
        uint32_t samples;
    };

    constexpr GrassTwin(GpuDevice &gpu, PipelineCacheFile &pipeline_cache, DeviceLossProbe &loss_probe)
        : gpu_(gpu), pipeline_cache_(pipeline_cache), loss_probe_(loss_probe) {}

    // The most patches of a view the twin draws (0: all), to tell the cost of up to 500 small draws from a fault in
    // one. It stays across ngl_vk_shutdown.
    void set_most_patches(uint32_t most) { most_patches_ = most; }

    // The twin of the grass's pipeline just made from `grass`: the same state, with this half's pass and samples.
    // plain_multiply: as the grass's (its shader's PLAIN_MULTIPLY).
    void make(const VkGraphicsPipelineCreateInfo &grass, const MultisampledHalf &half, bool plain_multiply);
    // GRASS_LIST: the blades as a triangle list, made from the strips of the grass's mesh (0xFFFF between blades).
    void make_list(const uint16_t *strips, uint32_t strip_index_count);
    // At ngl_vk_shutdown, with the GPU idle and the device still there.
    void destroy();

    // Whether the grass is drawn with the twin in this multisampled half: it is made, its list too when it is to draw
    // one, and (PASS_CHECK) it was made for this pass and these samples. When not, says why once.
    bool can_draw_in(const MultisampledHalf &half);

    // ----- For drawing with it

    VkPipeline pipeline() const { return pipeline_; }
    // The triangle list's indices; VK_NULL_HANDLE: the twin draws the strips.
    VkBuffer list() const { return list_.handle; }
    // How many of the list's indices the strips' first `strip_index_count` make.
    uint32_t list_index_count(uint32_t strip_index_count) const;
    uint32_t patches_to_draw(uint32_t count) const;

    // The view (0 is the first player's) whose patches come next, and the device-loss probe's markers for them.
    void begin_view(uint32_t view) { view_ = view; }
    void mark_patch(VkCommandBuffer commands, uint32_t patch) { loss_probe_.grass_patch(commands, view_, patch); }
    void mark_view_done(VkCommandBuffer commands) { loss_probe_.grass_done(commands, view_); }

private:
    bool fill_list(const uint16_t *strips, uint32_t strip_index_count, uint32_t *list_index_count);

    GpuDevice &gpu_;
    PipelineCacheFile &pipeline_cache_;
    DeviceLossProbe &loss_probe_;

    uint32_t most_patches_ = 0;
    VkPipeline pipeline_ = VK_NULL_HANDLE;
    MultisampledHalf made_for_ = {};
    bool said_why_not_ = false;

    GpuBuffer list_;
    uint32_t *list_indices_of_ = nullptr;   // [n]: how many of the list's indices the strips' first n make
    uint32_t strip_index_count_ = 0;        // the strips' indices it was made from

    uint32_t view_ = 0;
};

}  // namespace
