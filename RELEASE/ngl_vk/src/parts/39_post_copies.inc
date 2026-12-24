/* Part of ngl_vk.cpp (included there, in order; lines 11513-11887 of the one-file version): the copies the post effects need, and recording glow and depth of field. */

/* The finished picture into an image of the scene's size that is ready to be copied into: as it is, or, when the scene
 * has a size of its own (ngl_vk_set_scene_scale), brought to that size. */
static void copy_finished_picture_into(VkImage image)
{
    const FinishedPicture from = finished_picture();
    VkImageSubresourceLayers whole_color = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };

    if (same_size(from.size, { vk.width, vk.height })) {
        VkImageCopy copy = { 0 };

        copy.srcSubresource = copy.dstSubresource = whole_color;
        copy.extent = { vk.width, vk.height, 1 };
        vkCmdCopyImage(renderer.commands.buffer(), from.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, image,
                       VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
    } else {
        VkImageBlit blit = { 0 };

        blit.srcSubresource = blit.dstSubresource = whole_color;
        blit.srcOffsets[1] = { (int32_t)from.size.width, (int32_t)from.size.height, 1 };
        blit.dstOffsets[1] = { (int32_t)vk.width, (int32_t)vk.height, 1 };
        vkCmdBlitImage(renderer.commands.buffer(), from.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, image,
                       VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);
    }
}

/* After the tint's pass (its overlay pass ended, the target left ready to be copied): the finished
 * picture copied whole into post_history, the last frame's 3D for the next frame's motion blur. */
