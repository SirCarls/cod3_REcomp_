/* Part of ngl_vk.cpp (included there, in order): which build of the mesh shaders a pipeline is made with. The rest
 * of this part (making buffers and images, choosing the GPU, the command buffer) is the classes GpuDevice
 * (../device/gpu_device.h) and FrameCommands (../device/frame_commands.h) since step 3b. */

/* The mesh pipelines' vertex shader module, as the builds in use ask (0 when made) */
static int make_mesh_vertex(VkShaderModule *module)
{
    return loose_positions_built ? renderer.gpu.make_shader(mesh_loose_vert_spirv, sizeof mesh_loose_vert_spirv, module)
                                 : renderer.gpu.make_shader(mesh_vert_spirv, sizeof mesh_vert_spirv, module);
}

/* mesh.frag's build for a pipeline: MESH_FABRIC (the fabric's sets), MESH_FOUR_SETS, MESH_COVERAGE (MSAA's
 * cut-outs' coverage), each with the probe while it is built in (0 when made) */
enum { MESH_FABRIC, MESH_FOUR_SETS, MESH_COVERAGE };
static int make_mesh_fragment(int build, VkShaderModule *module)
{
    if (build == MESH_COVERAGE)
        return renderer.pixel_probe.in_use()
                   ? renderer.gpu.make_shader(mesh_msaa_zprobe_frag_spirv, sizeof mesh_msaa_zprobe_frag_spirv, module)
                   : renderer.gpu.make_shader(mesh_msaa_frag_spirv, sizeof mesh_msaa_frag_spirv, module);
    if (build == MESH_FOUR_SETS)
        return renderer.pixel_probe.in_use()
                   ? renderer.gpu.make_shader(mesh_four_sets_zprobe_frag_spirv, sizeof mesh_four_sets_zprobe_frag_spirv,
                                              module)
                   : renderer.gpu.make_shader(mesh_four_sets_frag_spirv, sizeof mesh_four_sets_frag_spirv, module);
    return renderer.pixel_probe.in_use() ? renderer.gpu.make_shader(mesh_zprobe_frag_spirv, sizeof mesh_zprobe_frag_spirv, module)
                        : renderer.gpu.make_shader(mesh_frag_spirv, sizeof mesh_frag_spirv, module);
}
