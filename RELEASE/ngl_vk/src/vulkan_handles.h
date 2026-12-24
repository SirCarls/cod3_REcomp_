// A Vulkan handle (VkImage, VkImageView, VkRenderPass) as the 64-bit number ngl_vk.h passes it as, and back. Such a
// handle is a pointer in a 64-bit program and a 64-bit number in a 32-bit one.
#pragma once

#include <stdint.h>

#include "vulkan_types.h"

template <typename Handle>
constexpr uint64_t bits_of_handle(Handle handle)
{
#if UINTPTR_MAX > 0xFFFFFFFFu
    return (uint64_t)(uintptr_t)handle;
#else
    return (uint64_t)handle;
#endif
}

template <typename Handle>
constexpr Handle handle_from_bits(uint64_t bits)
{
#if UINTPTR_MAX > 0xFFFFFFFFu
    return (Handle)(uintptr_t)bits;
#else
    return (Handle)bits;
#endif
}
