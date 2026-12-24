// The picture at the size it is shown at, for a 3D scene that is drawn at another size (ngl_vk_set_scene_scale).
//
// With a scale of 100 % there is none: the scene's target is the picture, and the 2D quads are drawn over it. With
// another scale the scene and its effects are drawn in the smaller or larger target, the finished scene is brought to
// this picture's size, and the quads (the HUD, menus and text) are drawn over that, sharp at any scale. A frame
// without a scene (a menu, a film) is drawn straight into this picture.
//
// A smaller scene is scaled up by AMD FSR 1, which keeps edges; a larger one is averaged down (at 200 % each pixel is
// the mean of exactly the four drawn for it).
#pragma once

#include <stdint.h>

#include "../device/frame_commands.h"
#include "../device/gpu_device.h"
#include "../device/gpu_image.h"
#include "../textures/picture_sets.h"
#include "../textures/samplers.h"
#include "../vulkan_types.h"
#include "../window/window_pictures.h"
#include "../window/window_sharpening.h"
#include "fullscreen_pipelines.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

class ShownPicture {
public:
    static constexpr uint32_t SETS = WindowSharpening::SETS;
    static constexpr uint32_t WHOLE_SCALE = 100;    // percent: the scene is as large as the picture

    constexpr ShownPicture(GpuDevice &gpu, FrameCommands &commands, PictureSetLayout &picture_set_layout,
                           PictureSets &picture_sets, Samplers &samplers, FullscreenPipelines &pipelines)
        : gpu_(gpu), commands_(commands),
          enlarging_(gpu, commands, picture_set_layout, picture_sets, samplers, pipelines) {}

    // The size a scene is drawn at for a picture of this size: percent of it each way, at least a pixel, and made
    // smaller with its shape kept when it is over the most the device draws.
    static VkExtent2D scene_size(VkExtent2D shown, uint32_t percent, VkExtent2D most);

    // The scale in use, and whether the scene has another size than the picture (else nothing below is used).
    uint32_t scale() const { return scale_; }
    bool is_apart() const { return now_.framebuffer != VK_NULL_HANDLE; }

    // ----- Another size or scale, between two frames with the GPU done with this picture. The new picture is made
    // beside the old one, which comes back if anything else that depends on the size can't be made.

    // render_pass: the main pass; what is drawn into this picture is drawn in that one or one like it. 0, or -1.
    // Either way one of the next two has to follow.
    int begin_change(VkExtent2D shown, VkExtent2D scene, VkRenderPass render_pass);
    void keep_change(uint32_t scale);
    void undo_change();

    // ----- A frame (only when the scene is apart)

    VkExtent2D size() const { return now_.size; }
    VkFramebuffer framebuffer() const { return now_.framebuffer; }
    FinishedPicture picture() const { return { now_.color.handle, now_.color.view, now_.size }; }

    // Recorded outside a render pass: the finished scene drawn over the whole picture, which is then in
    // TRANSFER_SRC_OPTIMAL, as the scene is before and after it.
    void take_scene(const FinishedPicture &scene);

    // At ngl_vk_shutdown, with the GPU idle: back to a scale of 100 %.
    void destroy();

private:
    struct Images {
        GpuImage color;
        GpuImage depth;     // no depth is kept: the passes that draw the quads name one
        VkFramebuffer framebuffer = VK_NULL_HANDLE;
        VkExtent2D size = {};
    };

    int make(VkExtent2D size, VkRenderPass render_pass);
    void free(Images *images);

    GpuDevice &gpu_;
    FrameCommands &commands_;
    WindowSharpening enlarging_;    // FSR 1 with settings of its own, apart from the window's
    Images now_, before_change_;
    uint32_t scale_ = WHOLE_SCALE;
};

}  // namespace
