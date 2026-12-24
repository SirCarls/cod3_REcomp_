// The window's picture through AMD FidelityFX CAS or FSR 1 (ngl_vk.h, NGL_VK_SCALE_CAS and NGL_VK_SCALE_FSR):
// drawn at the size it has in the window, which the window copy then copies in one to one. [acct2-fh] 2026-11-14
//
// CAS is one pass (shaders/window_cas.frag). FSR 1 scales up by EASU passes, each to at most twice the size
// (window_easu.frag), and then sharpens by RCAS (window_rcas.frag). The passes take turns drawing into two images of
// the size in the window. Everything is made the first time it is used, and the images again when that size changes.
#pragma once

#include <stdint.h>

#include "../device/frame_commands.h"
#include "../device/gpu_device.h"
#include "../device/gpu_image.h"
#include "../post/fullscreen_pipelines.h"
#include "../textures/picture_sets.h"
#include "../textures/samplers.h"
#include "../vulkan_types.h"
#include "window_pictures.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

class WindowSharpening {
public:
    // The descriptor sets it needs: its two images', the picture's, the picture's through the window's color table.
    static constexpr uint32_t SETS = 4;

    constexpr WindowSharpening(GpuDevice &gpu, FrameCommands &commands, PictureSetLayout &picture_set_layout,
                               PictureSets &picture_sets, Samplers &samplers, FullscreenPipelines &pipelines)
        : gpu_(gpu), commands_(commands), picture_set_layout_(picture_set_layout), picture_sets_(picture_sets),
          samplers_(samplers), pipelines_(pipelines) {}

    // The player's settings (ngl_vk.h, ngl_vk_set_window_sharpness), which stay across ngl_vk_shutdown.
    void set(float cas_sharpness, float fsr_reduction, int most_easu_passes);

    // It couldn't be made (said once): the window shows the picture smooth until ngl_vk_shutdown.
    bool has_failed() const { return failed_; }

    // The EASU passes that FSR 1 takes from one size to another: one for each doubling, but no more than were set.
    // 0: it isn't scaled up, which CAS does instead.
    int easu_passes(VkExtent2D from, VkExtent2D to) const;

    // Recorded into the frame's commands: the picture drawn at this size, by FSR 1 with this many EASU passes, or by
    // CAS (0). through_color_table: it is the window's color table's image. false when it can't be made. The last
    // frame is finished, so nothing on the GPU is using what this draws with.
    bool record(const FinishedPicture &picture, bool through_color_table, VkExtent2D size, int easu_passes,
                FinishedPicture *sharpened);

    // The pictures it read are gone (a new picture size).
    void forget_pictures();
    // At ngl_vk_shutdown, with the GPU idle. (The sets go with their pool.)
    void destroy();

private:
    // A picture that is read: its set is pointed at it when it is another than the last time.
    struct Source {
        VkDescriptorSet set = VK_NULL_HANDLE;
        VkImageView view = VK_NULL_HANDLE;
    };
    // One of the two images, drawn into and then read.
    struct Step {
        GpuImage image;
        VkFramebuffer framebuffer = VK_NULL_HANDLE;
        VkDescriptorSet set = VK_NULL_HANDLE;
    };

    int make_pipelines_and_sets();
    int make_images(VkExtent2D size);
    void free_images();
    void draw(const Step &into, VkPipeline pipeline, VkDescriptorSet from, VkExtent2D size,
              const float constants[4]) const;

    GpuDevice &gpu_;
    FrameCommands &commands_;
    PictureSetLayout &picture_set_layout_;
    PictureSets &picture_sets_;
    Samplers &samplers_;
    FullscreenPipelines &pipelines_;

    float cas_sharpness_ = 0.0f;                // 0 to 1
    float fsr_reduction_ = 0.2f;                // 0 to 2: the stops RCAS is less sharp by
    int most_easu_passes_ = 1;                  // 1 to 8

    VkRenderPass render_pass_ = VK_NULL_HANDLE;
    VkPipelineLayout layout_ = VK_NULL_HANDLE;  // the picture read, and four floats
    VkPipeline cas_ = VK_NULL_HANDLE, easu_ = VK_NULL_HANDLE, rcas_ = VK_NULL_HANDLE;
    Source as_drawn_, through_color_table_;
    Step steps_[2];
    VkExtent2D size_ = {};                      // the two images'
    bool failed_ = false;
};

}  // namespace
