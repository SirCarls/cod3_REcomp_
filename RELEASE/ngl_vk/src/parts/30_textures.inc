/* Part of ngl_vk.c (included there, in order; lines 8078-8782 of the one-file version): textures: making, uploading, rewriting, cube maps, forgetting. */

void ngl_vk_texture_free(uint32_t texture)
{
    if (!vk.device || texture < 2 || texture > vk.texture_count || pool.state[texture] != POOL_LIVE ||
        !vk.textures[texture].image) {
        pool.counts.free_ignored++;
        return;
    }
    pool.state[texture] = POOL_WAITING;
    pool.freed_at[texture] = vk.frames_done + 1;
    pool.used[texture] = 0;
    pool.waiting[pool.waiting_count++] = texture;
    pool.counts.freed++;
}

void ngl_vk_texture_used(uint32_t texture)
{
    if (texture && texture <= vk.texture_count && pool.state[texture] == POOL_LIVE)
        pool.used[texture] = vk.frames_done + 1;
}

void ngl_vk_set_texture_reuse(ngl_vk_texture_reused_fn reused, void *user)
{
    pool.reused = reused;
    pool.reused_user = user;
    if (reused && vk.device && !vk.recording && !vk.low_frame_open)
        pool_make_grey();
}

void ngl_vk_texture_pool(struct ngl_vk_texture_counts *out)
{
    if (!out)
        return;
    *out = pool.counts;
    out->room = MAX_TEXTURES;
    out->highest = vk.texture_count;
    out->waiting = pool.waiting_count;
    out->made = vk.texture_count - pool.free_count;
    out->bytes = pool.bytes_held;
}

uint32_t ngl_vk_texture(const void *pixels, uint32_t width, uint32_t height)
{
    return ngl_vk_texture_levels(&pixels, 1, width, height);
}

/* [rexglue-native] 2026-11-09: records the new textures waiting in this half (batched textures): each one's levels from
 * the staging buffer into its image, then into the layout the draws sample it in. Called at the start of a draw's
 * commands, before any draw. The next textures go in the other half (free: its frame is done, finish_frame). */
