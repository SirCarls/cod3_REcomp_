/* Part of ngl_vk.c (included there, in order; lines 12968-13077 of the one-file version): the frame calls a game makes (begin, end, draw quads) and the backend. */

/* ---------------------------------------------------------------------------------------------------------------
 * [acct2-bro] 2026-11-08: the backend (ngl_vk_backend.h), for a lower layer that records frames with its own
 * pipelines on ngl_vk's device and target (acct2-waw's ngl_vk_low: World at War, Call of Duty 4). */

int ngl_vk_backend(struct ngl_vk_backend *out)
{
    if (!out || !vk.device || !vk.target)
        return -1;
    memset(out, 0, sizeof *out);
    out->instance = vk.instance;
    out->gpu = vk.gpu;
    out->device = vk.device;
    out->queue = vk.queue;
    out->queue_family = vk.queue_family;
    out->width = vk.width;
    out->height = vk.height;
    out->target = vk.target;
    out->depth = vk.depth;
    out->target_view = vk.target_view;
    out->depth_view = vk.depth_view;
    out->target_format = TARGET_FORMAT;
    out->depth_format = DEPTH_FORMAT;
    out->target_layout_at_end = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;  /* what the copies out and the window take */
    out->frames_in_flight = 1;
    out->enabled_features = vk.enabled_features;
    return 0;
}

void ngl_vk_set_device_features(const VkPhysicalDeviceFeatures *features)
{
    if (features)
        vk.enabled_features = *features;
    else
        memset(&vk.enabled_features, 0, sizeof vk.enabled_features);
}

VkCommandBuffer ngl_vk_begin_frame(void)
{
    VkCommandBufferBeginInfo begin = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };

    if (!vk.device || !vk.target || vk.low_frame_open)
        return VK_NULL_HANDLE;
    finish_frame();     /* the last frame's commands and memory are free again */
    mesh_collect();     /* [native1201] 2026-12-01 H2c: given-back meshes two frames old (none: nothing) */
    pool_collect();     /* [acct2-bro] 2026-11-28 pools1128: given-back textures two frames old (none: nothing) */
    apply_anisotropy(); /* [rexglue-native thread2] 2026-12-01 aniso-live: (low_frame_open is still 0 here) */
    vk.low_showing = acquire_window_image(&vk.low_window_image);
    if (vkResetFences(vk.device, 1, &vk.done) != VK_SUCCESS || vkResetCommandBuffer(vk.commands, 0) != VK_SUCCESS)
        return VK_NULL_HANDLE;
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    if (vkBeginCommandBuffer(vk.commands, &begin) != VK_SUCCESS)
        return VK_NULL_HANDLE;
    if (vk.geometry_on_gpu)
        record_staged_copies(vk.commands);
    record_texture_uploads();   /* [rexglue-native] 2026-11-09: new textures waiting (batched), before any draw */
    /* the target and the depth start each frame in their attachment layouts, their old contents dropped (as
     * draw()'s passes start them); after every earlier use of the target, ngl_vk_output's reads included */
    image_barrier(vk.target, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, 0,
                  VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                  VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
    depth_barrier(vk.depth, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, 0,
                  VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                  VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT);
    vk.low_frame_open = 1;
    return vk.commands;
}

int ngl_vk_end_frame(void)
{
    int result;

    if (!vk.low_frame_open)
        return -1;
    vk.low_frame_open = 0;
    vk.recording = 1;   /* [rexglue-native thread2] 2026-11-24: until it is submitted (draw's note) */
    result = submit_and_show(vk.low_showing, vk.low_window_image);
    vk.recording = 0;
    return result;
}

int ngl_vk_draw_picture(const void *pixels, uint32_t width, uint32_t height, uint32_t pitch)
{
    return draw(pixels, width, height, pitch, NULL, 0, 0.0f, 0.0f);
}

int ngl_vk_draw_quads(const struct ngl_vk_vertex *vertices, uint32_t count, float screen_width, float screen_height,
                      const void *pixels, uint32_t width, uint32_t height, uint32_t pitch)
{
    static const uint32_t white = 0xFFFFFFFFu;

    if (!vertices || count > MAX_VERTICES || screen_width <= 0.0f || screen_height <= 0.0f)
        return -1;
    if (!pixels) {
        pixels = &white;
        width = height = 1;
        pitch = BYTES_PER_PIXEL;
    }
    return draw(pixels, width, height, pitch, vertices, count, screen_width, screen_height);
}

const uint8_t *ngl_vk_target_pixels(uint32_t *width, uint32_t *height)
{
    if (!vk.drawn || !vk.read_back)
        return NULL;
    finish_frame();     /* the copy out is done */
    *width = vk.width;
    *height = vk.height;
    return (const uint8_t *)vk.readback_pixels;
}
