/* Part of ngl_vk.c (included there, in order; lines 3740-3855 of the one-file version): vertex and index memory on the GPU and the copies into it. */

/* 3D meshes: corners as 8 floats (position, texture and lightmap coordinates, color), triangle lists of 16-bit
 * indices, depth-tested and depth-written, both faces drawn (the game's culling isn't known yet), not blended; and a
 * second pipeline the same but blended by the pixel's alpha and not writing depth, for NGL_VK_ALPHA_BLEND, with two
 * more like it for effects: added (NGL_VK_BLEND_ADD) and taken away (NGL_VK_BLEND_SUBTRACT). Sets 0,
 * 1 and 2 are textures' (the quads' layout): the base texture, the lightmap (or a mixed draw's second texture) and a
 * mixed draw's third; set 3 the sun's shadow (make_shadow). Push constants: the world-view-projection, the fog and
 * the light (push_mesh_draw). One more pipeline draws shadow casters into the shadow map: the same vertex shader,
 * shaders/shadow.frag (depth only, alpha-tested), the shadow pass, a slope-scaled depth bias. */
/* side220: the corners and indices in the GPU's own memory, and the staging buffer that fills them; 0 when made (else
 * nothing is left made, and they go in memory the host sees, as before). */
static int make_geometry_on_gpu(void)
{
    if (make_device_buffer((VkDeviceSize)MESH_CORNERS * CORNER_FLOATS * sizeof(float),
                           VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, &vk.mesh_corners, &vk.mesh_corner_memory) == 0 &&
        make_device_buffer((VkDeviceSize)MESH_INDICES * sizeof(uint16_t), VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
                           &vk.mesh_indices, &vk.mesh_index_memory) == 0 &&
        make_host_buffer(2 * STAGING_HALF, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, &vk.staging, &vk.staging_memory,
                         (void **)&vk.staging_data) == 0) {
        vk.geometry_on_gpu = 1;
        return 0;
    }
    fprintf(stderr, "[ngl_vk] the meshes' corners don't fit in the GPU's own memory: kept where the host sees them\n");
    if (vk.staging_memory)
        vkUnmapMemory(vk.device, vk.staging_memory);
    vkDestroyBuffer(vk.device, vk.staging, NULL);
    vkFreeMemory(vk.device, vk.staging_memory, NULL);
    vkDestroyBuffer(vk.device, vk.mesh_corners, NULL);
    vkDestroyBuffer(vk.device, vk.mesh_indices, NULL);
    vkFreeMemory(vk.device, vk.mesh_corner_memory, NULL);
    vkFreeMemory(vk.device, vk.mesh_index_memory, NULL);
    vk.staging = vk.mesh_corners = vk.mesh_indices = VK_NULL_HANDLE;
    vk.staging_memory = vk.mesh_corner_memory = vk.mesh_index_memory = VK_NULL_HANDLE;
    vk.staging_data = NULL;
    return -1;
}

/* side220: records the copies waiting in this frame's half of the staging buffer, then a barrier so the draws after
 * them read what was copied; the next frame's copies go in the other half (free: its frame is done, finish_frame). */
static void record_staged_copies(VkCommandBuffer commands)
{
    VkMemoryBarrier copied = { VK_STRUCTURE_TYPE_MEMORY_BARRIER };

    if (!vk.copy_count[0] && !vk.copy_count[1])
        return;
    if (vk.copy_count[0])
        vkCmdCopyBuffer(commands, vk.staging, vk.mesh_corners, vk.copy_count[0], vk.copies[0]);
    if (vk.copy_count[1])
        vkCmdCopyBuffer(commands, vk.staging, vk.mesh_indices, vk.copy_count[1], vk.copies[1]);
    copied.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    copied.dstAccessMask = VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_INDEX_READ_BIT;
    vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_VERTEX_INPUT_BIT, 0, 1, &copied, 0,
                         NULL, 0, NULL);
    vk.copy_count[0] = vk.copy_count[1] = 0;
    vk.staged = 0;
    vk.staging_half ^= 1u;
}

static VkResult submit_to_queue(const VkSubmitInfo *submit, VkFence fence);
static void finish_frame(void);

/* side220: the copies waiting, made now and waited for (this frame's half is full, or a copy list is). */
static int flush_staged(void)
{
    VkCommandBufferBeginInfo begin = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    VkSubmitInfo submit = { VK_STRUCTURE_TYPE_SUBMIT_INFO };

    finish_frame();     /* the draws' command buffer and fence are free */
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    if (vkResetFences(vk.device, 1, &vk.done) != VK_SUCCESS || vkResetCommandBuffer(vk.commands, 0) != VK_SUCCESS ||
        vkBeginCommandBuffer(vk.commands, &begin) != VK_SUCCESS)
        return -1;
    record_staged_copies(vk.commands);
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &vk.commands;
    if (vkEndCommandBuffer(vk.commands) != VK_SUCCESS || submit_to_queue(&submit, vk.done) != VK_SUCCESS ||
        vkWaitForFences(vk.device, 1, &vk.done, VK_TRUE, WAIT_NS) != VK_SUCCESS)
        return -1;
    vk.staging_flushes++;
    return 0;
}

/* side220: size bytes for the GPU's corners (into 0) or indices (1) at offset, through this frame's staging half. */
static int stage(uint32_t into, VkDeviceSize offset, const void *data, VkDeviceSize size)
{
    const uint8_t *from = (const uint8_t *)data;

    while (size) {
        VkDeviceSize room = STAGING_HALF - vk.staged, n, at;
        VkBufferCopy *last;

        if (!room || vk.copy_count[into] == MAX_STAGED_COPIES) {
            if (flush_staged())
                return -1;
            continue;
        }
        n = size < room ? size : room;
        at = (VkDeviceSize)vk.staging_half * STAGING_HALF + vk.staged;
        memcpy(vk.staging_data + at, from, (size_t)n);
        last = vk.copy_count[into] ? &vk.copies[into][vk.copy_count[into] - 1] : NULL;
        if (last && last->srcOffset + last->size == at && last->dstOffset + last->size == offset) {
            last->size += n;    /* runs on from the last copy in both buffers */
        } else {
            vk.copies[into][vk.copy_count[into]].srcOffset = at;
            vk.copies[into][vk.copy_count[into]].dstOffset = offset;
            vk.copies[into][vk.copy_count[into]].size = n;
            vk.copy_count[into]++;
        }
        vk.staged += n;
        vk.staged_bytes += n;
        from += n;
        offset += n;
        size -= n;
    }
    return 0;
}
