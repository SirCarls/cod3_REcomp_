/* Part of ngl_vk.c (included there, in order; lines 11888-11994 of the one-file version): ending a frame: submit it and show it in the window. */

/* [f2-menus] Something drawn over the finished picture (Big Red One's F2 settings window): called at the end of
 * every frame, before the target is copied out and shown, with the frame's command buffer and the target in
 * TRANSFER_SRC_OPTIMAL, which it leaves so. ngl_vk_backend.h. */
static ngl_vk_overlay_fn overlay_fn;
static void *overlay_user;

void ngl_vk_set_overlay(ngl_vk_overlay_fn fn, void *user)
{
    overlay_fn = fn;
    overlay_user = user;
}

/* The end of a frame, after its last pass (the target in TRANSFER_SRC_OPTIMAL): the target copied out for the host
 * and into the window's image when there is one, the commands submitted, the image shown, and the frame's one-shot
 * settings cleared. draw()'s end, and ngl_vk_end_frame()'s (a lower layer's frame). */
static int submit_and_show(int showing, uint32_t window_image)
{
    VkBufferImageCopy download = { 0 };
    VkBufferMemoryBarrier to_host = { VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER };
    VkSubmitInfo submit = { VK_STRUCTURE_TYPE_SUBMIT_INFO };
    VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_TRANSFER_BIT;
    VkPresentInfoKHR present = { VK_STRUCTURE_TYPE_PRESENT_INFO_KHR };

    /* [f2-menus] Nothing unless ngl_vk_set_overlay() was called (Call of Duty 3 never calls it). Big Red One's F2
     * window is drawn here; its Dear ImGui backend may make a submit of its own on this queue (its font picture),
     * which is fine on a device ngl_vk owns, on this thread, before the frame's submit. It must NOT happen on
     * Call of Duty 3's shared device (cod3_native_shared_device: rexglue's presenter submits to that queue under
     * ngl_vk's queue lock): an overlay there may only record. [rexglue-native 2026-11-10 12:08] */
    if (overlay_fn)
        overlay_fn(vk.commands, overlay_user);

    /* the target out, for the host (unless ngl_vk_set_readback(0): then it only goes on through ngl_vk_output) */
    vk.read_back = !vk.no_readback;
    if (vk.read_back) {
        download.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        download.imageSubresource.layerCount = 1;
        download.imageExtent.width = vk.width;
        download.imageExtent.height = vk.height;
        download.imageExtent.depth = 1;
        vkCmdCopyImageToBuffer(vk.commands, vk.target, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, vk.readback, 1,
                               &download);
        to_host.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        to_host.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
        to_host.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        to_host.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        to_host.buffer = vk.readback;
        to_host.size = VK_WHOLE_SIZE;
        vkCmdPipelineBarrier(vk.commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 0, NULL, 1,
                             &to_host, 0, NULL);
    }
    if (showing)
        record_window_copy(window_image);
    zprobe_end_frame();     /* [rexglue-native thread2] 2026-12-01 weapon-p1: its fragments to the host */
    CHECK(vkEndCommandBuffer(vk.commands));

    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &vk.commands;
    if (showing) {
        submit.waitSemaphoreCount = 1;
        submit.pWaitSemaphores = &vk.swap_ready;
        submit.pWaitDstStageMask = &wait_stage;
        submit.signalSemaphoreCount = 1;
        submit.pSignalSemaphores = &vk.swap_shown[window_image];
    }
    CHECK(submit_to_queue(&submit, vk.done));
    probe_submitted();      /* [rexglue-native thread2] 2026-11-24: this frame's depth probes are on the GPU */
    if (vk.frame_corners_written) {     /* side214: this draw reads these corners; the next frame writes the others */
        vk.frame_corner_half ^= 1u;
        vk.frame_corners_written = 0;
    }
    if (showing) {
        VkResult shown;

        present.waitSemaphoreCount = 1;
        present.pWaitSemaphores = &vk.swap_shown[window_image];
        present.swapchainCount = 1;
        present.pSwapchains = &vk.swapchain;
        present.pImageIndices = &window_image;
        shown = vkQueuePresentKHR(vk.queue, &present);
        if (shown == VK_ERROR_OUT_OF_DATE_KHR || shown == VK_SUBOPTIMAL_KHR)
            vk.swap_stale = 1;
        else if (shown != VK_SUCCESS)
            fprintf(stderr, "[ngl_vk] vkQueuePresentKHR failed (%d)\n", (int)shown);
    }
    /* waited for when something needs it (finish_frame), on ngl_vk's own device too (2026-11-07, acct2-bro-game's
       proposal: draw finishes the last frame before it reuses the command buffer or the window's semaphore, and
       every writer of memory the GPU reads, and the read-back, finish it first) */
    vk.frame_pending = 1;
    vk.drawn = 1;
    vk.shadow_on = 0;       /* a sun's shadow is set for one frame */
    vk.dof_on = 0;          /* and depth of field */
    vk.blanket_rect_count = 0;  /* [rexglue-native thread2] 2026-11-24: and the menus' blur by view */
    vk.tint_on = 0;         /* and a tint or a brightness */
    vk.post_view_mask = 0;  /* [rexglue-native thread2] 2026-12-01 P16 #11: and the views' own */
    vk.post_view_plus1 = 0;
    vk.lookup_table = 0;    /* and a color look-up */
    vk.motion_on = 0;       /* and a motion blur */
    vk.after_on = 0;        /* [rexglue-native] 2026-11-11 rn47g: and an afterimage (its kept picture stays) */
    vk.under_count = 0;     /* [rexglue-native] 2026-11-11 rn47i: and quads under the effects */
    vk.keep_frame = 0;      /* [rexglue-native] 2026-11-11 rn47n: and a frame kept for the next */
    vk.glow_on = 0;         /* [rexglue-native] and a sky glow */
    vk.glow_view_count = 0; /* [rexglue-native thread2 ssview] 2026-12-08: and its views' leans */
    vk.bloom_on = 0;        /* [cod2-native] 2026-11-24: or a bloom */
    vk.frames_done++;
    return 0;
}
