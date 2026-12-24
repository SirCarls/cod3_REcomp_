/* Part of ngl_vk.cpp (included there, in order): what a game calls for the anisotropy of draws that tell its own
 * sampling. How textures are read is the classes Samplers, DrawFilters, DrawAddressing, DrawSampling and Anisotropy
 * (../textures/) since step 5. */

/* [rexglue-native thread2] 2026-12-01 weapon-p1: see ngl_vk.h */
void ngl_vk_set_anisotropy_floor(float most)
{
    renderer.draw_sampling.set_least_anisotropy(most);
}

float ngl_vk_anisotropy_most(void)
{
    return renderer.gpu.device() && renderer.gpu.features().anisotropy ? renderer.gpu.highest_anisotropy() : 1.0f;
}
