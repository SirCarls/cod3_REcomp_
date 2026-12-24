#include "texture_pixels.h"

#include <string.h>

#include "../picture_formats.h"

namespace {

// A side of a level: halved each time, never less than one texel.
static uint32_t side_of_level(uint32_t side, uint32_t level)
{
    return side >> level ? side >> level : 1;
}

// How many levels there are down to 1 x 1.
static uint32_t most_levels(uint32_t width, uint32_t height)
{
    uint32_t count = 1;

    while (count < MAX_TEXTURE_LEVELS && ((width >> count) || (height >> count)))
        count++;
    return count;
}

void TexturePixels::start()
{
    level_count_ = 0;
    copy_count_ = 0;
    bytes_ = 0;
}

void TexturePixels::add(const void *pixels, uint32_t level, uint32_t face, uint32_t width, uint32_t height,
                        VkDeviceSize bytes)
{
    VkBufferImageCopy &copy = copies_[copy_count_];

    copy = {};
    copy.bufferOffset = bytes_;
    copy.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    copy.imageSubresource.mipLevel = level;
    copy.imageSubresource.baseArrayLayer = face;
    copy.imageSubresource.layerCount = 1;
    copy.imageExtent = { width, height, 1 };    // (of a block level too: the copy reaches the level's edges)
    pixels_[copy_count_] = pixels;
    pixel_bytes_[copy_count_] = bytes;
    copy_count_++;
    bytes_ += bytes;        // (whole blocks, so every level starts at a block)
}

void TexturePixels::set_levels(const void *const *levels, uint32_t level_count, uint32_t width, uint32_t height,
                               uint32_t block_bytes)
{
    const uint32_t most = most_levels(width, height);

    start();
    while (level_count_ < level_count && level_count_ < most && levels[level_count_]) {
        const uint32_t level = level_count_++;
        const uint32_t level_width = side_of_level(width, level), level_height = side_of_level(height, level);
        const VkDeviceSize bytes = block_bytes
            ? (VkDeviceSize)((level_width + 3) / 4) * ((level_height + 3) / 4) * block_bytes
            : (VkDeviceSize)level_width * level_height * BYTES_PER_PIXEL;

        add(levels[level], level, 0, level_width, level_height, bytes);
    }
}

void TexturePixels::set_cube_levels(const void *const *faces, uint32_t level_count, uint32_t size)
{
    const uint32_t most = most_levels(size, size);

    start();
    while (level_count_ < level_count && level_count_ < most) {
        const void *const *level_faces = &faces[CUBE_FACES * level_count_];
        const uint32_t side = side_of_level(size, level_count_);

        for (uint32_t face = 0; face < CUBE_FACES; face++)
            if (!level_faces[face])
                return;
        for (uint32_t face = 0; face < CUBE_FACES; face++)
            add(level_faces[face], level_count_, face, side, side, (VkDeviceSize)side * side * BYTES_PER_PIXEL);
        level_count_++;
    }
}

void TexturePixels::copy_to(uint8_t *place) const
{
    for (uint32_t i = 0; i < copy_count_; i++)
        memcpy(place + copies_[i].bufferOffset, pixels_[i], (size_t)pixel_bytes_[i]);
}

}  // namespace