static void record_texture_uploads(void)
{
    uint32_t i;

    if (!vk.pending_count)
        return;
    for (i = 0; i < vk.pending_count; i++) {
        VkImage image = vk.textures[vk.pending[i].texture].image;
        uint32_t level_count = vk.pending[i].level_count;

        levels_barrier(image, level_count, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
                       VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
        vkCmdCopyBufferToImage(vk.commands, vk.texture_staging, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                               level_count, vk.pending[i].copies);
        levels_barrier(image, level_count, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                       VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT,
                       VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                       VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
    }
    vk.pending_count = 0;
    vk.texture_staged = 0;
    vk.texture_staging_half ^= 1u;
}

/* [rexglue-native] 2026-11-09: the new textures waiting, copied in now and waited for (this frame's half is full, or
 * its list is), as flush_staged does for the meshes. */
static int flush_textures(void)
{
    VkCommandBufferBeginInfo begin = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    VkSubmitInfo submit = { VK_STRUCTURE_TYPE_SUBMIT_INFO };

    finish_frame();     /* the draws' command buffer and fence are free */
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    if (vkResetFences(vk.device, 1, &vk.done) != VK_SUCCESS || vkResetCommandBuffer(vk.commands, 0) != VK_SUCCESS ||
        vkBeginCommandBuffer(vk.commands, &begin) != VK_SUCCESS)
        return -1;
    record_texture_uploads();
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &vk.commands;
    if (vkEndCommandBuffer(vk.commands) != VK_SUCCESS || submit_to_queue(&submit, vk.done) != VK_SUCCESS ||
        vkWaitForFences(vk.device, 1, &vk.done, VK_TRUE, WAIT_NS) != VK_SUCCESS)
        return -1;
    vk.texture_flushes++;
    return 0;
}

/* [rexglue-native] 2026-11-09: texture n's levels (bytes in all, laid out as copy[] says) into this frame's half of
 * the textures' staging buffer, to be copied in at the start of the next draw (record_texture_uploads). */
static int stage_texture(uint32_t n, const void *const *levels, uint32_t level_count, const VkBufferImageCopy *copy,
                         VkDeviceSize bytes)
{
    VkDeviceSize at;
    uint32_t level;

    if ((vk.texture_staged + bytes > TEXTURE_STAGING_HALF || vk.pending_count == MAX_PENDING_TEXTURES) &&
        flush_textures())
        return -1;
    at = (VkDeviceSize)vk.texture_staging_half * TEXTURE_STAGING_HALF + vk.texture_staged;
    for (level = 0; level < level_count; level++) {
        memcpy(vk.texture_staging_data + at + copy[level].bufferOffset, levels[level],
               (size_t)copy[level].imageExtent.width * copy[level].imageExtent.height * BYTES_PER_PIXEL);
        vk.pending[vk.pending_count].copies[level] = copy[level];
        vk.pending[vk.pending_count].copies[level].bufferOffset += at;
    }
    vk.pending[vk.pending_count].texture = n;
    vk.pending[vk.pending_count].level_count = level_count;
    vk.pending_count++;
    vk.texture_staged += (bytes + 15u) & ~(VkDeviceSize)15u;   /* the next one's start 16-byte aligned */
    vk.batched_textures++;
    return 0;
}

int ngl_vk_set_batched_textures(int on)
{
    if (!on) {
        vk.batch_textures = 0;  /* any still waiting are recorded at the next draw all the same */
        return 0;
    }
    if (!vk.device)
        return -1;
    if (!vk.texture_staging_data &&
        make_host_buffer(2 * TEXTURE_STAGING_HALF, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, &vk.texture_staging,
                         &vk.texture_staging_memory, (void **)&vk.texture_staging_data)) {
        fprintf(stderr, "[ngl_vk] no room for the textures' staging buffer: each texture is copied in on its own\n");
        if (vk.texture_staging_memory)
            vkFreeMemory(vk.device, vk.texture_staging_memory, NULL);
        vkDestroyBuffer(vk.device, vk.texture_staging, NULL);
        vk.texture_staging = VK_NULL_HANDLE;
        vk.texture_staging_memory = VK_NULL_HANDLE;
        vk.texture_staging_data = NULL;
        return -1;
    }
    vk.batch_textures = 1;
    return 0;
}

uint64_t ngl_vk_take_texture_uploads(uint64_t *flushes)
{
    uint64_t batched = vk.batched_textures;

    if (flushes)
        *flushes = vk.texture_flushes;
    vk.batched_textures = 0;
    vk.texture_flushes = 0;
    return batched;
}

/* [acct2-bro] 2026-11-28 pools1128: default path unchanged (PROOF.md 1.4): no free/reuse call, numbers as before */
uint32_t ngl_vk_texture_levels(const void *const *levels, uint32_t level_count, uint32_t width, uint32_t height)
{
    VkCommandBufferBeginInfo begin = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    VkSubmitInfo submit = { VK_STRUCTURE_TYPE_SUBMIT_INFO };
    VkDescriptorSetAllocateInfo set_info = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
    VkWriteDescriptorSet write = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
    VkDescriptorImageInfo image_info;
    VkBufferImageCopy copy[MAX_TEXTURE_LEVELS];
    VkBuffer staging = VK_NULL_HANDLE;
    VkDeviceMemory staging_memory = VK_NULL_HANDLE;
    void *staging_pixels = NULL;
    VkDeviceSize bytes = 0;
    uint32_t n, level, most = 1;
    int failed = 0, batched;

    if (!vk.device || !levels || !levels[0] || !level_count || !width || !height || pool_full())
        return POOL_REFUSE();   /* [acct2-bro] 2026-11-28 pools1128: counted; pool_full as == MAX_TEXTURES before */
    while (most < MAX_TEXTURE_LEVELS && ((width >> most) || (height >> most)))
        most++;                                         /* down to 1 x 1 */
    if (level_count > most)
        level_count = most;
    for (level = 0; level < level_count; level++) {     /* level i: max(1, width >> i) x max(1, height >> i) */
        uint32_t w = width >> level ? width >> level : 1, h = height >> level ? height >> level : 1;

        if (!levels[level]) {                           /* the levels given stop here */
            level_count = level;
            break;
        }
        memset(&copy[level], 0, sizeof copy[level]);
        copy[level].bufferOffset = bytes;
        copy[level].imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        copy[level].imageSubresource.mipLevel = level;
        copy[level].imageSubresource.layerCount = 1;
        copy[level].imageExtent.width = w;
        copy[level].imageExtent.height = h;
        copy[level].imageExtent.depth = 1;
        bytes += (VkDeviceSize)w * h * BYTES_PER_PIXEL;
    }
    /* [rexglue-native] 2026-11-09: batched (ngl_vk_set_batched_textures): staged for the next draw, below, with no
     * wait; else copied in and waited for now */
    batched = vk.batch_textures && vk.texture_staging_data && bytes <= TEXTURE_STAGING_HALF && !vk.low_frame_open;
    if (!batched)
        finish_frame();     /* its upload reuses the draws' command buffer and fence */
    n = pool_number();      /* [acct2-bro] 2026-11-28 pools1128: vk.texture_count + 1 unless one was given back */
    if (!n)
        return POOL_REFUSE();
    if (make_image(width, height, level_count, PICTURE_FORMAT,
                   VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, &vk.textures[n].image,
                   &vk.textures[n].memory, &vk.textures[n].view) ||
        (!batched &&
         make_host_buffer(bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, &staging, &staging_memory, &staging_pixels)))
        failed = 1;
    if (!failed && !batched) {
        for (level = 0; level < level_count; level++)
            memcpy((uint8_t *)staging_pixels + copy[level].bufferOffset, levels[level],
                   (size_t)copy[level].imageExtent.width * copy[level].imageExtent.height * BYTES_PER_PIXEL);
        begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        submit.commandBufferCount = 1;
        submit.pCommandBuffers = &vk.commands;
        failed = vkResetFences(vk.device, 1, &vk.done) != VK_SUCCESS ||
                 vkResetCommandBuffer(vk.commands, 0) != VK_SUCCESS ||
                 vkBeginCommandBuffer(vk.commands, &begin) != VK_SUCCESS;
    }
    if (!failed && !batched) {
        levels_barrier(vk.textures[n].image, level_count, VK_IMAGE_LAYOUT_UNDEFINED,
                       VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT,
                       VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
        vkCmdCopyBufferToImage(vk.commands, staging, vk.textures[n].image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                               level_count, copy);
        levels_barrier(vk.textures[n].image, level_count, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                       VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT,
                       VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                       VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
        failed = vkEndCommandBuffer(vk.commands) != VK_SUCCESS ||
                 submit_to_queue(&submit, vk.done) != VK_SUCCESS ||
                 vkWaitForFences(vk.device, 1, &vk.done, VK_TRUE, WAIT_NS) != VK_SUCCESS;
    }
    /* [acct2-bro 2026-11-08] a number given out again after ngl_vk_forget keeps its set (the pool can't free one) */
    if (!failed && !vk.textures[n].set) {
        set_info.descriptorPool = vk.descriptor_pool;
        set_info.descriptorSetCount = 1;
        set_info.pSetLayouts = &vk.set_layout;
        failed = vkAllocateDescriptorSets(vk.device, &set_info, &vk.textures[n].set) != VK_SUCCESS;
    }
    if (!failed) {
        image_info.sampler = vk.sampler;
        if (level_count > 1 && vk.aniso_sampler)    /* [acct2-bro] 2026-11-12: ngl_vk_set_anisotropy */
            image_info.sampler = vk.aniso_sampler;
        addresses.mipped[n] = level_count > 1;      /* [acct2-bro] 2026-11-29 C11: as this set chooses */
        image_info.imageView = vk.textures[n].view;
        image_info.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        write.dstSet = vk.textures[n].set;
        write.dstBinding = 0;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        write.pImageInfo = &image_info;
        vkUpdateDescriptorSets(vk.device, 1, &write, 0, NULL);
    }
    /* [rexglue-native] 2026-11-09: last, so a texture that failed above leaves nothing waiting for its image */
    if (!failed && batched)
        failed = stage_texture(n, levels, level_count, copy, bytes) != 0;
    if (staging_memory)
        vkUnmapMemory(vk.device, staging_memory);
    vkDestroyBuffer(vk.device, staging, NULL);
    vkFreeMemory(vk.device, staging_memory, NULL);
    if (failed) {
        VkDescriptorSet set = vk.textures[n].set;   /* kept for the next texture with this number */

        vkDestroyImageView(vk.device, vk.textures[n].view, NULL);
        vkDestroyImage(vk.device, vk.textures[n].image, NULL);
        vkFreeMemory(vk.device, vk.textures[n].memory, NULL);
        memset(&vk.textures[n], 0, sizeof vk.textures[n]);
        vk.textures[n].set = set;
        fprintf(stderr, "[ngl_vk] a %ux%u texture couldn't be made\n", width, height);
        pool_give_back(n);      /* [acct2-bro] 2026-11-28 pools1128 */
        return POOL_REFUSE();
    }
    vk.textures[n].cube = 0;    /* [rexglue-native] rn34: the number may have been a cube's before ngl_vk_forget */
    if (n > vk.texture_count)   /* [acct2-bro] 2026-11-28 pools1128: a given-back number is below it */
        vk.texture_count = n;
    pool_made(n);
    return n;
}

/* [acct2-bro] 2026-11-23 c3camo v2: see ngl_vk.h */
void ngl_vk_set_block_textures(int on, int borrowed_device_has_it)
{
    block_textures_asked = on != 0;
    block_textures_on_borrowed_device = borrowed_device_has_it != 0;
}

int ngl_vk_block_textures(void)
{
    return vk.device && vk.block_textures;
}

/* [acct2-bro] 2026-11-23 c3camo v2: stage_texture for block levels: texture n's levels, sizes[i] bytes each, laid out
 * as copy[] says (each level's offset a multiple of its block's bytes, 8 or 16), into this frame's half of the staging
 * buffer */
static int stage_blocks(uint32_t n, const void *const *levels, uint32_t level_count, const VkBufferImageCopy *copy,
                        const VkDeviceSize *sizes, VkDeviceSize bytes)
{
    VkDeviceSize at;
    uint32_t level;

    if ((vk.texture_staged + bytes > TEXTURE_STAGING_HALF || vk.pending_count == MAX_PENDING_TEXTURES) &&
        flush_textures())
        return -1;
    at = (VkDeviceSize)vk.texture_staging_half * TEXTURE_STAGING_HALF + vk.texture_staged;
    for (level = 0; level < level_count; level++) {
        memcpy(vk.texture_staging_data + at + copy[level].bufferOffset, levels[level], (size_t)sizes[level]);
        vk.pending[vk.pending_count].copies[level] = copy[level];
        vk.pending[vk.pending_count].copies[level].bufferOffset += at;
    }
    vk.pending[vk.pending_count].texture = n;
    vk.pending[vk.pending_count].level_count = level_count;
    vk.pending_count++;
    vk.texture_staged += (bytes + 15u) & ~(VkDeviceSize)15u;   /* the next one's start 16-byte aligned */
    vk.batched_textures++;
    return 0;
}

/* [camoconv-1221] 2026-12-22: the Vulkan format of an NGL_VK_BLOCKS_* number and the bytes in one of its 4 x 4 texel
 * blocks; VK_FORMAT_UNDEFINED (and no bytes) for a number that is none of them. BC1 is read with its one-bit alpha,
 * as Direct3D reads it and as the game's CPU decoder does. */
static VkFormat block_format(uint32_t format, uint32_t *block_bytes)
{
    switch (format) {
    case NGL_VK_BLOCKS_BC1:
        *block_bytes = 8;
        return VK_FORMAT_BC1_RGBA_UNORM_BLOCK;
    case NGL_VK_BLOCKS_BC2:
        *block_bytes = 16;
        return VK_FORMAT_BC2_UNORM_BLOCK;
    case NGL_VK_BLOCKS_BC3:
        *block_bytes = 16;
        return VK_FORMAT_BC3_UNORM_BLOCK;
    case NGL_VK_BLOCKS_BC7:
        *block_bytes = 16;
        return VK_FORMAT_BC7_UNORM_BLOCK;
    default:
        *block_bytes = 0;
        return VK_FORMAT_UNDEFINED;
    }
}

/* [acct2-bro] 2026-11-23 c3camo v2: see ngl_vk.h. ngl_vk_texture_levels' steps with a block format: the levels'
 * sizes in blocks, an image of that block format, the same copies, barriers, descriptor set and sampler.
 * [camoconv-1221] 2026-12-22: BC1, BC2 and BC3 as well as BC7 (block_format). Starting with block textures asked the
 * GPU about BC7 only (vk.block_textures), so an older format is asked about here, when a texture of it is made. */
/* [acct2-bro] 2026-11-28 pools1128: default path unchanged (PROOF.md 1.4): no free/reuse call, numbers as before */
uint32_t ngl_vk_texture_blocks(uint32_t format, const void *const *levels, uint32_t level_count, uint32_t width,
                               uint32_t height)
{
    VkCommandBufferBeginInfo begin = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    VkSubmitInfo submit = { VK_STRUCTURE_TYPE_SUBMIT_INFO };
    VkDescriptorSetAllocateInfo set_info = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
    VkWriteDescriptorSet write = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
    VkDescriptorImageInfo image_info;
    VkBufferImageCopy copy[MAX_TEXTURE_LEVELS];
    VkDeviceSize sizes[MAX_TEXTURE_LEVELS];
    VkBuffer staging = VK_NULL_HANDLE;
    VkDeviceMemory staging_memory = VK_NULL_HANDLE;
    void *staging_pixels = NULL;
    VkDeviceSize bytes = 0;
    uint32_t n, level, most = 1, block_bytes = 0;
    VkFormat image_format = block_format(format, &block_bytes);
    int failed = 0, batched;

    if (image_format == VK_FORMAT_UNDEFINED || !vk.device || !vk.block_textures ||
        (format != NGL_VK_BLOCKS_BC7 && !block_format_sampled(image_format)) || !levels || !levels[0] || !level_count ||
        !width || !height || pool_full())
        return POOL_REFUSE();   /* [acct2-bro] 2026-11-28 pools1128: counted; pool_full as == MAX_TEXTURES before */
    while (most < MAX_TEXTURE_LEVELS && ((width >> most) || (height >> most)))
        most++;                                         /* down to 1 x 1 */
    if (level_count > most)
        level_count = most;
    for (level = 0; level < level_count; level++) {     /* level i: max(1, width >> i) x max(1, height >> i) texels */
        uint32_t w = width >> level ? width >> level : 1, h = height >> level ? height >> level : 1;

        if (!levels[level]) {                           /* the levels given stop here */
            level_count = level;
            break;
        }
        memset(&copy[level], 0, sizeof copy[level]);
        copy[level].bufferOffset = bytes;               /* whole blocks before it: a multiple of block_bytes */
        copy[level].imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        copy[level].imageSubresource.mipLevel = level;
        copy[level].imageSubresource.layerCount = 1;
        copy[level].imageExtent.width = w;              /* the level's own size: the copy reaches its edges */
        copy[level].imageExtent.height = h;
        copy[level].imageExtent.depth = 1;
        sizes[level] = (VkDeviceSize)((w + 3u) / 4u) * ((h + 3u) / 4u) * block_bytes;
        bytes += sizes[level];
    }
    batched = vk.batch_textures && vk.texture_staging_data && bytes <= TEXTURE_STAGING_HALF && !vk.low_frame_open;
    if (!batched)
        finish_frame();     /* its upload reuses the draws' command buffer and fence */
    n = pool_number();      /* [acct2-bro] 2026-11-28 pools1128: vk.texture_count + 1 unless one was given back */
    if (!n)
        return POOL_REFUSE();
    if (make_image(width, height, level_count, image_format,
                   VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, &vk.textures[n].image,
                   &vk.textures[n].memory, &vk.textures[n].view) ||
        (!batched &&
         make_host_buffer(bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, &staging, &staging_memory, &staging_pixels)))
        failed = 1;
    if (!failed && !batched) {
        for (level = 0; level < level_count; level++)
            memcpy((uint8_t *)staging_pixels + copy[level].bufferOffset, levels[level], (size_t)sizes[level]);
        begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        submit.commandBufferCount = 1;
        submit.pCommandBuffers = &vk.commands;
        failed = vkResetFences(vk.device, 1, &vk.done) != VK_SUCCESS ||
                 vkResetCommandBuffer(vk.commands, 0) != VK_SUCCESS ||
                 vkBeginCommandBuffer(vk.commands, &begin) != VK_SUCCESS;
    }
    if (!failed && !batched) {
        levels_barrier(vk.textures[n].image, level_count, VK_IMAGE_LAYOUT_UNDEFINED,
                       VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT,
                       VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
        vkCmdCopyBufferToImage(vk.commands, staging, vk.textures[n].image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                               level_count, copy);
        levels_barrier(vk.textures[n].image, level_count, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                       VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT,
                       VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                       VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
        failed = vkEndCommandBuffer(vk.commands) != VK_SUCCESS ||
                 submit_to_queue(&submit, vk.done) != VK_SUCCESS ||
                 vkWaitForFences(vk.device, 1, &vk.done, VK_TRUE, WAIT_NS) != VK_SUCCESS;
    }
    if (!failed && !vk.textures[n].set) {               /* a number given out again keeps its set */
        set_info.descriptorPool = vk.descriptor_pool;
        set_info.descriptorSetCount = 1;
        set_info.pSetLayouts = &vk.set_layout;
        failed = vkAllocateDescriptorSets(vk.device, &set_info, &vk.textures[n].set) != VK_SUCCESS;
    }
    if (!failed) {
        image_info.sampler = vk.sampler;
        if (level_count > 1 && vk.aniso_sampler)
            image_info.sampler = vk.aniso_sampler;
        addresses.mipped[n] = level_count > 1;      /* [acct2-bro] 2026-11-29 C11: as this set chooses */
        image_info.imageView = vk.textures[n].view;
        image_info.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        write.dstSet = vk.textures[n].set;
        write.dstBinding = 0;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        write.pImageInfo = &image_info;
        vkUpdateDescriptorSets(vk.device, 1, &write, 0, NULL);
    }
    if (!failed && batched)                             /* last: a failure above leaves nothing waiting */
        failed = stage_blocks(n, levels, level_count, copy, sizes, bytes) != 0;
    if (staging_memory)
        vkUnmapMemory(vk.device, staging_memory);
    vkDestroyBuffer(vk.device, staging, NULL);
    vkFreeMemory(vk.device, staging_memory, NULL);
    if (failed) {
        VkDescriptorSet set = vk.textures[n].set;       /* kept for the next texture with this number */

        vkDestroyImageView(vk.device, vk.textures[n].view, NULL);
        vkDestroyImage(vk.device, vk.textures[n].image, NULL);
        vkFreeMemory(vk.device, vk.textures[n].memory, NULL);
        memset(&vk.textures[n], 0, sizeof vk.textures[n]);
        vk.textures[n].set = set;
        fprintf(stderr, "[ngl_vk] a %ux%u block texture (format %u) couldn't be made\n", width, height, format);
        pool_give_back(n);      /* [acct2-bro] 2026-11-28 pools1128 */
        return POOL_REFUSE();
    }
    vk.textures[n].cube = 0;
    if (n > vk.texture_count)   /* [acct2-bro] 2026-11-28 pools1128: a given-back number is below it */
        vk.texture_count = n;
    pool_made(n);
    return n;
}

/* [waw-decomp] 2026-11-10: new pixels for a texture made earlier (ngl_vk.h ngl_vk_texture_rewrite): its one level
 * written whole. With batched textures it waits in the staging buffer like a new texture's pixels and is copied in at
 * the start of the next draw, in the order asked (so after the texture's own first copy, when that still waits);
 * else it is copied in and waited for now. The image's old pixels are given up first (its layout taken as undefined),
 * which is sound because the whole level is written. */
int ngl_vk_texture_rewrite(uint32_t texture, const void *pixels, uint32_t width, uint32_t height)
{
    VkCommandBufferBeginInfo begin = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    VkSubmitInfo submit = { VK_STRUCTURE_TYPE_SUBMIT_INFO };
    VkBufferImageCopy copy;
    VkBuffer staging = VK_NULL_HANDLE;
    VkDeviceMemory staging_memory = VK_NULL_HANDLE;
    void *staging_pixels = NULL;
    VkDeviceSize bytes = (VkDeviceSize)width * height * BYTES_PER_PIXEL;
    VkImage image;
    int failed;

    if (!vk.device || !pixels || !width || !height || !texture || texture > vk.texture_count ||
        vk.textures[texture].cube || !vk.textures[texture].image)
        return -1;
    image = vk.textures[texture].image;
    memset(&copy, 0, sizeof copy);
    copy.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    copy.imageSubresource.layerCount = 1;
    copy.imageExtent.width = width;
    copy.imageExtent.height = height;
    copy.imageExtent.depth = 1;
    if (vk.batch_textures && vk.texture_staging_data && bytes <= TEXTURE_STAGING_HALF && !vk.low_frame_open)
        return stage_texture(texture, &pixels, 1, &copy, bytes) ? -1 : 0;
    finish_frame();     /* the copy reuses the draws' command buffer and fence */
    failed = make_host_buffer(bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, &staging, &staging_memory, &staging_pixels) != 0;
    if (!failed) {
        memcpy(staging_pixels, pixels, (size_t)bytes);
        begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        submit.commandBufferCount = 1;
        submit.pCommandBuffers = &vk.commands;
        failed = vkResetFences(vk.device, 1, &vk.done) != VK_SUCCESS ||
                 vkResetCommandBuffer(vk.commands, 0) != VK_SUCCESS ||
                 vkBeginCommandBuffer(vk.commands, &begin) != VK_SUCCESS;
    }
    if (!failed) {
        levels_barrier(image, 1, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
                       VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
        vkCmdCopyBufferToImage(vk.commands, staging, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
        levels_barrier(image, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                       VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                       VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
        failed = vkEndCommandBuffer(vk.commands) != VK_SUCCESS || submit_to_queue(&submit, vk.done) != VK_SUCCESS ||
                 vkWaitForFences(vk.device, 1, &vk.done, VK_TRUE, WAIT_NS) != VK_SUCCESS;
    }
    if (staging_memory)
        vkUnmapMemory(vk.device, staging_memory);
    vkDestroyBuffer(vk.device, staging, NULL);
    vkFreeMemory(vk.device, staging_memory, NULL);
    return failed ? -1 : 0;
}

/* [rexglue-native] 2026-11-09 rn34: a cube texture (ngl_vk.h), copied in and waited for now (never batched: a level
 * has a few), with a descriptor set of the textures' one-sampler layout whose view is a cube. */
/* [acct2-bro] 2026-11-28 pools1128: default path unchanged (PROOF.md 1.4): no free/reuse call, numbers as before */
uint32_t ngl_vk_texture_cube(const void *const *faces, uint32_t level_count, uint32_t size)
{
    VkCommandBufferBeginInfo begin = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    VkSubmitInfo submit = { VK_STRUCTURE_TYPE_SUBMIT_INFO };
    VkDescriptorSetAllocateInfo set_info = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
    VkWriteDescriptorSet write = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
    VkDescriptorImageInfo image_info;
    VkBufferImageCopy copy[6 * MAX_TEXTURE_LEVELS];
    VkBuffer staging = VK_NULL_HANDLE;
    VkDeviceMemory staging_memory = VK_NULL_HANDLE;
    void *staging_pixels = NULL;
    VkDeviceSize bytes = 0;
    uint32_t n, level, face, copies = 0, most = 1;
    int failed = 0;

    if (!vk.device || !faces || !level_count || !size || pool_full())
        return POOL_REFUSE();   /* [acct2-bro] 2026-11-28 pools1128: counted; pool_full as == MAX_TEXTURES before */
    for (face = 0; face < 6; face++)
        if (!faces[face])
            return POOL_REFUSE();
    while (most < MAX_TEXTURE_LEVELS && (size >> most))
        most++;                                         /* down to 1 x 1 */
    if (level_count > most)
        level_count = most;
    for (level = 0; level < level_count; level++) {     /* level i: max(1, size >> i) on a side, six faces */
        uint32_t side = size >> level ? size >> level : 1, given = 0;

        while (given < 6 && faces[6 * level + given])
            given++;
        if (given < 6) {                                /* the levels given stop here */
            level_count = level;
            break;
        }
        for (face = 0; face < 6; face++) {
            VkBufferImageCopy *c = &copy[copies++];

            memset(c, 0, sizeof *c);
            c->bufferOffset = bytes;
            c->imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            c->imageSubresource.mipLevel = level;
            c->imageSubresource.baseArrayLayer = face;
            c->imageSubresource.layerCount = 1;
            c->imageExtent.width = side;
            c->imageExtent.height = side;
            c->imageExtent.depth = 1;
            bytes += (VkDeviceSize)side * side * BYTES_PER_PIXEL;
        }
    }
    finish_frame();     /* its upload reuses the draws' command buffer and fence */
    n = pool_number();      /* [acct2-bro] 2026-11-28 pools1128: vk.texture_count + 1 unless one was given back */
    if (!n)
        return POOL_REFUSE();
    if (make_image_or_cube(size, size, level_count, 1, PICTURE_FORMAT,
                           VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, &vk.textures[n].image,
                           &vk.textures[n].memory, &vk.textures[n].view) ||
        make_host_buffer(bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, &staging, &staging_memory, &staging_pixels))
        failed = 1;
    if (!failed) {
        for (uint32_t i = 0; i < copies; i++)
            memcpy((uint8_t *)staging_pixels + copy[i].bufferOffset, faces[i],
                   (size_t)copy[i].imageExtent.width * copy[i].imageExtent.height * BYTES_PER_PIXEL);
        begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        submit.commandBufferCount = 1;
        submit.pCommandBuffers = &vk.commands;
        failed = vkResetFences(vk.device, 1, &vk.done) != VK_SUCCESS ||
                 vkResetCommandBuffer(vk.commands, 0) != VK_SUCCESS ||
                 vkBeginCommandBuffer(vk.commands, &begin) != VK_SUCCESS;
    }
    if (!failed) {
        layers_barrier(vk.textures[n].image, level_count, 6, VK_IMAGE_LAYOUT_UNDEFINED,
                       VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT,
                       VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
        vkCmdCopyBufferToImage(vk.commands, staging, vk.textures[n].image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                               copies, copy);
        layers_barrier(vk.textures[n].image, level_count, 6, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                       VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT,
                       VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                       VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
        failed = vkEndCommandBuffer(vk.commands) != VK_SUCCESS ||
                 submit_to_queue(&submit, vk.done) != VK_SUCCESS ||
                 vkWaitForFences(vk.device, 1, &vk.done, VK_TRUE, WAIT_NS) != VK_SUCCESS;
    }
    if (!failed && !vk.textures[n].set) {   /* a number given out again keeps its set, as ngl_vk_texture_levels' */
        set_info.descriptorPool = vk.descriptor_pool;
        set_info.descriptorSetCount = 1;
        set_info.pSetLayouts = &vk.set_layout;
        failed = vkAllocateDescriptorSets(vk.device, &set_info, &vk.textures[n].set) != VK_SUCCESS;
    }
    if (!failed) {
        image_info.sampler = vk.sampler;
        image_info.imageView = vk.textures[n].view;
        image_info.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        write.dstSet = vk.textures[n].set;
        write.dstBinding = 0;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        write.pImageInfo = &image_info;
        vkUpdateDescriptorSets(vk.device, 1, &write, 0, NULL);
    }
    if (staging_memory)
        vkUnmapMemory(vk.device, staging_memory);
    vkDestroyBuffer(vk.device, staging, NULL);
    vkFreeMemory(vk.device, staging_memory, NULL);
    if (failed) {
        VkDescriptorSet set = vk.textures[n].set;   /* kept for the next texture with this number */

        vkDestroyImageView(vk.device, vk.textures[n].view, NULL);
        vkDestroyImage(vk.device, vk.textures[n].image, NULL);
        vkFreeMemory(vk.device, vk.textures[n].memory, NULL);
        memset(&vk.textures[n], 0, sizeof vk.textures[n]);
        vk.textures[n].set = set;
        fprintf(stderr, "[ngl_vk] a %ux%u cube couldn't be made\n", size, size);
        pool_give_back(n);      /* [acct2-bro] 2026-11-28 pools1128 */
        return POOL_REFUSE();
    }
    vk.textures[n].cube = 1;
    if (n > vk.texture_count)   /* [acct2-bro] 2026-11-28 pools1128: a given-back number is below it */
        vk.texture_count = n;
    pool_made(n);
    return n;
}

/* [acct2-bro 2026-11-08] Every texture and mesh forgotten (see ngl_vk.h). The last frame is waited for first, so
 * nothing the GPU may still read is freed. Each texture's descriptor set stays allocated for its number's next use. */
void ngl_vk_forget(void)
{
    uint32_t n;

    if (!vk.device)
        return;
    finish_frame();
    for (n = 1; n <= vk.texture_count; n++) {
        vkDestroyImageView(vk.device, vk.textures[n].view, NULL);
        vkDestroyImage(vk.device, vk.textures[n].image, NULL);
        vkFreeMemory(vk.device, vk.textures[n].memory, NULL);
        vk.textures[n].view = VK_NULL_HANDLE;
        vk.textures[n].image = VK_NULL_HANDLE;
        vk.textures[n].memory = VK_NULL_HANDLE;
        vk.textures[n].cube = 0;    /* [rexglue-native] rn34 */
    }
    vk.texture_count = 0;
    /* [acct2-bro] 2026-11-28 pools1128: every number made again from 1 (images all destroyed above); counts kept */
    memset(pool.used, 0, sizeof pool.used);
    memset(pool.bytes, 0, sizeof pool.bytes);
    memset(pool.state, 0, sizeof pool.state);
    pool.free_count = 0;
    pool.waiting_count = 0;
    pool.bytes_held = 0;
    memset(filters.written, 0, sizeof filters.written);    /* [acct2-bro] 2026-11-28 bro1128 F5: their new views */
    memset(addresses.written, 0, sizeof addresses.written);    /* [acct2-bro] 2026-11-29 C11: the same */
    memset(sampled.written, 0, sizeof sampled.written);    /* [rexglue-native thread2] 2026-12-01 weapon-p1 */
    mesh_pool_forget();     /* [native1201] 2026-12-01 H2c: mesh numbers from 1, all their room (was: the three = 0) */
    /* the copies still waiting were for the meshes just forgotten */
    vk.copy_count[0] = 0;
    vk.copy_count[1] = 0;
    vk.staged = 0;
    /* [rexglue-native] 2026-11-09: and the batched textures still waiting, for the images just freed */
    vk.pending_count = 0;
    vk.texture_staged = 0;
    /* numbers the caller set for this frame, no longer valid */
    vk.grass_blade = 0;
    vk.grass_patch_count = 0;
    vk.grass_extra_count = 0;   /* [rexglue-native thread2] 2026-11-24 split: and the views added */
    vk.lookup_table = 0;
}

/* [cod2-native 2026-11-24] Every mesh forgotten, the textures kept (see ngl_vk.h): ngl_vk_forget without its textures,
 * so a game whose mesh corners run out (Call of Duty 2's world, every minute or two) doesn't decode and upload every
 * texture again. The last frame is waited for first, as there. */
void ngl_vk_forget_meshes(void)
{
    if (!vk.device)
        return;
    finish_frame();
    mesh_pool_forget();     /* [native1201] 2026-12-01 H2c: mesh numbers from 1, all their room (was: the three = 0) */
    /* the copies still waiting were for the meshes just forgotten (the textures' own uploads wait apart, and stay) */
    vk.copy_count[0] = 0;
    vk.copy_count[1] = 0;
    vk.staged = 0;
    /* numbers the caller set for this frame: as ngl_vk_forget, set again each frame */
    vk.grass_patch_count = 0;
    vk.grass_extra_count = 0;   /* [rexglue-native thread2] 2026-11-24 split: and the views added */
}

void ngl_vk_room(uint32_t *textures, uint32_t *texture_room, uint32_t *corners, uint32_t *corner_room)
{
    if (textures)
        *textures = vk.texture_count;
    if (texture_room)
        *texture_room = MAX_TEXTURES;
    if (corners)
        *corners = vk.corners_used;
    if (corner_room)
        *corner_room = MESH_CORNERS - 2 * FRAME_CORNERS;
}

static int make_dof(void);
static int make_tint(void);
static int make_effect_layer(void);     /* [rexglue-native] 2026-11-10 */
static int make_glow(void);             /* [rexglue-native] 2026-11-10 */
static int make_heat(void);             /* [rexglue-native-fx] 2026-11-11 fx1 */
