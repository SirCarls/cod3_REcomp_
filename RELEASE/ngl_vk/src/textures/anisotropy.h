// Anisotropic filtering as the player chooses it: a texture with smaller levels that is seen at a slope is read with
// several samples along the slope, so it stays sharp farther away.
//
// [acct2-bro] 2026-11-12: chosen before the start (ngl_vk_set_anisotropy), the choice is only kept here; the start
// makes the samplers for it (Samplers::make()).
//
// [rexglue-native thread2] 2026-12-01 aniso-live: it can also change while a game runs (ngl_vk_set_anisotropy_live).
// That is done at the start of a frame, before anything is recorded, by apply_change(). Two things hold anisotropic
// samplers and get new ones there: the textures' own sets (Samplers, TextureStore), and the sets of draws with an
// addressing of their own (DrawAddressing). DrawFilters steps aside while anisotropic filtering is on, DrawSampling has
// a rule of its own, and everything else is read through the plain sampler.
#pragma once

#include <stdint.h>

#include "../device/frame_commands.h"
#include "../device/gpu_device.h"
#include "../vulkan_types.h"
#include "draw_addressing.h"
#include "samplers.h"
#include "texture_store.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

class Anisotropy {
public:
    constexpr Anisotropy(GpuDevice &gpu, FrameCommands &commands, Samplers &samplers, TextureStore &textures,
                         DrawAddressing &addressing)
        : gpu_(gpu), commands_(commands), samplers_(samplers), textures_(textures), addressing_(addressing) {}

    // Before the start. most_samples: along a slope; 1 or less: no anisotropic filtering. The choice stays after
    // ngl_vk_shutdown.
    void choose(float most_samples, bool borrowed_device_has_it);
    // The same while the game runs: the next frame that starts has it.
    void change(float most_samples);

    float chosen() const { return chosen_; }        // 1: none
    bool borrowed_device_has_it() const { return borrowed_device_has_it_; }

    // At the start of a frame, with the last one finished and nothing recorded yet.
    void apply_change();

private:
    struct NewSamplers {
        VkSampler plain_edge = VK_NULL_HANDLE;
        DrawAddressing::AnisotropicSamplers addressed;
    };

    static float at_least_one(float samples) { return samples > 1.0f ? samples : 1.0f; }

    bool gpu_is_done();
    bool make_samplers(float samples, NewSamplers *made) const;
    void destroy_samplers(const NewSamplers &samplers) const;

    GpuDevice &gpu_;
    FrameCommands &commands_;
    Samplers &samplers_;
    TextureStore &textures_;
    DrawAddressing &addressing_;

    float chosen_ = 1.0f;
    bool borrowed_device_has_it_ = false;

    bool change_pending_ = false;
    uint64_t changed_after_frame_ = 0;      // the frames submitted when the change came
    uint32_t starts_with_gpu_busy_ = 0;     // since then
};

}  // namespace
