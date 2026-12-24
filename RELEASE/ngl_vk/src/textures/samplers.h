// How the shaders read a texture between its texels, between its levels and past its edge.
//
// Most is read through the one plain sampler. With anisotropic filtering on (Anisotropy), the textures that have
// smaller levels are read through a second one. A draw can also ask for a reading of its own: DrawFilters,
// DrawAddressing and DrawSampling make their samplers with make_sampler() too.
#pragma once

#include "../device/gpu_device.h"
#include "../vulkan_types.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

// One way to read a texture. As it stands: linear, the texture's own levels blended as the consoles' GPUs do, and the
// edge's texels repeated past it.
struct SamplerKind {
    VkFilter texels = VK_FILTER_LINEAR;
    VkSamplerMipmapMode levels = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    VkSamplerAddressMode past_the_edge = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;     // (a border is transparent black)
    float anisotropy = 0.0f;    // the most samples taken along a slope; 0: no anisotropic filtering
};

// *made is VK_NULL_HANDLE when it can't be made.
VkResult make_sampler(const GpuDevice &gpu, const SamplerKind &kind, VkSampler *made);

class Samplers {
public:
    constexpr explicit Samplers(GpuDevice &gpu) : gpu_(gpu) {}

    // The plain sampler, and the anisotropic one when the game asks for that and the device can. most_asked: the most
    // samples the game wants along a slope (1: no anisotropic filtering). 0, or -1 (said on stderr).
    int make(float most_asked);
    void destroy();

    VkSampler plain() const { return plain_; }
    VkSampler anisotropic() const { return anisotropic_; }      // VK_NULL_HANDLE: anisotropic filtering is off
    VkSampler for_texture(bool has_smaller_levels) const
    {
        return has_smaller_levels && anisotropic_ ? anisotropic_ : plain_;
    }

    // The most samples taken along a slope; 1 when anisotropic filtering is off.
    float anisotropy() const { return anisotropic_ ? anisotropy_ : 1.0f; }
    // What asking for this many gives: as many as the GPU can, 0 for no anisotropic filtering.
    float anisotropy_for(float most_asked) const;

    // (For Anisotropy) Puts another anisotropic sampler in place, or none, and gives the old one.
    VkSampler exchange_anisotropic(VkSampler sampler, float anisotropy);

private:
    GpuDevice &gpu_;
    VkSampler plain_ = VK_NULL_HANDLE;
    VkSampler anisotropic_ = VK_NULL_HANDLE;
    float anisotropy_ = 0.0f;       // of anisotropic_
};

}  // namespace
