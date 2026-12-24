/* Part of ngl_vk.c (included there, in order; lines 10062-10226 of the one-file version): reading depth back at chosen points. */

/* ---------------------------------------------------------------------------------------------------------------
 * [rexglue-native thread2] 2026-11-24: depth probes (ngl_vk.h ngl_vk_probe_depth). The texels are copied where
 * copy_soft_depth copies the whole depth (the image already in its transfer layout, after the opaque half, its
 * barriers covering the copy), into a host-cached buffer of two slots: the frame being recorded takes one, the
 * frame on the GPU may hold the other. A slot's depths are read once its frame's fence has signalled: in
 * finish_frame, which waits for it anyway before the next draw records, or in ngl_vk_probe_results when the fence
 * is already signalled (asked without waiting). The depth is D32_SFLOAT (DEPTH_FORMAT), so a texel's copy is the
 * float the depth test compared, 4 bytes, no unpacking. */
enum { PROBE_FREE, PROBE_RECORDED, PROBE_SUBMITTED };

static void probe_free(void)
{
    if (vk.device && vk.probe_memory && vk.probe_mapped)
        vkUnmapMemory(vk.device, vk.probe_memory);
    if (vk.device && vk.probe_buffer)
        vkDestroyBuffer(vk.device, vk.probe_buffer, NULL);
    if (vk.device && vk.probe_memory)
        vkFreeMemory(vk.device, vk.probe_memory, NULL);
    vk.probe_buffer = VK_NULL_HANDLE;
    vk.probe_memory = VK_NULL_HANDLE;
    vk.probe_mapped = NULL;
    vk.probe_slot_state[0] = vk.probe_slot_state[1] = PROBE_FREE;
    vk.probe_count = 0;
}

/* Once a frame's fence has signalled: its slot's depths become the newest results (the older slot first, so the
 * newer one wins if both are in) */
static void probe_publish(void)
{
    int order[2] = { 0, 1 };

    if (!vk.probe_mapped)
        return;
    if (vk.probe_slot_frame[1] < vk.probe_slot_frame[0]) {
        order[0] = 1;
        order[1] = 0;
    }
    for (int k = 0; k < 2; k++) {
        const int slot = order[k];
        const float *texels = vk.probe_mapped + (size_t)slot * NGL_VK_DEPTH_PROBES;

        if (vk.probe_slot_state[slot] != PROBE_SUBMITTED)
            continue;
        for (uint32_t i = 0; i < vk.probe_slot_count[slot]; i++)
            vk.probe_depths[i] = vk.probe_slot_on_target[slot][i] ? texels[i] : -1.0f;
        vk.probe_depth_count = vk.probe_slot_count[slot];
        vk.probe_depth_frame = vk.probe_slot_frame[slot];
        vk.probe_slot_state[slot] = PROBE_FREE;
    }
}

/* In copy_soft_depth (the depth in VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL): this draw's points, placed through the
 * meshes' viewport (view), each texel copied into a free slot. A point's pixel is the one its place falls in, as
 * the rasterizer samples a pixel at its center: (x, y) = the viewport's corner + (ndc x + 1) / 2 x its width and
 * (1 - ndc y) / 2 x its height (Direct3D's y up, the target's rows down, as mesh.vert turns y over). */
