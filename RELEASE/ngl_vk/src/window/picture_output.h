// The finished picture drawn into an image of the program that ngl_vk runs in, which owns the device and shows its
// frames itself (ngl_vk.h, ngl_vk_output: Call of Duty 3 under the SDK's presenter). It goes through that program's
// color table (the game's gamma ramp) to its place by the player's fit, and is black around it.
//
// It has a command buffer and a fence of its own, because it comes after the frame and may come more than once.
#pragma once

#include <stdint.h>

#include "../device/frame_commands.h"
#include "../device/gpu_device.h"
#include "../vulkan_types.h"
#include "color_table_pass.h"
#include "window_fit.h"
#include "window_pictures.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

class PictureOutput {
public:
    // The program's image.
    struct Image {
        VkImage image;
        VkImageView view;
        VkFormat format;
        VkExtent2D size;
        VkPipelineStageFlags last_used_in;      // the stages that have to be done with it first (0: none)
        VkImageLayout layout_after;             // it is left in this layout, ready for
        VkAccessFlags next_use;                 // this use
        VkPipelineStageFlags next_used_in;      // in these stages (0: none)
    };

    constexpr PictureOutput(GpuDevice &gpu, FrameCommands &commands, WindowFit &fit, ColorTablePass &pass)
        : gpu_(gpu), commands_(commands), fit_(fit), pass_(pass) {}

    // Submits it. table: ColorTablePass::ENTRIES colors; nullptr: every color stays as it is. 0, or -1.
    int draw(const FinishedPicture &picture, const Image &image, const uint32_t *table);

    // Waits for the last one, which reads the picture: the picture may then go. VK_SUCCESS too when there is none.
    VkResult wait_for_last();

    // At ngl_vk_shutdown, with the GPU idle.
    void destroy();

private:
    int make_ready(VkImageView picture, VkFormat format);
    int make_commands();

    GpuDevice &gpu_;
    FrameCommands &commands_;
    WindowFit &fit_;
    ColorTablePass &pass_;
    VkCommandBuffer buffer_ = VK_NULL_HANDLE;
    VkFence done_ = VK_NULL_HANDLE;                 // signalled when the GPU has done the last one
    bool is_pending_ = false;                       // which it may not have yet
    VkFramebuffer framebuffer_ = VK_NULL_HANDLE;    // the last one's
    bool said_too_large_to_center_ = false;
};

}  // namespace
