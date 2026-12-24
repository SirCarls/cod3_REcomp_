// The two kinds of pictures the window's classes work on: a frame's own, and the window's.
#pragma once

#include <stdint.h>

#include "../vulkan_types.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

inline bool same_size(VkExtent2D a, VkExtent2D b)
{
    return a.width == b.width && a.height == b.height;
}

// A picture that is finished and about to be shown: the frame as it was drawn, or what one of the steps on its way
// to the window made of it. Between the steps it is in TRANSFER_SRC_OPTIMAL; one that samples it puts it back.
struct FinishedPicture {
    VkImage image = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkExtent2D size = {};
};

// The pictures of a window, which are drawn into and shown in turn.
struct WindowPictures {
    static constexpr uint32_t MOST = 8;

    VkFormat format = VK_FORMAT_UNDEFINED;
    VkExtent2D size = {};                       // the window's, in pixels
    uint32_t count = 0;
    VkImage images[MOST] = {};
    // The layout a picture has to be left in for whoever shows it.
    VkImageLayout layout_to_show = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
};

}  // namespace
