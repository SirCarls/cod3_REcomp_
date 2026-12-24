/* Part of ngl_vk.cpp (included there, in order): what a game calls to switch on the F1 debug probe, which reports why a
 * device was lost. It is the classes DeviceLossProbe (../probes/device_loss_probe.h) and GrassTwin
 * (../probes/grass_twin.h) since step 4. */

void ngl_vk_set_f1_probe(uint32_t switches, uint32_t grass_draw_limit)
{
    if (renderer.gpu.device())  /* (after the start the instance and device are made: only the next start takes it) */
        return;
    renderer.device_loss_probe.set_switches(switches);
    renderer.grass_twin.set_most_patches(grass_draw_limit);
    if (switches)
        fprintf(stderr, "[ngl_vk] F1 probe: switches 0x%03x, grass draws a view %u (0: all)\n", switches,
                grass_draw_limit);
}
