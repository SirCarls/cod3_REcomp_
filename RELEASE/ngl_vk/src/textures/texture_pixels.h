// The pixels a game hands over for a texture: its levels, largest first (a cube's: six faces a level), and where each
// of them lies in the buffer the GPU copies them from.
//
// The game's pixels are only pointed at, so they must stay until they are copied out with copy_to().
#pragma once

#include <stdint.h>

#include "../vulkan_types.h"
#include "texture.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

class TexturePixels {
public:
    // A flat texture's levels: level i is max(1, width >> i) x max(1, height >> i) texels. They stop at the first
    // level that isn't given, or at 1 x 1; the first must be given. block_bytes: how large a block of 4 x 4 texels is
    // in a block format, 0 for plain four-byte texels.
    void set_levels(const void *const *levels, uint32_t level_count, uint32_t width, uint32_t height,
                    uint32_t block_bytes);
    // A cube's, six faces a level: faces[6 * level + face], max(1, size >> level) texels on a side. They stop at the
    // first level that lacks a face.
    void set_cube_levels(const void *const *faces, uint32_t level_count, uint32_t size);

    uint32_t level_count() const { return level_count_; }
    VkDeviceSize bytes() const { return bytes_; }

    // One copy for each level (a cube's: for each face of each level), offsets from the start of the pixels.
    const VkBufferImageCopy *copies() const { return copies_; }
    uint32_t copy_count() const { return copy_count_; }
    // All of them, one after the other, as copies() says.
    void copy_to(uint8_t *place) const;

private:
    static constexpr uint32_t MOST_COPIES = CUBE_FACES * MAX_TEXTURE_LEVELS;

    void start();
    void add(const void *pixels, uint32_t level, uint32_t face, uint32_t width, uint32_t height, VkDeviceSize bytes);

    uint32_t level_count_ = 0;
    uint32_t copy_count_ = 0;
    VkDeviceSize bytes_ = 0;
    VkBufferImageCopy copies_[MOST_COPIES];
    const void *pixels_[MOST_COPIES];       // of each copy, and how many bytes
    VkDeviceSize pixel_bytes_[MOST_COPIES];
};

}  // namespace
