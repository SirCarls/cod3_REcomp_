// What a game draws over its window itself, after the frame's picture is placed there: at the window's resolution, so
// it is never scaled with the picture (the F2 window; ngl_vk.h, ngl_vk_set_window_overlay).
//
// Its render pass is kept while the window's pictures have the same format, because the game's pipelines are made for
// it. The views and framebuffers belong to one set of pictures and are made again with each new one.
#pragma once

#include <stdint.h>

#include "../device/frame_commands.h"
#include "../device/gpu_device.h"
#include "../vulkan_types.h"
#include "ngl_vk.h"
#include "window_pictures.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

class WindowOverlay {
public:
    constexpr WindowOverlay(GpuDevice &gpu, FrameCommands &commands) : gpu_(gpu), commands_(commands) {}

    // The function that draws it; nullptr: no overlay. A setting: it stays across ngl_vk_shutdown.
    void set(ngl_vk_window_overlay_fn draw, void *user);

    // ----- The window's pictures

    // New ones are about to be made, which can be drawn into or can't.
    void expect_pictures(bool can_be_drawn_into) { can_be_drawn_into_ = can_be_drawn_into; }
    // Those there are go now, and the GPU is done with them.
    void forget_pictures();

    // The end of a window copy: the overlay drawn over the picture that was placed (in TRANSFER_DST_OPTIMAL, left in
    // its layout to be shown). place: where the frame's picture is in it. false: nothing was drawn, and the picture
    // is still as it was (no overlay, or it can't be made: said once for each set of pictures).
    bool record(const WindowPictures &pictures, uint32_t index, const VkRect2D &place);

    // At ngl_vk_shutdown, with the GPU idle.
    void destroy();

private:
    bool make_ready(const WindowPictures &pictures);
    bool make_render_pass(const WindowPictures &pictures);
    const char *make_framebuffer(const WindowPictures &pictures, uint32_t index);

    GpuDevice &gpu_;
    FrameCommands &commands_;
    ngl_vk_window_overlay_fn draw_ = nullptr;
    void *user_ = nullptr;                          // handed to it
    VkRenderPass render_pass_ = VK_NULL_HANDLE;     // one picture: kept as it is, drawn over, left to be shown
    VkFormat format_ = VK_FORMAT_UNDEFINED;         // what the pass is made for
    VkImageLayout layout_to_show_ = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    VkImageView views_[WindowPictures::MOST] = {};
    VkFramebuffer framebuffers_[WindowPictures::MOST] = {};
    uint32_t count_ = 0;                            // the pictures that have both
    bool can_be_drawn_into_ = false;
    bool failed_ = false;                           // with these pictures: no overlay until the next ones
};

}  // namespace
