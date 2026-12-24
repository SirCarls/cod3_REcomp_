#include "draw_addressing.h"

#include <stdio.h>

#include "../ngl_vk_functions.h"
#include "../vulkan_check.h"

namespace {

VkDescriptorSet DrawAddressing::set_for(uint32_t texture, uint32_t code, bool may_have_border,
                                        VkDescriptorSet otherwise_set)
{
    const bool border = code == NGL_VK_ADDRESS_BORDER && may_have_border;
    const Texture *const flat = textures_.flat_with_picture(texture);

    if ((code != NGL_VK_ADDRESS_WRAP && !border) || !flat || !is_ready())
        return otherwise_set;
    const Addressing row = border ? BORDER : REPEAT;
    const VkDescriptorSet set = sets_.set(row, texture);

    if (!set)
        return otherwise_set;
    if (!sets_.is_pointed(row, texture, *flat)) {
        const VkSampler anisotropic = flat->has_smaller_levels ? anisotropic_.of[row] : VK_NULL_HANDLE;

        sets_.point(row, texture, *flat, anisotropic ? anisotropic : plain_[row]);
    }
    return set;
}

VkSamplerAddressMode DrawAddressing::mode_of(uint32_t addressing)
{
    return addressing == REPEAT ? VK_SAMPLER_ADDRESS_MODE_REPEAT : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
}

// Made when it is first needed; false when it can't be (said once).
bool DrawAddressing::is_ready()
{
    if (!sets_.is_made() && !failed_ && make()) {
        failed_ = true;
        fprintf(stderr, "[ngl_vk] the draws' own texture addressing couldn't be made: every texture as before\n");
    }
    return !failed_;
}

int DrawAddressing::make()
{
    for (uint32_t addressing = 0; addressing < ADDRESSINGS; addressing++) {
        SamplerKind kind;

        kind.past_the_edge = mode_of(addressing);
        CHECK(make_sampler(gpu_, kind, &plain_[addressing]));
        if (!samplers_.anisotropic())
            continue;
        kind.anisotropy = samplers_.anisotropy();
        CHECK(make_sampler(gpu_, kind, &anisotropic_.of[addressing]));
    }
    CHECK(sets_.make(ADDRESSINGS));
    fprintf(stderr, "[ngl_vk] the draws' own texture addressing (repeat, transparent border) is made\n");
    return 0;
}

void DrawAddressing::destroy()
{
    sets_.destroy();
    for (uint32_t addressing = 0; addressing < ADDRESSINGS; addressing++) {
        vkDestroySampler(gpu_.device(), plain_[addressing], nullptr);
        vkDestroySampler(gpu_.device(), anisotropic_.of[addressing], nullptr);
        plain_[addressing] = VK_NULL_HANDLE;
    }
    anisotropic_ = AnisotropicSamplers();
    failed_ = false;
}

VkResult DrawAddressing::make_anisotropic(float anisotropy, AnisotropicSamplers *made) const
{
    VkResult result = VK_SUCCESS;

    for (uint32_t addressing = 0; addressing < ADDRESSINGS && result == VK_SUCCESS; addressing++) {
        SamplerKind kind;

        kind.past_the_edge = mode_of(addressing);
        kind.anisotropy = anisotropy;
        result = make_sampler(gpu_, kind, &made->of[addressing]);
    }
    return result;
}

DrawAddressing::AnisotropicSamplers DrawAddressing::exchange_anisotropic(const AnisotropicSamplers &samplers)
{
    const AnisotropicSamplers old = anisotropic_;

    anisotropic_ = samplers;
    sets_.point_all_again();
    return old;
}

}  // namespace
