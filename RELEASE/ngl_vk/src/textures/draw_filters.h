// The filter a draw can choose for its textures (ngl_vk_mesh_draw's filter field): the nearest texel, or the four
// around the point blended, both in the nearest level.
//
// [acct2-bro] 2026-11-28 bro1128 F5. Made at the first draw that chooses one, so a game that never does pays nothing.
// The player's choice goes first: with anisotropic filtering on, every texture is read through its own set.
#pragma once

#include <stdint.h>

#include "../device/gpu_device.h"
#include "../vulkan_types.h"
#include "ngl_vk.h"
#include "picture_sets.h"
#include "samplers.h"
#include "texture_set_table.h"
#include "texture_store.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

class DrawFilters {
public:
    constexpr DrawFilters(GpuDevice &gpu, PictureSetLayout &layout, Samplers &samplers, TextureStore &textures)
        : gpu_(gpu), samplers_(samplers), textures_(textures), sets_(gpu, layout) {}
    // At ngl_vk_shutdown, with the GPU idle and the device still there.
    void destroy();

    // The set to read a texture through for a draw's filter field; the texture's own set for a field that chooses
    // none, and for a cube.
    VkDescriptorSet set_for(uint32_t texture, uint32_t filter);

private:
    enum Filter : uint32_t { NEAREST, BILINEAR, FILTERS };

    bool is_ready();
    int make();

    GpuDevice &gpu_;
    Samplers &samplers_;
    TextureStore &textures_;

    VkSampler sampler_[FILTERS] = {};
    TextureSetTable sets_;          // a row for each filter
    bool failed_ = false;
};

}  // namespace
