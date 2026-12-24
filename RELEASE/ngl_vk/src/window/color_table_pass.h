// Draws a picture through a color table into another image: each of its red, green and blue is looked up in the table
// (a game's gamma ramp: its brightness, as its console's display showed it). shaders/output.frag.
//
// Two classes draw with it, one or the other: the window's color table (WindowColorTable) in a window of the
// renderer's own, and ngl_vk_output's picture (PictureOutput) on a borrowed device. Everything is made when it is
// first asked for: the table's image, its two descriptor sets and its layout once, the render pass and the pipeline
// for one format of images drawn into.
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
#include "window_pictures.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

class ColorTablePass {
public:
    // A table's entries, each a color with red in the low byte, then green and blue: entry v's red is what a red of
    // v becomes, and so on.
    static constexpr uint32_t ENTRIES = 256;
    // The descriptor sets it needs: the picture's, the table's.
    static constexpr uint32_t SETS = 2;

    // An image that is drawn into. What it held is dropped: around the picture it is black.
    struct Canvas {
        VkImage image;
        VkFramebuffer framebuffer;              // made for render_pass()
        VkExtent2D size;
        VkPipelineStageFlags last_used_in;      // the stages that have to be done with it first
        VkImageLayout layout_after;             // it is left in this layout, ready for
        VkAccessFlags next_use;                 // this use
        VkPipelineStageFlags next_used_in;      // in these stages
    };

    constexpr ColorTablePass(GpuDevice &gpu, PictureSetLayout &picture_set_layout, PictureSets &picture_sets,
                             Samplers &samplers, FullscreenPipelines &pipelines)
        : gpu_(gpu), picture_set_layout_(picture_set_layout), picture_sets_(picture_sets), samplers_(samplers),
          pipelines_(pipelines) {}

    bool is_made_for(VkFormat format) const { return render_pass_ && format_ == format; }
    // Everything that is missing, to draw this picture into images of this format. A pass for another format goes:
    // the GPU has to be done with it. 0, or -1 (said on stderr).
    int make(VkImageView picture, VkFormat format);
    VkRenderPass render_pass() const { return render_pass_; }

    // The picture drawn at its place in the canvas, through the table. The table is uploaded when it is another than
    // the last one, so the GPU has to be done with every earlier recording.
    void record(VkCommandBuffer commands, const FinishedPicture &picture, const uint32_t table[ENTRIES],
                const Canvas &canvas, const VkRect2D &place);

    // The picture is another image now (a new target size): its set is pointed at it, when there is one.
    void point_at(VkImageView picture) const;

    // At ngl_vk_shutdown, with the GPU idle. (The sets go with their pool.)
    void destroy();

private:
    int make_table_and_sets(VkImageView picture);
    int make_render_pass(VkFormat format);
    void upload(VkCommandBuffer commands, const uint32_t table[ENTRIES]);

    GpuDevice &gpu_;
    PictureSetLayout &picture_set_layout_;
    PictureSets &picture_sets_;
    Samplers &samplers_;
    FullscreenPipelines &pipelines_;

    GpuImage table_;                            // ENTRIES x 1
    uint32_t words_[ENTRIES] = {};              // what it holds
    bool is_filled_ = false;                    // it holds something (and is in its layout to be sampled)
    GpuBuffer upload_;                          // the words on their way there
    VkDescriptorSet picture_set_ = VK_NULL_HANDLE, table_set_ = VK_NULL_HANDLE;
    VkPipelineLayout layout_ = VK_NULL_HANDLE;
    VkRenderPass render_pass_ = VK_NULL_HANDLE;
    VkFormat format_ = VK_FORMAT_UNDEFINED;     // the images' it is made for
    VkPipeline pipeline_ = VK_NULL_HANDLE;
};

}  // namespace
