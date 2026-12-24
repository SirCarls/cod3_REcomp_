// What a draw can choose for its textures past their edge (ngl_vk_mesh_draw's address field): the texture repeated, or
// a transparent black border.
//
// [acct2-bro] 2026-11-29 audit C11. Made at the first draw that chooses one, so a game that never does pays nothing.
// Otherwise these textures are read as their own sets read them: linear, their levels blended, and through an
// anisotropic sampler when they have smaller levels and that filtering is on. Anisotropy exchanges those samplers when
// the player changes it.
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

class DrawAddressing {
public:
    constexpr DrawAddressing(GpuDevice &gpu, PictureSetLayout &layout, Samplers &samplers, TextureStore &textures)
        : gpu_(gpu), samplers_(samplers), textures_(textures), sets_(gpu, layout) {}
    // At ngl_vk_shutdown, with the GPU idle and the device still there.
    void destroy();

    // The set to read a texture through for a draw's address code (NGL_VK_ADDRESS_*); otherwise_set for a code that
    // chooses nothing here, and for a cube. Only the base texture may have a border.
    VkDescriptorSet set_for(uint32_t texture, uint32_t code, bool may_have_border, VkDescriptorSet otherwise_set);

    // ----- For Anisotropy

    enum Addressing : uint32_t { REPEAT, BORDER, ADDRESSINGS };
    struct AnisotropicSamplers {
        VkSampler of[ADDRESSINGS] = {};
    };

    // Whether there is anything to exchange: a draw has chosen an addressing.
    bool is_made() const { return sets_.is_made(); }
    // *made has those that could be made, whatever the result.
    VkResult make_anisotropic(float anisotropy, AnisotropicSamplers *made) const;
    // Puts these in place (none: anisotropic filtering is off) and gives the old ones. Every set is pointed again at
    // its next use. No frame may be on its way.
    AnisotropicSamplers exchange_anisotropic(const AnisotropicSamplers &samplers);

private:
    static VkSamplerAddressMode mode_of(uint32_t addressing);

    bool is_ready();
    int make();

    GpuDevice &gpu_;
    Samplers &samplers_;
    TextureStore &textures_;

    VkSampler plain_[ADDRESSINGS] = {};
    AnisotropicSamplers anisotropic_;
    TextureSetTable sets_;          // a row for each addressing
    bool failed_ = false;
};

}  // namespace
