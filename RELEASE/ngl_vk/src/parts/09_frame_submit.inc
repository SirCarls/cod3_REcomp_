/* Part of ngl_vk.cpp (included there, in order): how long the CPU waited for the GPU, and how long the GPU worked.
 * The queue, the device, the wait itself and what is done when a submitted frame is finished are the classes GpuDevice,
 * FrameCommands and LastFrame (../device/) since steps 3b and 5. */

uint64_t ngl_vk_take_gpu_wait(uint32_t *waits)
{
    return renderer.commands.take_waited_time(waits);
}

void ngl_vk_take_gpu_times(struct ngl_vk_gpu_times *times)
{
    *times = renderer.commands.take_gpu_times();
}

const char *ngl_vk_gpu_part_name(enum ngl_vk_gpu_part part)
{
    switch (part) {
    case NGL_VK_GPU_UPLOADS:        return "uploads";
    case NGL_VK_GPU_SHADOW_MAPS:    return "shadow maps";
    case NGL_VK_GPU_SOLID_SCENE:    return "solid scene";
    case NGL_VK_GPU_DEPTH_COPY:     return "depth copy";
    case NGL_VK_GPU_SEE_THROUGH:    return "see-through";
    case NGL_VK_GPU_EFFECT_LAYER:   return "effect layer";
    case NGL_VK_GPU_DEPTH_OF_FIELD: return "depth of field";
    case NGL_VK_GPU_POST_EFFECTS:   return "post effects";
    case NGL_VK_GPU_QUADS:          return "2D quads";
    case NGL_VK_GPU_PRESENT:        return "present";
    case NGL_VK_GPU_PARTS:          break;
    }
    return "";
}
