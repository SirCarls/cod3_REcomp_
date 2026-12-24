// The color table a game puts between its picture and the window (ngl_vk_set_window_table: Big Red One's gamma ramp,
// the game's brightness as the Xbox's display showed it). [acct2-ocr] 2026-11-13
//
// The finished picture is drawn through it into an image of the picture's own size, and the window copy goes on from
// that one.
#pragma once

#include <stdint.h>

#include "../device/frame_commands.h"
#include "../device/gpu_device.h"
#include "../device/gpu_image.h"
#include "../vulkan_types.h"
#include "color_table_pass.h"
#include "window_pictures.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

class WindowColorTable {
public:
    constexpr WindowColorTable(GpuDevice &gpu, FrameCommands &commands, ColorTablePass &pass)
        : gpu_(gpu), commands_(commands), pass_(pass) {}

    // ColorTablePass::ENTRIES colors, which are copied; nullptr: no table. A setting: it stays across ngl_vk_shutdown.
    void set(const uint32_t *table);
    bool is_on() const { return is_on_; }

    // Recorded into the frame's commands: the picture drawn through the table. false: there is no table, or it can't
    // be drawn (said once, and never tried again: the window shows the picture as it was drawn). The last frame is
    // finished, so nothing on the GPU is using what this draws with.
    bool record(const FinishedPicture &picture, FinishedPicture *through_table);

    // The image it is drawn into, when the GPU is done with it: at a new picture size, and at ngl_vk_shutdown.
    void free_image();

private:
    bool make_image(VkExtent2D size);

    GpuDevice &gpu_;
    FrameCommands &commands_;
    ColorTablePass &pass_;
    uint32_t table_[ColorTablePass::ENTRIES] = {};
    bool is_on_ = false;
    bool failed_ = false;
    GpuImage image_;                                // the picture through the table
    VkExtent2D size_ = {};
    VkFramebuffer framebuffer_ = VK_NULL_HANDLE;
};

}  // namespace