static void record_history_copy(void)
{
    const VkImage picture = finished_picture().image;

    renderer.commands.image_barrier(picture, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                    VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                                    VK_ACCESS_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                                    VK_PIPELINE_STAGE_TRANSFER_BIT);
    renderer.commands.image_barrier(vk.post_history, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                    VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
    copy_finished_picture_into(vk.post_history);
    renderer.commands.image_barrier(vk.post_history, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT,
                                    VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
    renderer.commands.image_barrier(picture, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                    VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_ACCESS_TRANSFER_READ_BIT,
                                    VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                                    VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
    vk.history_frame = renderer.commands.frame_being_built();
}

/* Between a part of the main pass and the overlay pass: the target (left ready to be copied) copied whole for the
 * tint to read. */
static void record_post_copy(void)
{
    VkImageCopy copy = { 0 };

    if (!vk.history_layout_ok) {  /* the last frame's, sampled before anything is copied in (its share 0 then) */
        renderer.commands.image_barrier(vk.post_history, VK_IMAGE_LAYOUT_UNDEFINED,
                                        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, 0, VK_ACCESS_SHADER_READ_BIT,
                                        VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
        vk.history_layout_ok = 1;
    }

    renderer.commands.image_barrier(
        vk.post_copy, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
        VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
    copy.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    copy.srcSubresource.layerCount = 1;
    copy.dstSubresource = copy.srcSubresource;
    copy.extent.width = vk.width;
    copy.extent.height = vk.height;
    copy.extent.depth = 1;
    vkCmdCopyImage(renderer.commands.buffer(), vk.target, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, vk.post_copy,
                   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
    renderer.commands.image_barrier(vk.post_copy, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT,
                                    VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
}

/* [rexglue-native] 2026-11-10 rn41b: in a frame with a motion blur or post effect 7, after the tint's draw (its pass
 * ended, the target left ready to be copied): the target copied again into post_copy (which that draw has read) for
 * their own draws (rn41g: the motion blur's, then post effect 7's). */
static void record_film_copy(void)
{
    VkImageCopy copy = { 0 };

    renderer.commands.image_barrier(vk.target, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                    VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                                    VK_ACCESS_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                                    VK_PIPELINE_STAGE_TRANSFER_BIT);
    renderer.commands.image_barrier(vk.post_copy, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                                    VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_ACCESS_SHADER_READ_BIT,
                                    VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                                    VK_PIPELINE_STAGE_TRANSFER_BIT);
    copy.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    copy.srcSubresource.layerCount = 1;
    copy.dstSubresource = copy.srcSubresource;
    copy.extent.width = vk.width;
    copy.extent.height = vk.height;
    copy.extent.depth = 1;
    vkCmdCopyImage(renderer.commands.buffer(), vk.target, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, vk.post_copy,
                   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
    renderer.commands.image_barrier(vk.post_copy, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT,
                                    VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
    renderer.commands.image_barrier(vk.target, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                    VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_ACCESS_TRANSFER_READ_BIT,
                                    VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                                    VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
}

/* [rexglue-native] 2026-11-11 rn47g: after the afterimage's first draw (its pass ended, the target left ready to be
 * copied): the target copied whole into the afterimage's kept picture (as record_history_copy does it for the motion
 * blur's). Also once before that draw the first time ever, so the kept picture starts as this frame's. */
static void record_after_copy(void)
{
    VkImageCopy copy = { 0 };

    /* [rexglue-native] 2026-11-11 rn48b: into the quarter-size kept picture, filtered, when that one is used;
     * [rexglue-native] 2026-11-11 rn48c: then stretched back into after_image, filtered, which the draws read */
    if (vk.after_small_on && vk.after_small_image && vk.after_image) {
        VkImageBlit blit = { 0 };

        renderer.commands.image_barrier(vk.target, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                        VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                                        VK_ACCESS_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                                        VK_PIPELINE_STAGE_TRANSFER_BIT);
        renderer.commands.image_barrier(vk.after_small_image, VK_IMAGE_LAYOUT_UNDEFINED,
                                        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_ACCESS_TRANSFER_READ_BIT,
                                        VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                        VK_PIPELINE_STAGE_TRANSFER_BIT);
        blit.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        blit.srcSubresource.layerCount = 1;
        blit.dstSubresource = blit.srcSubresource;
        blit.srcOffsets[1].x = (int32_t)vk.width;
        blit.srcOffsets[1].y = (int32_t)vk.height;
        blit.srcOffsets[1].z = 1;
        blit.dstOffsets[1].x = (int32_t)vk.after_small_width;
        blit.dstOffsets[1].y = (int32_t)vk.after_small_height;
        blit.dstOffsets[1].z = 1;
        vkCmdBlitImage(renderer.commands.buffer(), vk.target, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                       vk.after_small_image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);
        renderer.commands.image_barrier(vk.after_small_image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                        VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT,
                                        VK_ACCESS_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                        VK_PIPELINE_STAGE_TRANSFER_BIT);
        renderer.commands.image_barrier(vk.after_image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                        VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                                        VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
        blit.srcOffsets[1] = blit.dstOffsets[1];
        blit.dstOffsets[1].x = (int32_t)vk.width;
        blit.dstOffsets[1].y = (int32_t)vk.height;
        vkCmdBlitImage(renderer.commands.buffer(), vk.after_small_image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                       vk.after_image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);
        renderer.commands.image_barrier(vk.after_image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT,
                                        VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                        VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
        renderer.commands.image_barrier(vk.target, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                        VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_ACCESS_TRANSFER_READ_BIT,
                                        VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                                        VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
        vk.after_frame = renderer.commands.frame_being_built();
        return;
    }

    renderer.commands.image_barrier(vk.target, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                    VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                                    VK_ACCESS_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                                    VK_PIPELINE_STAGE_TRANSFER_BIT);
    renderer.commands.image_barrier(vk.after_image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                    VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
    copy.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    copy.srcSubresource.layerCount = 1;
    copy.dstSubresource = copy.srcSubresource;
    copy.extent.width = vk.width;
    copy.extent.height = vk.height;
    copy.extent.depth = 1;
    vkCmdCopyImage(renderer.commands.buffer(), vk.target, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, vk.after_image,
                   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
    renderer.commands.image_barrier(vk.after_image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT,
                                    VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
    renderer.commands.image_barrier(vk.target, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                    VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_ACCESS_TRANSFER_READ_BIT,
                                    VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                                    VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
    vk.after_frame = renderer.commands.frame_being_built();
}

/* [rexglue-native] 2026-11-11 rn47o: for a quad drawn with the picture so far (NGL_VK_THIS_FRAME), between two parts
 * of the quads' pass (the pass ended, the target left ready to be copied): the target copied whole into post_copy,
 * as record_film_copy does it, but whatever post_copy held or was last used for (its old picture isn't wanted). */
static void record_this_frame_copy(void)
{
    const VkImage picture = finished_picture().image;

    renderer.commands.image_barrier(picture, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                    VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                                    VK_ACCESS_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                                    VK_PIPELINE_STAGE_TRANSFER_BIT);
    renderer.commands.image_barrier(vk.post_copy, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                    VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
    copy_finished_picture_into(vk.post_copy);
    renderer.commands.image_barrier(vk.post_copy, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT,
                                    VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
    renderer.commands.image_barrier(picture, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                    VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_ACCESS_TRANSFER_READ_BIT,
                                    VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                                    VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
}

/* [rexglue-native thread2 ssview] 2026-12-08: the glow view by split-screen view, as cod3mp draws it (its glow node,
 * one in each view's scene: 0x820E3D18 -> 0x820E3958): that view's rectangle of the picture alone shrunk into the
 * whole small target, blurred there with that view's lean, then added over that view's rectangle alone; the next
 * view's starts again in the same targets. No view's taps reach another view, and no glow is drawn where no view is.
 * Leaves the overlay pass open with the game's screen's viewport, as draw_glow does. */
static void draw_glow_views(VkRenderPassBeginInfo *pass, const VkViewport *view, const VkRect2D *whole,
                            const float screen[4], const float strength[4])
{
    for (uint32_t v = 0; v < vk.glow_view_count; v++) {
        const float *r = vk.glow_view_rect[v];
        float part[4] = { screen[0] + r[0] * screen[2], screen[1] + r[1] * screen[3], (r[2] - r[0]) * screen[2],
                          (r[3] - r[1]) * screen[3] };
        VkViewport own = *view;
        VkRect2D area;
        float edge[4] = { view->x + r[0] * view->width, view->y + r[1] * view->height, view->x + r[2] * view->width,
                          view->y + r[3] * view->height };
        int32_t px[4];
        int last;

        own.x = edge[0];
        own.y = edge[1];
        own.width = edge[2] - edge[0];
        own.height = edge[3] - edge[1];
        /* each edge to its nearest pixel, the same way for both views that share it: no pixel twice, none left out;
         * then within the whole picture's area */
        for (int k = 0; k < 4; k++)
            px[k] = (int32_t)(edge[k] + 0.5f);
        if (px[0] < whole->offset.x)
            px[0] = whole->offset.x;
        if (px[1] < whole->offset.y)
            px[1] = whole->offset.y;
        if (px[2] > whole->offset.x + (int32_t)whole->extent.width)
            px[2] = whole->offset.x + (int32_t)whole->extent.width;
        if (px[3] > whole->offset.y + (int32_t)whole->extent.height)
            px[3] = whole->offset.y + (int32_t)whole->extent.height;
        if (px[2] <= px[0] || px[3] <= px[1] || own.width <= 0.0f || own.height <= 0.0f)
            continue;
        area.offset.x = px[0];
        area.offset.y = px[1];
        area.extent.width = (uint32_t)(px[2] - px[0]);
        area.extent.height = (uint32_t)(px[3] - px[1]);
        last = record_glow_part(part, vk.glow_view_lean[v], vk.glow_view_toward[v]);
        pass->renderPass = vk.overlay_pass;
        vkCmdBeginRenderPass(renderer.commands.buffer(), pass, VK_SUBPASS_CONTENTS_INLINE);
        vkCmdSetViewport(renderer.commands.buffer(), 0, 1, &own);
        vkCmdSetScissor(renderer.commands.buffer(), 0, 1, &area);
        vkCmdBindPipeline(renderer.commands.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, vk.glow_add_pipeline);
        vkCmdBindDescriptorSets(renderer.commands.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, vk.glow_layout, 0, 1,
                                &vk.glow_set[last], 0, NULL);
        vkCmdPushConstants(renderer.commands.buffer(), vk.glow_layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                           4 * sizeof(float), strength);
        vkCmdDraw(renderer.commands.buffer(), 3, 1, 0, 0);
        vkCmdEndRenderPass(renderer.commands.buffer());
    }
    /* the overlay pass open again for what follows, over the whole picture */
    pass->renderPass = vk.overlay_pass;
    vkCmdBeginRenderPass(renderer.commands.buffer(), pass, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdSetViewport(renderer.commands.buffer(), 0, 1, view);
    vkCmdSetScissor(renderer.commands.buffer(), 0, 1, whole);
}

/* [rexglue-native] 2026-11-10: this frame's sky glow (ngl_vk_set_glow), called inside a part of the main pass, which
 * it ends: the target copied whole into post_copy (after_tint 1: as record_film_copy does it, post_copy having been
 * read by the tint's draw; 0: as record_post_copy, nothing having used it this frame), the glow's small passes, then
 * the overlay pass begun and the blurred sky added over the game's screen (view). Leaves the overlay pass open with
 * that viewport, as the quads want it. */
static void draw_glow(VkRenderPassBeginInfo *pass, const VkViewport *view, const VkRect2D *whole, int after_tint)
{
    float screen[4] = { view->x / (float)vk.width, view->y / (float)vk.height, view->width / (float)vk.width,
                        view->height / (float)vk.height };
    float strength[4] = { vk.glow_strength, 0.0f, 0.0f, 0.0f };
    int last;

    vkCmdEndRenderPass(renderer.commands.buffer());
    if (after_tint)
        record_film_copy();
    else
        record_post_copy();
    if (vk.bloom_on && vk.bloom_sky_bleed > 0.0f) {
        /* [cod2-native] 2026-11-24 g4: the sky bleed first (the game's glow_apply_sky_bleed), its own blurred sky
         * color and share, drawn over the screen; the bloom after it reads the same copy, as the game's chain does */
        float bleed[4] = { vk.bloom_sky_bleed, 0.0f, 0.0f, 0.0f };

        last = record_bloom(screen, 1);
        pass->renderPass = vk.overlay_pass;
        vkCmdBeginRenderPass(renderer.commands.buffer(), pass, VK_SUBPASS_CONTENTS_INLINE);
        vkCmdSetViewport(renderer.commands.buffer(), 0, 1, view);
        vkCmdSetScissor(renderer.commands.buffer(), 0, 1, whole);
        vkCmdBindPipeline(renderer.commands.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, vk.bloom_bleed_pipeline);
        vkCmdBindDescriptorSets(renderer.commands.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, vk.glow_layout, 0, 1,
                                &vk.glow_set[last], 0, NULL);
        vkCmdPushConstants(renderer.commands.buffer(), vk.glow_layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof bleed,
                           bleed);
        vkCmdDraw(renderer.commands.buffer(), 3, 1, 0, 0);
        if (vk.glow_strength <= 0.0f)
            return;
        vkCmdEndRenderPass(renderer.commands.buffer());
    }
    if (!vk.bloom_on && vk.glow_view_count > 0) {
        draw_glow_views(pass, view, whole, screen, strength);
        return;
    }
    last = record_glow(screen);
    pass->renderPass = vk.overlay_pass;
    vkCmdBeginRenderPass(renderer.commands.buffer(), pass, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdSetViewport(renderer.commands.buffer(), 0, 1, view);
    vkCmdSetScissor(renderer.commands.buffer(), 0, 1, whole);
    vkCmdBindPipeline(renderer.commands.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, vk.glow_add_pipeline);
    vkCmdBindDescriptorSets(renderer.commands.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, vk.glow_layout, 0, 1,
                            &vk.glow_set[last], 0, NULL);
    vkCmdPushConstants(renderer.commands.buffer(), vk.glow_layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof strength,
                       strength);
    vkCmdDraw(renderer.commands.buffer(), 3, 1, 0, 0);
}

/* Between the second half and the overlay pass: the target (left ready to be copied) shrunk to a half and then a
 * quarter of its size, then blurred across into dof_temp and down back into dof_quarter, rounds times, the taps step
 * of its texels apart (1.5: about 12 of the target's at the Gaussian's sigma).
 * [acct2-bro] 2026-11-13 rn64c: game_taps: Call of Duty 3's own depth of field blur instead (its 0x82147458 with
 * the taps of 0x82146E90): one pass of 13 taps a texel apart from dof_quarter into dof_temp, then a plain copy back
 * into dof_quarter, which the mix reads; rounds and spacing are not used then. */
static void record_dof(int rounds, float spacing, int game_taps)
{
    VkImageBlit blit = { 0 };
    VkRenderPassBeginInfo pass = { VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO };
    VkViewport view = { 0 };
    VkRect2D area = { { 0, 0 }, { 0, 0 } };

    renderer.commands.image_barrier(vk.dof_half, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
                                    VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                                    VK_PIPELINE_STAGE_TRANSFER_BIT);
    blit.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    blit.srcSubresource.layerCount = 1;
    blit.dstSubresource = blit.srcSubresource;
    blit.srcOffsets[1].x = (int32_t)vk.width;
    blit.srcOffsets[1].y = (int32_t)vk.height;
    blit.srcOffsets[1].z = 1;
    blit.dstOffsets[1].x = (int32_t)(vk.dof_width * 2u);
    blit.dstOffsets[1].y = (int32_t)(vk.dof_height * 2u);
    blit.dstOffsets[1].z = 1;
    vkCmdBlitImage(renderer.commands.buffer(), vk.target, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, vk.dof_half,
                   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);
    renderer.commands.image_barrier(vk.dof_half, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                    VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT,
                                    VK_ACCESS_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                    VK_PIPELINE_STAGE_TRANSFER_BIT);
    renderer.commands.image_barrier(vk.dof_quarter, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
                                    VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                                    VK_PIPELINE_STAGE_TRANSFER_BIT);
    blit.srcOffsets[1] = blit.dstOffsets[1];
    blit.dstOffsets[1].x = (int32_t)vk.dof_width;
    blit.dstOffsets[1].y = (int32_t)vk.dof_height;
    vkCmdBlitImage(renderer.commands.buffer(), vk.dof_half, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, vk.dof_quarter,
                   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);
    renderer.commands.image_barrier(vk.dof_quarter, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT,
                                    VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);

    view.width = (float)vk.dof_width;
    view.height = (float)vk.dof_height;
    view.maxDepth = 1.0f;
    area.extent.width = vk.dof_width;
    area.extent.height = vk.dof_height;
    pass.renderPass = vk.dof_blur_pass;
    pass.renderArea = area;
    for (int pass_number = 0; pass_number < 2 * (game_taps ? 1 : rounds); pass_number++) {
        int down = pass_number & 1;
        /* the step, then the kind (dof_blur.frag): 0 a line of nine taps, 1 the game's 13 taps, 2 a plain copy */
        float step[4] = { down ? 0.0f : spacing / (float)vk.dof_width,
                          down ? spacing / (float)vk.dof_height : 0.0f, 0.0f, 0.0f };

        if (game_taps) {    /* [acct2-bro] 2026-11-13 rn64c */
            step[0] = 1.0f / (float)vk.dof_width;
            step[1] = 1.0f / (float)vk.dof_height;
            step[2] = down ? 2.0f : 1.0f;
        }
        pass.framebuffer = down ? vk.dof_quarter_framebuffer : vk.dof_temp_framebuffer;
        vkCmdBeginRenderPass(renderer.commands.buffer(), &pass, VK_SUBPASS_CONTENTS_INLINE);
        vkCmdSetViewport(renderer.commands.buffer(), 0, 1, &view);
        vkCmdSetScissor(renderer.commands.buffer(), 0, 1, &area);
        vkCmdBindPipeline(renderer.commands.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, vk.dof_blur_pipeline);
        vkCmdBindDescriptorSets(renderer.commands.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, vk.dof_blur_layout, 0, 1,
                                down ? &vk.dof_temp_set : &vk.dof_quarter_set, 0, NULL);
        vkCmdPushConstants(renderer.commands.buffer(), vk.dof_blur_layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof step,
                           step);
        vkCmdDraw(renderer.commands.buffer(), 3, 1, 0, 0);
        vkCmdEndRenderPass(renderer.commands.buffer());
    }
}
