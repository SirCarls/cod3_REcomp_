// The end of a frame that is shown: its finished picture copied into the window's, to its place there and black
// around it, by the player's fit and scaling, through the color table and the sharpening when they are on; then the
// overlay, and the read-back.
#pragma once

#include <stdint.h>

#include "../device/frame_commands.h"
#include "../vulkan_types.h"
#include "ngl_vk.h"
#include "window_color_table.h"
#include "window_fit.h"
#include "window_overlay.h"
#include "window_pictures.h"
#include "window_readback.h"
#include "window_sharpening.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

class WindowCopy {
public:
    constexpr WindowCopy(FrameCommands &commands, WindowFit &fit, WindowColorTable &color_table,
                         WindowSharpening &sharpening, WindowOverlay &overlay, WindowReadback &readback)
        : commands_(commands), fit_(fit), color_table_(color_table), sharpening_(sharpening), overlay_(overlay),
          readback_(readback) {}

    // Recorded into the frame's commands: the picture into this one of the window's, which is left ready to be shown.
    // The last frame is finished.
    void record(const FinishedPicture &picture, const WindowPictures &window, uint32_t index);

private:
    // How a picture is shown: said on stderr whenever it changes, so that a run's log tells where the picture went.
    struct Showing {
        VkExtent2D picture = {}, window = {};
        VkRect2D place = {};
        int fit = NGL_VK_FIT_ASPECT;
        int scaling = NGL_VK_SCALE_SMOOTH;
        bool sharpened = false;             // by CAS, or by FSR 1 when there are
        int easu_passes = 0;                // this many of its EASU passes
        bool color_table = false;

        bool is_one_to_one() const;
        bool is_same_as(const Showing &other) const;
    };

    void say(const Showing &showing) const;
    void copy(VkImage from, VkExtent2D from_size, VkImage into, const VkRect2D &place, VkFilter filter) const;

    FrameCommands &commands_;
    WindowFit &fit_;
    WindowColorTable &color_table_;
    WindowSharpening &sharpening_;
    WindowOverlay &overlay_;
    WindowReadback &readback_;
    Showing said_;
    bool said_too_large_to_center_ = false;
};

}  // namespace
