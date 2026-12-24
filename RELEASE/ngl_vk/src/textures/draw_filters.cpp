#include "draw_filters.h"

#include <stdio.h>

#include "../ngl_vk_functions.h"
#include "../vulkan_check.h"

namespace {

VkDescriptorSet DrawFilters::set_for(uint32_t texture, uint32_t filter)
{
    const VkDescriptorSet own_set = textures_.set(texture);
    const Texture *const flat = textures_.flat_with_picture(texture);

    if ((filter != NGL_VK_FILTER_POINT && filter != NGL_VK_FILTER_BILINEAR) || !flat || samplers_.anisotropic() ||
        !is_ready())
        return own_set;
    const Filter row = filter == NGL_VK_FILTER_POINT ? NEAREST : BILINEAR;
    const VkDescriptorSet set = sets_.set(row, texture);

    if (!set)
        return own_set;
    if (!sets_.is_pointed(row, texture, *flat))
        sets_.point(row, texture, *flat, sampler_[row]);
    return set;
}

// Made when it is first needed; false when it can't be (said once).
bool DrawFilters::is_ready()
{
    if (!sets_.is_made() && !failed_ && make()) {
        failed_ = true;
        fprintf(stderr, "[ngl_vk] the draws' own texture filters couldn't be made: every texture as before\n");
    }
    return !failed_;
}

int DrawFilters::make()
{
    SamplerKind kind;

    kind.levels = VK_SAMPLER_MIPMAP_MODE_NEAREST;       // Direct3D's MIPFILTER POINT
    for (uint32_t filter = 0; filter < FILTERS; filter++) {
        kind.texels = filter == NEAREST ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
        CHECK(make_sampler(gpu_, kind, &sampler_[filter]));
    }
    CHECK(sets_.make(FILTERS));
    fprintf(stderr, "[ngl_vk] the draws' own texture filters (point, bilinear with the nearest level) are made\n");
    return 0;
}

void DrawFilters::destroy()
{
    sets_.destroy();
    for (VkSampler &sampler : sampler_) {
        vkDestroySampler(gpu_.device(), sampler, nullptr);
        sampler = VK_NULL_HANDLE;
    }
    failed_ = false;
}

}  // namespace
