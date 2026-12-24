// The picture the window shows, copied out for the host: the proof of what the player sees, the bars, the stretch, the
// centering and the window overlay included (ngl_vk.h, ngl_vk_set_window_readback).
//
// It is off unless it is asked for. While it is off nothing is recorded, no memory is held, and the window's pictures
// aren't made to be copied from, so it costs nothing.
#pragma once

#include <stdint.h>

#include "../device/frame_commands.h"
#include "../device/gpu_buffer.h"
#include "../device/gpu_device.h"
#include "../device/last_frame.h"
#include "../vulkan_types.h"
#include "window_pictures.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

class WindowReadback {
public:
    constexpr WindowReadback(GpuDevice &gpu, FrameCommands &commands, LastFrame &last_frame)
        : gpu_(gpu), commands_(commands), last_frame_(last_frame) {}

    // On or off: a setting, which stays across ngl_vk_shutdown. true when that is a change: the window's pictures then
    // have to be made again.
    bool turn(bool on);

    // New pictures are about to be made, which can be copied from or can't (said once, when it matters). true: they
    // are to be made for it.
    bool expect_pictures(bool can_be_copied_from);
    // The end of a frame's window copy: the picture (in its layout to be shown, and left in it) copied out.
    void record(const WindowPictures &pictures, uint32_t index);

    // The last picture copied out, waited for: its rows packed, in the window's format. nullptr when there is none.
    // has_a_window: the renderer shows its frames in a window of its own.
    const void *pixels(bool has_a_window, uint32_t *width, uint32_t *height, uint32_t *format);

    // The buffer, when the GPU is done with it.
    void free_buffer();

private:
    // The bytes of a pixel of a format a window may have; 0 for one that isn't copied.
    static uint32_t bytes_of_a_pixel(VkFormat format);
    bool make_buffer(VkDeviceSize size);

    GpuDevice &gpu_;
    FrameCommands &commands_;
    LastFrame &last_frame_;
    bool on_ = false;
    bool usable_ = false;                   // the pictures there are were made to be copied from
    GpuBuffer pixels_;                      // in memory the host reads fast: the last picture copied out
    VkDeviceSize size_ = 0;
    VkExtent2D copied_size_ = {};           // that picture's size and format
    VkFormat copied_format_ = VK_FORMAT_UNDEFINED;
    bool copied_ = false;                   // there is one (to be read once its frame is done)
    // what has been said on stderr: each once
    bool said_not_usable_ = false, said_no_window_ = false, said_format_ = false, said_no_buffer_ = false;
};

}  // namespace
