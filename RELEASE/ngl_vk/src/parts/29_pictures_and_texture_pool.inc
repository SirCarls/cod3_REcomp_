/* Part of ngl_vk.c (included there, in order; lines 7794-8077 of the one-file version): the whole-screen picture, and reuse of freed texture numbers. */

static void free_picture(void)
{
    if (vk.upload_memory)
        vkUnmapMemory(vk.device, vk.upload_memory);
    vkDestroyBuffer(vk.device, vk.upload, NULL);
    vkFreeMemory(vk.device, vk.upload_memory, NULL);
    vkDestroyImageView(vk.device, vk.picture_view, NULL);
    vkDestroyImage(vk.device, vk.picture, NULL);
    vkFreeMemory(vk.device, vk.picture_memory, NULL);
    vk.upload = VK_NULL_HANDLE;
    vk.upload_memory = VK_NULL_HANDLE;
    vk.upload_pixels = NULL;
    vk.picture_view = VK_NULL_HANDLE;
    vk.picture = VK_NULL_HANDLE;
    vk.picture_memory = VK_NULL_HANDLE;
    vk.picture_width = vk.picture_height = 0;
}

/* The sampled image for pictures of this size (made again when the size changes). */
static int make_picture(uint32_t width, uint32_t height)
{
    VkDescriptorImageInfo image_info;
    VkWriteDescriptorSet write = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };

    wait_until_idle();
    free_picture();
    if (make_image(width, height, 1, PICTURE_FORMAT, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                   &vk.picture, &vk.picture_memory, &vk.picture_view) ||
        make_host_buffer((VkDeviceSize)width * height * BYTES_PER_PIXEL, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                         &vk.upload, &vk.upload_memory, &vk.upload_pixels))
        return -1;
    vk.picture_width = width;
    vk.picture_height = height;

    image_info.sampler = vk.sampler;
    image_info.imageView = vk.picture_view;
    image_info.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    write.dstSet = vk.set;
    write.dstBinding = 0;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.pImageInfo = &image_info;
    vkUpdateDescriptorSets(vk.device, 1, &write, 0, NULL);
    return 0;
}

static void image_barrier(VkImage image, VkImageLayout from, VkImageLayout to, VkAccessFlags from_access,
                          VkAccessFlags to_access, VkPipelineStageFlags from_stage, VkPipelineStageFlags to_stage);
static void levels_barrier(VkImage image, uint32_t levels, VkImageLayout from, VkImageLayout to,
                           VkAccessFlags from_access, VkAccessFlags to_access, VkPipelineStageFlags from_stage,
                           VkPipelineStageFlags to_stage);
static void layers_barrier(VkImage image, uint32_t levels, uint32_t layers, VkImageLayout from, VkImageLayout to,
                           VkAccessFlags from_access, VkAccessFlags to_access, VkPipelineStageFlags from_stage,
                           VkPipelineStageFlags to_stage);

/* ---------------------------------------------------------------------------------------------------------------
 * [acct2-bro] 2026-11-28 pools1128: one texture given back (ngl_vk_texture_free) and, for a caller that opts in
 * (ngl_vk_set_texture_reuse), the number of the texture named longest ago given to a new texture when the table is
 * full (ngl_vk.h). A game that calls none of these has nothing on these lists: every number is given out and refused
 * as before. Frames are counted by vk.frames_done (frames submitted): the frame being built is serial frames_done + 1,
 * and only the one before it can still be on the GPU (every frame's commands start with finish_frame). A list built at
 * serial t is submitted as frame t (or t and t + 1: a debug picture, then the frame). So a number given back while
 * frame R is built keeps its image until frames R and R + 1 are both done (pool_collect, at the start of a frame,
 * after its wait), and a texture last named at t is reused without a wait only from serial t + 3 on; its set then
 * names a 1 x 1 grey picture, so a stray draw with a stale number shows grey instead of reading freed memory. */
enum { POOL_LIVE = 0, POOL_WAITING = 1, POOL_FREE = 2 };
static struct {
    uint64_t used[MAX_TEXTURES + 1];        /* the frame serial a caller last named it in (0: never: never reused) */
    uint64_t freed_at[MAX_TEXTURES + 1];    /* the frame serial it was given back in (POOL_WAITING) */
    uint64_t bytes[MAX_TEXTURES + 1];       /* its image's memory */
    uint8_t state[MAX_TEXTURES + 1];
    uint32_t free_numbers[MAX_TEXTURES];    /* POOL_FREE: destroyed, the set naming the grey picture */
    uint32_t free_count;
    uint32_t waiting[MAX_TEXTURES];         /* POOL_WAITING, oldest first */
    uint32_t waiting_count;
    uint64_t bytes_held;
    struct ngl_vk_texture_counts counts;    /* refused, freed, reused, ... (ngl_vk_texture_pool) */
    ngl_vk_texture_reused_fn reused;        /* ngl_vk_set_texture_reuse; NULL: off */
    void *reused_user;
    VkImage grey;
    VkDeviceMemory grey_memory;
    VkImageView grey_view;
} pool;

