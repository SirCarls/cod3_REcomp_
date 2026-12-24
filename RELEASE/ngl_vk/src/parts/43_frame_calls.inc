/* Part of ngl_vk.cpp (included there, in order; lines 12968-13077 of the one-file version): the frame calls a game makes (begin, end, draw quads) and the backend. */

/* ---------------------------------------------------------------------------------------------------------------
 * [acct2-bro] 2026-11-08: the backend (ngl_vk_backend.h), for a lower layer that records frames with its own
 * pipelines on ngl_vk's device and target (acct2-waw's ngl_vk_low: World at War, Call of Duty 4). */

int ngl_vk_backend(struct ngl_vk_backend *out)
{
    if (!out || !renderer.gpu.device() || !vk.target)
        return -1;
    memset(out, 0, sizeof *out);
    out->instance = renderer.gpu.instance();
    out->gpu = renderer.gpu.physical_device();
    out->device = renderer.gpu.device();
    out->queue = renderer.gpu.queue();
    out->queue_family = renderer.gpu.queue_family();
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
    out->enabled_features = renderer.gpu.enabled_features();
    return 0;
}

void ngl_vk_set_device_features(const VkPhysicalDeviceFeatures *features)
{
    renderer.gpu.set_enabled_features(features ? *features : VkPhysicalDeviceFeatures());
}

VkCommandBuffer ngl_vk_begin_frame(void)
{
    if (!renderer.gpu.device() || !vk.target || renderer.commands.game_frame_open())
        return VK_NULL_HANDLE;
    renderer.last_frame.finish();     /* the last frame's commands and memory are free again */
    renderer.meshes.collect();
    renderer.textures.collect();
    renderer.anisotropy.apply_change(); /* [rexglue-native thread2] 2026-12-01 aniso-live: since the last frame */
    vk.low_showing = renderer.swapchain.acquire(&vk.low_window_image);
    if (renderer.commands.begin() != VK_SUCCESS)
        return VK_NULL_HANDLE;
    renderer.geometry.record_copies();
    renderer.texture_uploads.record();
    /* the target and the depth start each frame in their attachment layouts, their old contents dropped (as
     * draw()'s passes start them); after every earlier use of the target, ngl_vk_output's reads included */
    renderer.commands.image_barrier(vk.target, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, 0,
                                    VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                                    VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
    renderer.commands.depth_barrier(
        vk.depth, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, 0,
        VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
        VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT);
    renderer.commands.set_game_frame_open(true);
    return renderer.commands.buffer();
}

int ngl_vk_end_frame(void)
{
    int result;

    if (!renderer.commands.game_frame_open())
        return -1;
    renderer.commands.set_game_frame_open(false);
    renderer.commands.set_recording_frame(true);    /* [rexglue-native thread2] 2026-11-24: until it is submitted
                                                     * (draw's note) */
    if (renderer.shown_picture.is_apart())     /* (all of a lower layer's frame is the scene) */
        renderer.shown_picture.take_scene(finished_scene());
    result = submit_and_show(vk.low_showing, vk.low_window_image);
    renderer.commands.set_recording_frame(false);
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

    if (!vertices || count > QuadBatch::MOST_CORNERS || screen_width <= 0.0f || screen_height <= 0.0f)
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
    renderer.last_frame.finish();     /* the copy out is done */
    *width = shown_size().width;
    *height = shown_size().height;
    return (const uint8_t *)vk.readback_pixels;
}
