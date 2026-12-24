// How a draw's textures are read when it tells the game's own sampling for each of them (ngl_vk_mesh_draw's sampling
// bytes): the filter between texels and between levels, the anisotropy, and what is past the edge.
//
// [rexglue-native thread2] 2026-12-01 weapon-p1. There are 60 ways to read a texture, each with a sampler that is made
// when it is first used. Every flat texture has a few slots, each with a set for one of the ways it is drawn. A slot is
// given to another way only when no draw of the frame being recorded has used it (the frame before is done: it was
// finished before this one records), so no set changes under a command buffer that uses it.
//
// The player's own choice (ngl_vk_set_anisotropy_floor) can raise the anisotropy the game asks for, never lower it. It
// counts from the next draw on; nothing has to be made again for it.
#pragma once

#include <stdint.h>

#include "../device/frame_commands.h"
#include "../device/gpu_device.h"
#include "../vulkan_types.h"
#include "draw_addressing.h"
#include "ngl_vk.h"
#include "picture_sets.h"
#include "texture_set_table.h"
#include "texture_store.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

class DrawSampling {
public:
    constexpr DrawSampling(GpuDevice &gpu, FrameCommands &commands, PictureSetLayout &layout, TextureStore &textures,
                           DrawAddressing &addressing)
        : gpu_(gpu), commands_(commands), textures_(textures), addressing_(addressing), sets_(gpu, layout) {}
    // At ngl_vk_shutdown, with the GPU idle and the device still there. The player's choice stays.
    void destroy();

    // The player's least anisotropy, in samples; 1 or less: only what the game asks for.
    void set_least_anisotropy(float samples);
    // The player chose it before the start, so the renderer's own device is to have anisotropic filtering on.
    bool wants_anisotropy() const { return least_chosen_before_start_; }

    // The set to read a texture through for a draw's sampling byte (NGL_VK_SAMPLING_*) and address code
    // (NGL_VK_ADDRESS_*). A byte that tells nothing leaves it to the address code alone (DrawAddressing).
    // otherwise_set: for a cube, or when it can't be done. Only the base texture may have a border.
    VkDescriptorSet set_for(uint32_t texture, uint32_t sampling, uint32_t address_code, bool may_have_border,
                            VkDescriptorSet otherwise_set);

private:
    enum PastTheEdge : uint32_t { EDGE_TEXEL, REPEATED, BORDER, PAST_THE_EDGES };
    static constexpr uint32_t ANISOTROPIES = NGL_VK_ANISO_16 + 1;           // none, 2, 4, 8 and 16 samples
    static constexpr uint32_t WAYS = PAST_THE_EDGES * 2 * 2 * ANISOTROPIES;
    static constexpr uint32_t SLOTS = 4;

    // One way of reading a texture that a draw can ask for: what lies past the edge, the filters and the anisotropy.
    struct Way {
        PastTheEdge past_the_edge;
        bool nearest_level, nearest_texel;
        uint32_t anisotropy;        // NGL_VK_ANISO_*

        uint32_t number() const     // 0 to WAYS - 1
        {
            return ((past_the_edge * 2 + nearest_level) * 2 + nearest_texel) * ANISOTROPIES + anisotropy;
        }
    };
    struct Slot {
        uint64_t last_used = 0;     // the frame, as FrameCommands counts
        uint8_t way = 0;            // its number + 1; 0: the slot is free
    };

    Way way_of(uint32_t sampling, uint32_t address_code, bool may_have_border, const Texture &texture) const;
    uint32_t slot_for(uint32_t texture, const Way &way);
    bool point(uint32_t slot, uint32_t number, const Texture &texture, const Way &way);
    VkSampler sampler_for(const Way &way);
    Slot &slot_of(uint32_t texture, uint32_t slot) const { return slots_[texture * SLOTS + slot]; }

    bool is_ready();
    bool make();

    GpuDevice &gpu_;
    FrameCommands &commands_;
    TextureStore &textures_;
    DrawAddressing &addressing_;

    VkSampler samplers_[WAYS] = {};         // by a way's number
    TextureSetTable sets_;                  // a row for each slot
    Slot *slots_ = nullptr;                 // SLOTS for each texture number
    float highest_anisotropy_ = 0.0f;       // the GPU's
    bool failed_ = false, said_no_slot_ = false;

    float least_anisotropy_ = 1.0f;
    bool least_chosen_before_start_ = false;
};

}  // namespace
