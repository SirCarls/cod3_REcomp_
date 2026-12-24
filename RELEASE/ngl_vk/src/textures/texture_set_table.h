// Further descriptor sets for the textures, for draws that want one read in another way than its own set reads it.
//
// The table has rows, and in each row a set for every texture number. What a row stands for (a filter, an addressing)
// is its owner's matter. A set is allocated when it is first asked for. It counts as pointed while its number still has
// the picture it was pointed at (Texture::picture), so nobody has to tell the table when a texture goes.
#pragma once

#include <stdint.h>

#include "../device/gpu_device.h"
#include "../vulkan_types.h"
#include "picture_sets.h"
#include "texture.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

class TextureSetTable {
public:
    constexpr TextureSetTable(GpuDevice &gpu, PictureSetLayout &layout) : sets_(gpu, layout) {}

    // The table and the pool for all of its sets.
    VkResult make(uint32_t rows);
    // Them and the sets.
    void destroy();
    bool is_made() const { return sets_.is_made(); }

    // The set of a texture number in a row; VK_NULL_HANDLE when it can't be had.
    VkDescriptorSet set(uint32_t row, uint32_t number);

    // Whether that set gives the shaders this texture, and making it do so. No frame may be using the set.
    bool is_pointed(uint32_t row, uint32_t number, const Texture &texture) const;
    void point(uint32_t row, uint32_t number, const Texture &texture, VkSampler sampler);
    // The set, or every one, has to be pointed again (at another sampler) before it is used.
    void point_again(uint32_t row, uint32_t number) { entry(row, number).picture = 0; }
    void point_all_again();

private:
    struct Entry {
        VkDescriptorSet set = VK_NULL_HANDLE;
        uint64_t picture = 0;       // the texture's, when the set was pointed; 0: not pointed
    };

    static constexpr uint32_t NUMBERS = MAX_TEXTURES + 1;

    Entry &entry(uint32_t row, uint32_t number) const { return entries_[row * NUMBERS + number]; }

    PictureSets sets_;
    Entry *entries_ = nullptr;      // row by row
    uint32_t rows_ = 0;
};

}  // namespace