static void probe_record(const VkViewport *view)
{
    VkBufferImageCopy regions[NGL_VK_DEPTH_PROBES];
    VkBufferMemoryBarrier to_host = { VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER };
    uint32_t copies = 0, slot;
    void *mapped = NULL;

    if (!vk.probe_count || vk.probe_frame != vk.frames_done + 1)
        return;
    if (!vk.probe_buffer) {
        if (make_host_buffer_cached(2u * NGL_VK_DEPTH_PROBES * sizeof(float), VK_BUFFER_USAGE_TRANSFER_DST_BIT, 1,
                                    &vk.probe_buffer, &vk.probe_memory, &mapped)) {
            fprintf(stderr, "[ngl_vk] no buffer for the depth probes: none are read\n");
            probe_free();
            return;
        }
        vk.probe_mapped = (float *)mapped;
    }
    /* a slot left recorded by a frame that was never submitted is free again; one on the GPU is not */
    for (slot = 0; slot < 2; slot++) {
        if (vk.probe_slot_state[slot] == PROBE_RECORDED)
            vk.probe_slot_state[slot] = PROBE_FREE;
    }
    slot = vk.probe_next_slot;
    if (vk.probe_slot_state[slot] != PROBE_FREE)
        slot ^= 1u;
    if (vk.probe_slot_state[slot] != PROBE_FREE)
        return;     /* (cannot happen: finish_frame publishes before the next draw records) */
    memset(regions, 0, sizeof regions);
    for (uint32_t i = 0; i < vk.probe_count; i++) {
        const float x = view->x + (vk.probe_points[i][0] * 0.5f + 0.5f) * view->width;
        const float y = view->y + (0.5f - vk.probe_points[i][1] * 0.5f) * view->height;
        /* (written this way round, a NaN place is off the target too) */
        const int on = x >= 0.0f && y >= 0.0f && x < (float)vk.width && y < (float)vk.height;

        vk.probe_slot_on_target[slot][i] = (uint8_t)on;
        if (!on)
            continue;
        /* a depth aspect's buffer offset must be a multiple of 4: every float is */
        regions[copies].bufferOffset = ((VkDeviceSize)slot * NGL_VK_DEPTH_PROBES + i) * sizeof(float);
        regions[copies].imageSubresource.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
        regions[copies].imageSubresource.layerCount = 1;
        regions[copies].imageOffset.x = (int32_t)x;
        regions[copies].imageOffset.y = (int32_t)y;
        regions[copies].imageExtent.width = 1;
        regions[copies].imageExtent.height = 1;
        regions[copies].imageExtent.depth = 1;
        copies++;
    }
    if (copies) {
        vkCmdCopyImageToBuffer(vk.commands, vk.depth, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, vk.probe_buffer, copies,
                               regions);
        to_host.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        to_host.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
        to_host.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        to_host.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        to_host.buffer = vk.probe_buffer;
        to_host.offset = (VkDeviceSize)slot * NGL_VK_DEPTH_PROBES * sizeof(float);
        to_host.size = NGL_VK_DEPTH_PROBES * sizeof(float);
        vkCmdPipelineBarrier(vk.commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 0, NULL, 1,
                             &to_host, 0, NULL);
    }
    vk.probe_slot_frame[slot] = vk.probe_frame;
    vk.probe_slot_count[slot] = vk.probe_count;
    vk.probe_slot_state[slot] = PROBE_RECORDED;
    vk.probe_next_slot = slot ^ 1u;
    vk.probe_count = 0;     /* this draw's alone */
}

/* After a frame's commands are submitted (submit_and_show): its recorded slot is on the GPU */
static void probe_submitted(void)
{
    for (int slot = 0; slot < 2; slot++) {
        if (vk.probe_slot_state[slot] == PROBE_RECORDED)
            vk.probe_slot_state[slot] = PROBE_SUBMITTED;
    }
    vk.probe_count = 0;     /* points given for a draw that took none (no meshes) are dropped with it */
}

uint64_t ngl_vk_probe_depth(const float (*points)[2], uint32_t count)
{
    if (!vk.device || !points || !count) {
        vk.probe_count = 0;
        return 0;
    }
    if (count > NGL_VK_DEPTH_PROBES)
        count = NGL_VK_DEPTH_PROBES;
    memcpy(vk.probe_points, points, (size_t)count * sizeof vk.probe_points[0]);
    vk.probe_count = count;
    vk.probe_frame = vk.frames_done + 1;    /* the next draw's (frames_done counts the frames finished) */
    return vk.probe_frame;
}

uint32_t ngl_vk_probe_results(float *depths, uint32_t max, uint64_t *frame)
{
    uint32_t count;

    /* the frame on the GPU, if it is done already: a zero timeout only asks */
    if (vk.device && vk.frame_pending && vk.probe_mapped &&
        (vk.probe_slot_state[0] == PROBE_SUBMITTED || vk.probe_slot_state[1] == PROBE_SUBMITTED) &&
        vkWaitForFences(vk.device, 1, &vk.done, VK_TRUE, 0) == VK_SUCCESS)
        probe_publish();
    count = vk.probe_depth_count < max ? vk.probe_depth_count : max;
    if (depths && count)
        memcpy(depths, vk.probe_depths, (size_t)count * sizeof depths[0]);
    if (frame)
        *frame = vk.probe_depth_frame;
    return depths ? count : 0;
}
