#include "samplers.h"

#include "../ngl_vk_functions.h"
#include "../vulkan_check.h"

namespace {

VkResult make_sampler(const GpuDevice &gpu, const SamplerKind &kind, VkSampler *made)
{
    VkSamplerCreateInfo info = { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };

    info.magFilter = kind.texels;
    info.minFilter = kind.texels;
    info.mipmapMode = kind.levels;
    info.maxLod = VK_LOD_CLAMP_NONE;
    info.addressModeU = kind.past_the_edge;
    info.addressModeV = kind.past_the_edge;
    info.addressModeW = kind.past_the_edge;
    info.borderColor = VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;     // Direct3D's border color 0
    info.anisotropyEnable = kind.anisotropy > 0.0f;
    info.maxAnisotropy = kind.anisotropy;
    *made = VK_NULL_HANDLE;
    const VkResult result = vkCreateSampler(gpu.device(), &info, nullptr, made);

    if (result != VK_SUCCESS)
        *made = VK_NULL_HANDLE;
    return result;
}

int Samplers::make(float most_asked)
{
    SamplerKind kind;

    CHECK(make_sampler(gpu_, kind, &plain_));
    kind.anisotropy = anisotropy_for(most_asked);   // [acct2-bro] 2026-11-12: ngl_vk_set_anisotropy
    if (kind.anisotropy > 0.0f)
        CHECK(make_sampler(gpu_, kind, &anisotropic_));
    anisotropy_ = kind.anisotropy;
    return 0;
}

void Samplers::destroy()
{
    vkDestroySampler(gpu_.device(), plain_, nullptr);
    vkDestroySampler(gpu_.device(), anisotropic_, nullptr);
    plain_ = anisotropic_ = VK_NULL_HANDLE;
    anisotropy_ = 0.0f;
}

float Samplers::anisotropy_for(float most_asked) const
{
    if (!gpu_.features().anisotropy || most_asked <= 1.0f)
        return 0.0f;
    const float highest = gpu_.highest_anisotropy();
    const float most = most_asked < highest ? most_asked : highest;

    return most > 1.0f ? most : 1.0f;
}

VkSampler Samplers::exchange_anisotropic(VkSampler sampler, float anisotropy)
{
    const VkSampler old = anisotropic_;

    anisotropic_ = sampler;
    anisotropy_ = anisotropy;
    return old;
}

}  // namespace
