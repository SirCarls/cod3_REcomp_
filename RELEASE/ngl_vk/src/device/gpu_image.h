// An image with its memory and a view of all of it. GpuDevice makes one and destroys it.
#pragma once

#include "../vulkan_types.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

struct GpuImage {
    VkImage handle = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
};

}  // namespace
