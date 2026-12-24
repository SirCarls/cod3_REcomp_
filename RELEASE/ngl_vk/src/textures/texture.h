// One texture as the GPU has it, and the limits all textures share.
#pragma once

#include <stdint.h>

#include "../device/gpu_image.h"
#include "../vulkan_types.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

constexpr uint32_t MAX_TEXTURES = 2048;         // numbered from 1; 0 is the frame's own picture
constexpr uint32_t MAX_TEXTURE_LEVELS = 14;     // 8192 x 8192 down to 1 x 1
constexpr uint32_t CUBE_FACES = 6;

struct Texture {
    GpuImage image;
    VkDescriptorSet set = VK_NULL_HANDLE;   // the view with its sampler. It stays with the number when the picture
                                            // goes, for the number's next one: a pool can't take a set back
    uint64_t picture = 0;                   // counts the pictures ever made: tells this one from the number's last
    uint64_t bytes = 0;                     // the image's memory
    bool is_cube = false;                   // [rexglue-native] rn34: six square faces (ngl_vk_texture_cube)
    bool has_smaller_levels = false;
};

}  // namespace
