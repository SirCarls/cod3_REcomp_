/* Part of ngl_vk.cpp (included there, in order): what a game calls to read depth back at chosen points. It is the class
 * DepthProbe (../probes/depth_probe.h) since step 4. */

uint64_t ngl_vk_probe_depth(const float (*points)[2], uint32_t count)
{
    return renderer.depth_probe.ask(points, count, renderer.commands.frame_being_built());
}

uint32_t ngl_vk_probe_results(float *depths, uint32_t max, uint64_t *frame)
{
    return renderer.depth_probe.results(depths, max, frame);
}
