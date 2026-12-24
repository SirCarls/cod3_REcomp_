#include "draw_sampling.h"

#include <stdio.h>

#include <new>

#include "../ngl_vk_functions.h"
#include "samplers.h"

namespace {

// NGL_VK_ANISO_* for a number of samples (less than 2: none).
uint32_t anisotropy_code(float samples)
{
    return samples >= 16.0f  ? NGL_VK_ANISO_16
           : samples >= 8.0f ? NGL_VK_ANISO_8
           : samples >= 4.0f ? NGL_VK_ANISO_4
           : samples >= 2.0f ? NGL_VK_ANISO_2
                             : NGL_VK_ANISO_NONE;
}

void DrawSampling::set_least_anisotropy(float samples)
{
    least_anisotropy_ = samples > 1.0f ? samples : 1.0f;
    if (!gpu_.device())
        least_chosen_before_start_ = true;
}

VkDescriptorSet DrawSampling::set_for(uint32_t texture, uint32_t sampling, uint32_t address_code,
                                      bool may_have_border, VkDescriptorSet otherwise_set)
{
    if (!(sampling & NGL_VK_SAMPLING_TOLD))
        return addressing_.set_for(texture, address_code, may_have_border, otherwise_set);
    const Texture *const flat = textures_.flat_with_picture(texture);

    if (!flat || !is_ready())
        return otherwise_set;
    const Way way = way_of(sampling, address_code, may_have_border, *flat);
    const uint32_t slot = slot_for(texture, way);

    if (slot == SLOTS)
        return otherwise_set;
    if (!point(slot, texture, *flat, way)) {
        slot_of(texture, slot).way = 0;
        return otherwise_set;
    }
    slot_of(texture, slot).last_used = commands_.frame_being_built();
    return sets_.set(slot, texture);
}

DrawSampling::Way DrawSampling::way_of(uint32_t sampling, uint32_t address_code, bool may_have_border,
                                       const Texture &texture) const
{
    Way way;

    way.past_the_edge = address_code == NGL_VK_ADDRESS_WRAP                        ? REPEATED
                        : address_code == NGL_VK_ADDRESS_BORDER && may_have_border ? BORDER
                                                                                   : EDGE_TEXEL;
    way.nearest_level = (sampling & NGL_VK_SAMPLING_MIP_NEAREST) != 0;
    way.nearest_texel = (sampling & NGL_VK_SAMPLING_NEAREST) != 0;
    // the game's anisotropy, raised to the player's least, never lowered; none without smaller levels
    way.anisotropy = (sampling >> NGL_VK_SAMPLING_ANISO_SHIFT) & 7u;
    if (way.anisotropy > NGL_VK_ANISO_16)
        way.anisotropy = NGL_VK_ANISO_16;
    if (anisotropy_code(least_anisotropy_) > way.anisotropy)
        way.anisotropy = anisotropy_code(least_anisotropy_);
    if (!texture.has_smaller_levels || !gpu_.features().anisotropy)
        way.anisotropy = NGL_VK_ANISO_NONE;
    return way;
}

// The texture's slot for this way: the one that has it, else a free one, else the one used longest ago, but not one
// that this frame has used. SLOTS when there is none (said once).
uint32_t DrawSampling::slot_for(uint32_t texture, const Way &way)
{
    const uint64_t frame = commands_.frame_being_built();
    const uint8_t wanted = (uint8_t)(way.number() + 1);
    uint32_t chosen = SLOTS;

    for (uint32_t slot = 0; slot < SLOTS; slot++)
        if (slot_of(texture, slot).way == wanted)
            return slot;
    for (uint32_t slot = 0; slot < SLOTS; slot++) {
        const Slot &candidate = slot_of(texture, slot);

        if (candidate.way && candidate.last_used >= frame)
            continue;
        if (chosen == SLOTS || !candidate.way ||
            (slot_of(texture, chosen).way && candidate.last_used < slot_of(texture, chosen).last_used))
            chosen = slot;
    }
    if (chosen == SLOTS) {
        if (!said_no_slot_)
            fprintf(stderr, "[ngl_vk] weapon-p1: texture %u drawn with more than %u filters in one frame: the "
                    "rest as before (said once)\n", texture, SLOTS);
        said_no_slot_ = true;
        return SLOTS;
    }
    slot_of(texture, chosen).way = wanted;
    sets_.point_again(chosen, texture);
    return chosen;
}

// The slot's set gives the shaders this texture in this way; false when it can't.
bool DrawSampling::point(uint32_t slot, uint32_t number, const Texture &texture, const Way &way)
{
    if (!sets_.set(slot, number))
        return false;
    if (sets_.is_pointed(slot, number, texture))
        return true;
    const VkSampler sampler = sampler_for(way);

    if (!sampler)
        return false;
    sets_.point(slot, number, texture, sampler);
    return true;
}

// Made when it is first used; VK_NULL_HANDLE when it can't be.
VkSampler DrawSampling::sampler_for(const Way &way)
{
    VkSampler &sampler = samplers_[way.number()];
    SamplerKind kind;

    if (sampler)
        return sampler;
    kind.texels = way.nearest_texel ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
    kind.levels = way.nearest_level ? VK_SAMPLER_MIPMAP_MODE_NEAREST : VK_SAMPLER_MIPMAP_MODE_LINEAR;
    kind.past_the_edge = way.past_the_edge == REPEATED ? VK_SAMPLER_ADDRESS_MODE_REPEAT
                         : way.past_the_edge == BORDER ? VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER
                                                       : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    if (way.anisotropy != NGL_VK_ANISO_NONE) {
        const float asked = (float)(1u << way.anisotropy);

        kind.anisotropy = asked < highest_anisotropy_ ? asked : highest_anisotropy_;
    }
    make_sampler(gpu_, kind, &sampler);
    return sampler;
}

// Made when it is first needed; false when it can't be (said once).
bool DrawSampling::is_ready()
{
    if (!sets_.is_made() && !failed_ && !make()) {
        failed_ = true;
        fprintf(stderr, "[ngl_vk] weapon-p1: the draws' own sampling couldn't be made: every texture as before\n");
    }
    return !failed_;
}

bool DrawSampling::make()
{
    slots_ = new (std::nothrow) Slot[(MAX_TEXTURES + 1) * SLOTS];
    if (!slots_ || sets_.make(SLOTS) != VK_SUCCESS)
        return false;
    highest_anisotropy_ = gpu_.highest_anisotropy();
    fprintf(stderr, "[ngl_vk] weapon-p1: the draws' own sampling is made (anisotropy %s, at most %g)\n",
            gpu_.features().anisotropy ? "on" : "not on the device", (double)highest_anisotropy_);
    return true;
}

void DrawSampling::destroy()
{
    sets_.destroy();
    for (VkSampler &sampler : samplers_) {
        vkDestroySampler(gpu_.device(), sampler, nullptr);
        sampler = VK_NULL_HANDLE;
    }
    delete[] slots_;
    slots_ = nullptr;
    highest_anisotropy_ = 0.0f;
    failed_ = false;
    said_no_slot_ = false;
}

}  // namespace
