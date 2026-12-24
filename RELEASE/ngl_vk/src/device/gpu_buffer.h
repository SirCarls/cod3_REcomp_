// A buffer with its memory. GpuDevice makes one and destroys it.
#pragma once

#include "../vulkan_types.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

struct GpuBuffer {
    VkBuffer handle = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    void *mapped = nullptr;     // where the CPU sees it; nullptr: it doesn't (the GPU's own memory)
};

}  // namespace
