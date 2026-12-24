/* Part of ngl_vk.cpp (included there, in order; lines 5029-5207 of the one-file version): what a game calls to make
 * meshes and to give them back. (Their numbers and room: the classes in ../meshes/ since step 7.) */

uint32_t ngl_vk_mesh(const float *corners, uint32_t corner_count, const uint16_t *indices, uint32_t index_count)
{
    return renderer.meshes.make(corners, corner_count, indices, index_count);
}

void ngl_vk_mesh_free(uint32_t mesh)
{
    renderer.meshes.give_back(mesh);
}

void ngl_vk_mesh_pool(struct ngl_vk_mesh_counts *out)
{
    if (out)
        renderer.meshes.report(out);
}

uint32_t ngl_vk_frame_corners(const float *corners, uint32_t corner_count)
{
    return renderer.frame_corners.add(corners, corner_count);
}

static int inverted(const float m[16], double out[16]);
