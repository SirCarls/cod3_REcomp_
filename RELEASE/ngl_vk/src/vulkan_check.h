// CHECK(call): a Vulkan call that has to work. When it does not, the call and its result are said on stderr and the
// function it stands in returns -1.
#pragma once

#include <stdio.h>

#include "vulkan_types.h"

#define CHECK(call)                                                                 \
    do {                                                                            \
        VkResult result_ = (call);                                                  \
        if (result_ != VK_SUCCESS) {                                                \
            fprintf(stderr, "[ngl_vk] %s failed (%d)\n", #call, (int)result_);      \
            return -1;                                                              \
        }                                                                           \
    } while (0)
