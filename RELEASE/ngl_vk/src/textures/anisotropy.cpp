#include "anisotropy.h"

#include <stdio.h>

#include "../device/monotonic_clock.h"
#include "../ngl_vk_functions.h"

namespace {

void Anisotropy::choose(float most_samples, bool borrowed_device_has_it)
{
    chosen_ = at_least_one(most_samples);
    borrowed_device_has_it_ = borrowed_device_has_it;
}

void Anisotropy::change(float most_samples)
{
    const float wanted = at_least_one(most_samples);

    if (wanted == chosen_)
        return;
    chosen_ = wanted;
    if (gpu_.device() && !change_pending_) {    // (before the start, the start itself reads chosen())
        change_pending_ = true;
        changed_after_frame_ = commands_.frames_submitted();
        starts_with_gpu_busy_ = 0;
    }
}

// All or nothing: the new samplers are made first, and if one can't be, the old ones stay. The old ones are destroyed
// last, when no set names them any more.
void Anisotropy::apply_change()
{
    if (!change_pending_ || !gpu_.device() || commands_.game_frame_open() || commands_.frame_pending())
        return;
    const uint64_t started = monotonic_clock_ns();

    if (!gpu_is_done())
        return;     // the next frame's start asks again
    change_pending_ = false;
    const float before = samplers_.anisotropy();
    const float samples = samplers_.anisotropy_for(chosen_);        // (0: none)
    NewSamplers made;

    if (samples == (samplers_.anisotropic() ? before : 0.0f))
        return;     // the samplers in use already give it
    if (!make_samplers(samples, &made)) {
        fprintf(stderr, "[ngl_vk] aniso-live: anisotropic filtering %g couldn't be made: %g stays\n", (double)samples,
                (double)before);
        return;
    }
    NewSamplers old;

    old.plain_edge = samplers_.exchange_anisotropic(made.plain_edge, samples);
    old.addressed = addressing_.exchange_anisotropic(made.addressed);
    const uint32_t sets_pointed = textures_.use_new_sampler();

    destroy_samplers(old);
    fprintf(stderr, "[ngl_vk] aniso-live: anisotropic filtering %g (was %g; 1: none): %llu frames after the change, "
            "%.3f ms, %u texture sets written again\n", (double)samplers_.anisotropy(), (double)before,
            (unsigned long long)(commands_.frames_submitted() - changed_after_frame_),
            (double)(monotonic_clock_ns() - started) / 1e6, sets_pointed);
}

// Every earlier frame's work is done. One frame is in flight at a time, all of it signals one fence, and the last frame
// has just been finished; but that wait may have timed out, so the fence is asked once more. When it has not signalled
// at two frames' starts, the third one waits for it, so the change can't starve at any frame rate.
bool Anisotropy::gpu_is_done()
{
    constexpr uint32_t MOST_BUSY_STARTS = 2;

    // (a wait of 0 ns: vkGetFenceStatus isn't in ngl_vk_functions.h; the depth probe asks the same way)
    if (commands_.wait_for_last_submit(0) != VK_SUCCESS) {
        if (starts_with_gpu_busy_ < MOST_BUSY_STARTS) {
            starts_with_gpu_busy_++;
            return false;
        }
        if (!commands_.frames_submitted())
            return false;       // there is nothing to wait for yet
        if (commands_.wait_for_last_submit(GpuDevice::LONGEST_WAIT_NS) != VK_SUCCESS) {
            fprintf(stderr, "[ngl_vk] aniso-live: the frame's fence didn't signal in %llu s: the change waits\n",
                    GpuDevice::LONGEST_WAIT_NS / 1000000000ull);
            return false;       // (a lost device: F1 says so)
        }
    }
    starts_with_gpu_busy_ = 0;
    return true;
}

// Those for this many samples; none for 0. false: one of them can't be made, and none are left.
bool Anisotropy::make_samplers(float samples, NewSamplers *made) const
{
    SamplerKind kind;

    kind.anisotropy = samples;
    if (samples == 0.0f ||
        (make_sampler(gpu_, kind, &made->plain_edge) == VK_SUCCESS &&
         (!addressing_.is_made() || addressing_.make_anisotropic(samples, &made->addressed) == VK_SUCCESS)))
        return true;
    destroy_samplers(*made);
    return false;
}

void Anisotropy::destroy_samplers(const NewSamplers &samplers) const
{
    vkDestroySampler(gpu_.device(), samplers.plain_edge, nullptr);
    for (const VkSampler sampler : samplers.addressed.of)
        vkDestroySampler(gpu_.device(), sampler, nullptr);
}

}  // namespace
