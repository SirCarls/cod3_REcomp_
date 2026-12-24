/* Part of ngl_vk.cpp (included there, in order; lines 3856-3933 of the one-file version): settings a game chooses before or between frames (anisotropy, MSAA, scale). */

void ngl_vk_set_geometry_on_gpu(int on)
{
    renderer.geometry.keep_in_host_memory(!on);
}

/* [acct2-bro] 2026-11-12: see ngl_vk.h */
void ngl_vk_set_anisotropy(float most, int borrowed_device_has_it)
{
    renderer.anisotropy.choose(most, borrowed_device_has_it != 0);
}

float ngl_vk_anisotropy(void)
{
    return renderer.samplers.anisotropy();
}

/* [rexglue-native thread2] 2026-12-01 aniso-live: see ngl_vk.h */
void ngl_vk_set_anisotropy_live(float most)
{
    renderer.anisotropy.change(most);
}

/* [acct2-bro] 2026-11-12 rn61a: see ngl_vk.h */
void ngl_vk_set_shown_scale(uint32_t scale)
{
    shown_scale = scale < 1u ? 1u : scale > 4u ? 4u : scale;
}

/* [acct2-bro] 2026-11-22 rn113: see ngl_vk.h */
void ngl_vk_set_msaa(uint32_t samples)
{
    msaa_wanted = samples >= 8u ? 8u : samples >= 4u ? 4u : samples >= 2u ? 2u : 1u;
}

uint32_t ngl_vk_msaa(void)
{
    return vk.msaa_samples > 1u ? vk.msaa_samples : 1u;
}

/* [acct2-bro] 2026-11-22 rn114: see ngl_vk.h */
void ngl_vk_set_effect_count(int on, int precise_on_borrowed_device)
{
    effect_count_wanted = on != 0;
    effect_precise_on_borrowed_device = precise_on_borrowed_device != 0;
}

int ngl_vk_effect_count(uint64_t *samples, uint64_t *screen)
{
    const uint64_t count = __atomic_load_n(&vk.effect_count, __ATOMIC_ACQUIRE);

    if (!count || !samples || !screen)
        return 0;
    *samples = count & 0xFFFFFFFFull;
    *screen = count >> 32;
    return 1;
}

uint64_t ngl_vk_take_staging(uint64_t *flushes)
{
    return renderer.geometry.take_counts(flushes);
}