#define POOL_REFUSE() (pool.counts.refused++, 0u)  /* [acct2-bro] 2026-11-28: a texture call returns 0 */

/* The 1 x 1 grey picture a given-back number's set names. Its clear reuses the draws' command buffer and fence, so it
 * waits for the last frame first (once a session; ngl_vk_set_texture_reuse makes it before any frame needs it). */
static int pool_make_grey(void)
{
    VkCommandBufferBeginInfo begin = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    VkSubmitInfo submit = { VK_STRUCTURE_TYPE_SUBMIT_INFO };
    VkClearColorValue grey = { { 0.5f, 0.5f, 0.5f, 1.0f } };
    VkImageSubresourceRange all = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
    int failed;

    if (pool.grey_view)
        return 0;
    if (!vk.device || vk.low_frame_open)
        return -1;
    finish_frame();
    failed = make_image(1, 1, 1, PICTURE_FORMAT, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                        &pool.grey, &pool.grey_memory, &pool.grey_view) != 0;
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &vk.commands;
    failed = failed || vkResetFences(vk.device, 1, &vk.done) != VK_SUCCESS ||
             vkResetCommandBuffer(vk.commands, 0) != VK_SUCCESS ||
             vkBeginCommandBuffer(vk.commands, &begin) != VK_SUCCESS;
    if (!failed) {
        levels_barrier(pool.grey, 1, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
                       VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
        vkCmdClearColorImage(vk.commands, pool.grey, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &grey, 1, &all);
        levels_barrier(pool.grey, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                       VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                       VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
        failed = vkEndCommandBuffer(vk.commands) != VK_SUCCESS || submit_to_queue(&submit, vk.done) != VK_SUCCESS ||
                 vkWaitForFences(vk.device, 1, &vk.done, VK_TRUE, WAIT_NS) != VK_SUCCESS;
    }
    if (failed) {
        vkDestroyImageView(vk.device, pool.grey_view, NULL);
        vkDestroyImage(vk.device, pool.grey, NULL);
        vkFreeMemory(vk.device, pool.grey_memory, NULL);
        pool.grey_view = VK_NULL_HANDLE;
        pool.grey = VK_NULL_HANDLE;
        pool.grey_memory = VK_NULL_HANDLE;
        fprintf(stderr, "[ngl_vk] the grey picture for given-back textures couldn't be made\n");
        return -1;
    }
    return 0;
}

/* Texture n's set names the grey picture (when there is one). Only while no frame that may read the set is on the
 * GPU or being recorded. */
static void pool_set_grey(uint32_t n)
{
    VkWriteDescriptorSet write = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
    VkDescriptorImageInfo image_info;

    if (!vk.textures[n].set || !pool.grey_view)
        return;
    image_info.sampler = vk.sampler;
    image_info.imageView = pool.grey_view;
    image_info.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    write.dstSet = vk.textures[n].set;
    write.dstBinding = 0;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.pImageInfo = &image_info;
    vkUpdateDescriptorSets(vk.device, 1, &write, 0, NULL);
}

/* Texture n's image, view and memory destroyed (its set kept, naming the grey picture), and any upload of it still
 * waiting dropped. Only while no frame that may read it is on the GPU or being recorded. */
static void pool_destroy(uint32_t n)
{
    uint32_t i, kept = 0;

    for (i = 0; i < vk.pending_count; i++)     /* batched uploads still waiting for this number's image */
        if (vk.pending[i].texture != n)
            vk.pending[kept++] = vk.pending[i];
    vk.pending_count = kept;
    vkDestroyImageView(vk.device, vk.textures[n].view, NULL);
    vkDestroyImage(vk.device, vk.textures[n].image, NULL);
    vkFreeMemory(vk.device, vk.textures[n].memory, NULL);
    vk.textures[n].view = VK_NULL_HANDLE;
    vk.textures[n].image = VK_NULL_HANDLE;
    vk.textures[n].memory = VK_NULL_HANDLE;
    vk.textures[n].cube = 0;
    pool.bytes_held -= pool.bytes[n];
    pool.bytes[n] = 0;
    pool.used[n] = 0;
    /* [acct2-bro] 2026-11-28 integ1128: bro1128 F5's filtered sets name the old view: written again at the
     * number's next filtered draw (filtered_set gives the grey set while there is no view) */
    filters.written[FILTER_POINT][n] = filters.written[FILTER_BILINEAR][n] = 0;
    addresses.written[ADDRESS_REPEAT][n] = addresses.written[ADDRESS_BORDER][n] = 0;   /* [acct2-bro] 2026-11-29 C11 */
    memset(sampled.written[n], 0, sizeof sampled.written[n]);  /* [rexglue-native thread2] 2026-12-01 weapon-p1 */
    pool_set_grey(n);
}

/* At the start of a frame's commands, right after finish_frame: the numbers given back two frames ago or more are
 * destroyed and free for new textures (no frame on the GPU or being recorded can read them then). */
static void pool_collect(void)
{
    uint64_t now = vk.frames_done + 1;
    uint32_t i, kept = 0;

    if (!pool.waiting_count || vk.frame_pending || vk.low_frame_open)
        return;
    if (!pool.grey_view)
        pool_make_grey();       /* (finish_frame there waits for nothing: no frame is pending here) */
    for (i = 0; i < pool.waiting_count; i++) {
        uint32_t n = pool.waiting[i];

        if (pool.freed_at[n] + 2u <= now) {
            pool_destroy(n);
            pool.state[n] = POOL_FREE;
            pool.free_numbers[pool.free_count++] = n;
        } else {
            pool.waiting[kept++] = n;
        }
    }
    pool.waiting_count = kept;
}

/* Whether a new texture can't have a number: the table full, nothing given back and no reuse asked for (the check
 * every ngl_vk_texture* call made before; a game that frees nothing and asks no reuse gets the same answer). */
static int pool_full(void)
{
    if (vk.texture_count < MAX_TEXTURES || pool.free_count || pool.reused)
        return 0;
    pool.counts.refused_full++;
    return 1;
}

/* The number for a new texture: a given-back one, else the next one, else (ngl_vk_set_texture_reuse) the number of the
 * texture named longest ago that the frame being built hasn't named (its owner told first, then it is destroyed); 0
 * when there is none (counted). Number 1 is never reused (its set stands in for every untextured draw). */
static uint32_t pool_number(void)
{
    uint64_t now = vk.frames_done + 1, best = 0;
    uint32_t n, victim = 0;

    if (pool.free_count) {
        n = pool.free_numbers[--pool.free_count];
        pool.state[n] = POOL_LIVE;
        return n;
    }
    if (vk.texture_count < MAX_TEXTURES)
        return vk.texture_count + 1;
    if (!pool.reused || vk.recording || vk.low_frame_open) {
        pool.counts.refused_full++;
        return 0;
    }
    for (n = 2; n <= vk.texture_count; n++) {
        uint64_t u = pool.used[n];

        if (pool.state[n] != POOL_LIVE || !u || u >= now || !vk.textures[n].image)
            continue;           /* given back, never named, or named in the frame being built */
        if (!victim || u < best) {
            best = u;
            victim = n;
        }
    }
    if (!victim) {
        pool.counts.refused_full++;
        return 0;
    }
    /* named in one of the two frames before this one (a frame's list can be submitted twice: a debug picture, then
     * the frame): the GPU may still draw it, so the last frame is waited for first */
    if (best + 3u > now && vk.frame_pending) {
        finish_frame();
        pool.counts.reuse_waits++;
    }
    pool.reused(victim, pool.reused_user);
    pool_destroy(victim);
    pool.counts.reused++;
    return victim;
}

/* A number that a failed ngl_vk_texture* call took (pool_number) goes back: a reused or given-back one to the free
 * list (its set to the grey picture: nothing reads it now), the next one stays unused as before. */
static void pool_give_back(uint32_t n)
{
    pool.used[n] = 0;
    if (n > vk.texture_count)
        return;
    pool_set_grey(n);
    pool.state[n] = POOL_FREE;
    pool.free_numbers[pool.free_count++] = n;
}

/* A texture made into number n: alive, never named yet, its memory counted. */
static void pool_made(uint32_t n)
{
    VkMemoryRequirements needs;

    vkGetImageMemoryRequirements(vk.device, vk.textures[n].image, &needs);
    pool.state[n] = POOL_LIVE;
    pool.used[n] = 0;
    pool.bytes[n] = needs.size;
    pool.bytes_held += needs.size;
}
