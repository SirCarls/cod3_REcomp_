// The formats of the renderer's pictures.
#pragma once

#include <stdint.h>

#include "vulkan_types.h"

constexpr VkFormat TARGET_FORMAT = VK_FORMAT_R8G8B8A8_UNORM;    // the picture a frame is drawn into
constexpr VkFormat DEPTH_FORMAT = VK_FORMAT_D32_SFLOAT;         // its depth, and the sun's shadow maps
constexpr VkFormat PICTURE_FORMAT = VK_FORMAT_B8G8R8A8_UNORM;   // a game's textures and whole-screen pictures:
                                                                // X8R8G8B8 in memory (blue, green, red, unused)
constexpr uint32_t BYTES_PER_PIXEL = 4u;                        // of all of these
