// The picture a game hands over as pixels with a frame, already drawn: a film's, say. ngl_vk_draw_picture shows it
// alone; the quads of ngl_vk_draw_quads that are textured but name no texture show it too.
//
// Its image has the size of the last pixels handed over, and is made again when that changes.
#pragma once

#include <stdint.h>

#include "../device/frame_commands.h"
#include "../device/gpu_buffer.h"
#include "../device/gpu_device.h"
#include "../device/gpu_image.h"
#include "../post/fullscreen_pipelines.h"
#include "../textures/picture_sets.h"
#include "../textures/samplers.h"
#include "../vulkan_types.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

class GamePicture {
public:
    static constexpr uint32_t SETS = 1;     // from the pool of PictureSets

    constexpr GamePicture(GpuDevice &gpu, FrameCommands &commands, PictureSetLayout &set_layout,
                          PictureSets &picture_sets, Samplers &samplers, FullscreenPipelines &pipelines)
        : gpu_(gpu), commands_(commands), set_layout_(set_layout), picture_sets_(picture_sets), samplers_(samplers),
          pipelines_(pipelines) {}

    // What it is drawn with, in this render pass: 0, or -1 (said on stderr).
    int make(VkRenderPass render_pass);
    // At ngl_vk_shutdown, with the GPU idle and the device still there.
    void destroy();

    // This frame's pixels: 4 bytes each, `pitch` bytes from one row to the next. The last frame must be finished.
    // 0, or -1: its image can't be made.
    int take(const void *pixels, uint32_t width, uint32_t height, uint32_t pitch);
    // Into its image, before anything that reads it.
    void record_upload() const;

    // It alone, over the whole viewport.
    void draw() const;
    // For a quad that shows it.
    VkDescriptorSet set() const { return set_; }

private:
    int resize(uint32_t width, uint32_t height);
    void free_image();

    GpuDevice &gpu_;
    FrameCommands &commands_;
    PictureSetLayout &set_layout_;
    PictureSets &picture_sets_;
    Samplers &samplers_;
    FullscreenPipelines &pipelines_;

    VkDescriptorSet set_ = VK_NULL_HANDLE;
    VkPipelineLayout layout_ = VK_NULL_HANDLE;
    VkPipeline pipeline_ = VK_NULL_HANDLE;
    VkExtent2D size_ = {};
    GpuImage image_;
    GpuBuffer pixels_;      // its pixels, on their way into the image
};

}  // namespace
