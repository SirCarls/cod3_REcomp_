/* Part of ngl_vk.cpp (included there, in order; lines 12318-12967 of the one-file version): recording one whole frame. */

/* What a quad shows whose corners name this texture: the texture; [rexglue-native] 2026-11-11 rn47n: the last finished
 * frame (ngl_vk_keep_last_frame), when it is held; else the picture the game handed over with the frame. */
static VkDescriptorSet quad_picture(uint32_t texture)
{
    if (renderer.textures.has(texture))
        return renderer.textures.set(texture);
    if (texture == NGL_VK_LAST_FRAME && last_frame_is_kept())
        return vk.post_history_set;
    return renderer.game_picture.set();
}

/* [rexglue-native] 2026-11-11 rn47i: the quads the caller wants under the afterimage and post effect 7
 * (ngl_vk_set_quads_under_effects), in a frame with one of the two: drawn in the overlay pass that the tint's draw (or
 * the sky glow) left open. The rest follow after the effects (draw_recorded). */
static void draw_quads_under_effects(const VkViewport *view, const VkRect2D *whole)
{
    const uint32_t end = renderer.quads.end_under_effects();

    vkCmdSetViewport(renderer.commands.buffer(), 0, 1, view);
    vkCmdSetScissor(renderer.commands.buffer(), 0, 1, whole);
    renderer.quads.bind();
    while (renderer.quads.next() < end)
        renderer.quads.draw_next_run(quad_picture(renderer.quads.next_texture()), end);
}

/* Where the game's screen (or the picture it hands over) is drawn in a picture of this size: scaled to fit, centered. */
static VkViewport fitted_screen(VkExtent2D picture, float screen_width, float screen_height)
{
    const float scale_x = (float)picture.width / screen_width, scale_y = (float)picture.height / screen_height;
    const float scale = scale_x < scale_y ? scale_x : scale_y;
    VkViewport view = { 0 };

    view.width = screen_width * scale;
    view.height = screen_height * scale;
    view.x = ((float)picture.width - view.width) * 0.5f;
    view.y = ((float)picture.height - view.height) * 0.5f;
    view.maxDepth = 1.0f;
    return view;
}

/* The scene is finished and has a size of its own (ngl_vk_set_scene_scale): its pass is ended, the scene brought to the
 * shown picture's size, and the overlay pass begun over that picture, for the quads. */
static void go_on_over_shown_picture(VkRenderPassBeginInfo *pass, VkViewport *view, VkRect2D *whole,
                                     float screen_width, float screen_height)
{
    vkCmdEndRenderPass(renderer.commands.buffer());
    renderer.shown_picture.take_scene(finished_scene());
    whole->extent = renderer.shown_picture.size();
    *view = fitted_screen(whole->extent, screen_width, screen_height);
    pass->renderPass = vk.overlay_pass;
    pass->framebuffer = renderer.shown_picture.framebuffer();
    pass->renderArea = *whole;
    vkCmdBeginRenderPass(renderer.commands.buffer(), pass, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdSetViewport(renderer.commands.buffer(), 0, 1, view);
    vkCmdSetScissor(renderer.commands.buffer(), 0, 1, whole);
}

/* One pass: the picture in, then either the picture scaled to fit (vertices NULL) or the quads, in a viewport that
 * fits the game's screen (screen_width x screen_height) to the target. */
static int draw_recorded(const void *pixels, uint32_t width, uint32_t height, uint32_t pitch,
                         const struct ngl_vk_vertex *quad_vertices, uint32_t vertex_count,
                         float screen_width, float screen_height)
{
    VkRenderPassBeginInfo pass = { VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO };
    VkClearValue clear[2] = { { { { clear_color[0], clear_color[1], clear_color[2], 1.0f } } },
                              { { { 1.0f, 0.0f, 0.0f, 0.0f } } } };
    VkViewport view = { 0 };
    VkRect2D whole = { { 0, 0 }, { 0, 0 } };
    uint32_t window_image = 0;
    int showing;
    /* meshes this frame: the main pass in two halves, the depth copied between them (soft effects) */
    int halves = quad_vertices && vk.draw_count && vk.opaque_pass && vk.blend_pass && vk.soft_depth;
    /* and depth of field: a third part after them, the blur mixed in under the quads */
    int dof = halves && vk.dof_on && vk.dof_mix_pipeline && vk.overlay_pass;
    /* and a tint: a fourth part, the target copied and drawn back toned */
    int tint = halves && vk.tint_on && vk.tint_pipeline && vk.overlay_pass;
    /* [rexglue-native] 2026-11-10 rn41b, rn41g: and the motion blur and post effect 7: draws of their own after the
     * tint's, with its pipeline and nothing else of it (motion_constants, film_constants), over the whole 3D, the
     * scenes in front included; the last frame's picture kept after the quads */
    int film = tint && vk.tint[20] > 0.0f;
    /* [rexglue-native thread2] 2026-12-01 P16 #11: the tint pass by view (ngl_vk_set_post_view): each view's numbers
     * under its scissor, none of the whole picture's */
    int by_view = tint && vk.post_view_mask != 0;
    float film_constants[32];   /* [waw-decomp] 2026-11-11: 32 (was 24), pushed whole: the film tweak's four 0 */
    int motion = tint && vk.motion_on;
    float motion_constants[32]; /* [waw-decomp] 2026-11-11: as film_constants (was 24) */
    /* [rexglue-native] 2026-11-11 rn47g: and post effect 4 as the game draws it (ngl_vk_set_afterimage): two draws
     * of its own where the motion blur's is, before post effect 7's */
    int after = tint && vk.after_on && vk.after_image && vk.after_set;
    /* [rexglue-native] 2026-11-10: and the sky glow (ngl_vk_set_glow), right after the tint's draw */
    int glow = halves && vk.glow_on && vk.glow_ready && vk.overlay_pass;
    /* [acct2-bro] 2026-11-22 rn113c: and MSAA: the first half multisampled, the rest over the resolved target */
    int msaa = halves && vk.msaa_samples > 1u;
    /* and a scene with a size of its own: the quads are drawn over the shown picture, which a frame without a scene is
     * drawn into from its start */
    const bool has_scene = quad_vertices && vk.draw_count;
    const bool scene_is_apart = has_scene && renderer.shown_picture.is_apart();
    const bool only_shown = !has_scene && renderer.shown_picture.is_apart();

    if (!renderer.gpu.device() || !pixels || !width || !height || pitch < width * BYTES_PER_PIXEL)
        return -1;
    renderer.last_frame.finish();     /* the last draw's, when frames overlap */
    renderer.meshes.collect();
    renderer.textures.collect();
    renderer.anisotropy.apply_change(); /* [rexglue-native thread2] 2026-12-01 aniso-live: since the last frame */
    apply_reversed_depth();     /* [rexglue-native thread2] 2026-11-24 rz: a change since the last draw, if any */
    effect_count_read();    /* [acct2-bro] 2026-11-22 rn114: the last frame's effect samples, now it is done */
    if (renderer.game_picture.take(pixels, width, height, pitch))
        return -1;

    showing = renderer.swapchain.acquire(&window_image);
    CHECK(renderer.commands.begin());
    renderer.pixel_probe.begin_frame(renderer.commands.frame_being_built());
    /* what the frame's draws read, before any of them */
    renderer.geometry.record_copies();
    renderer.texture_uploads.record();
    renderer.game_picture.record_upload();
    renderer.commands.part_ends(NGL_VK_GPU_UPLOADS);
    renderer.quads.take(quad_vertices, vertex_count, screen_width, screen_height);

    /* drawn scaled to fit, centered: the picture, or the game's screen the quads are placed on */
    whole.extent = only_shown ? shown_size() : VkExtent2D{ vk.width, vk.height };
    view = fitted_screen(whole.extent, quad_vertices ? screen_width : (float)width,
                         quad_vertices ? screen_height : (float)height);
    pass.renderPass = vk.render_pass;
    pass.framebuffer = only_shown ? renderer.shown_picture.framebuffer() : vk.framebuffer;
    pass.renderArea = whole;
    clear[1].depthStencil.depth = renderer.depth_direction.far_end();    /* rz: 1, or 0 reversed */
    clear[1].depthStencil.stencil = 0;
    pass.clearValueCount = 2;
    pass.pClearValues = clear;
    /* the sun's shadow map first, outside the main pass (and once before any mesh draw binds it) */
    /* [rexglue-native thread2] 2026-11-24 split: with any map set, or any map not yet through its first pass */
    if (quad_vertices && vk.draw_count &&
        (vk.shadow_on || vk.shadow_cleared != (1u << vk.shadow_layers) - 1u))
        draw_shadow();
    if (quad_vertices && vk.draw_count && renderer.lamp_lights.maps_are_due())
        draw_lamp_maps();
    if (vk.soft_depth && !vk.soft_ready && quad_vertices && vk.draw_count) {   /* sampled layout before any draw */
        renderer.commands.depth_barrier(vk.soft_depth, VK_IMAGE_LAYOUT_UNDEFINED,
                                        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, 0, VK_ACCESS_SHADER_READ_BIT,
                                        VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
        vk.soft_ready = 1;
    }
    renderer.commands.part_ends(NGL_VK_GPU_SHADOW_MAPS);
    if (halves)
        pass.renderPass = vk.opaque_pass;
    if (msaa) {     /* [acct2-bro] 2026-11-22 rn113c: the first half into the samples, with the pipelines' twins */
        pass.renderPass = vk.msaa_opaque_pass;
        pass.framebuffer = vk.msaa_framebuffer;
        msaa_swap_pipelines();
    }
    vkCmdBeginRenderPass(renderer.commands.buffer(), &pass, VK_SUBPASS_CONTENTS_INLINE);
    if (msaa)
        renderer.device_loss_probe.multisampled_half_begins(renderer.commands.buffer());
    mesh_viewport(&view);       /* [acct2-bro] 2026-11-28 proven1128 (5): (vkCmdSetViewport, kept) */
    vkCmdSetScissor(renderer.commands.buffer(), 0, 1, &whole);
    if (!quad_vertices) {
        renderer.game_picture.draw();
    } else if (vertex_count || vk.draw_count) {
        if (halves) {
            draw_meshes(0);
            vkCmdEndRenderPass(renderer.commands.buffer());
            renderer.commands.part_ends(NGL_VK_GPU_SOLID_SCENE);
            if (msaa) {     /* [acct2-bro] 2026-11-22 rn113c: resolved; on with one sample (the depth, the grass) */
                msaa_swap_pipelines();
                msaa_resolve_depth(&view);
                pass.framebuffer = vk.framebuffer;
            }
            copy_soft_depth(&view);     /* [rexglue-native thread2] 2026-11-24: the probes' viewport */
            renderer.sea_water.record_scene_copy({ vk.target, vk.soft_depth_view, whole.extent, view, vk.blend_pass });
            renderer.commands.part_ends(NGL_VK_GPU_DEPTH_COPY);
            pass.renderPass = vk.blend_pass;
            vkCmdBeginRenderPass(renderer.commands.buffer(), &pass, VK_SUBPASS_CONTENTS_INLINE);
            mesh_viewport(&view);       /* [acct2-bro] 2026-11-28 proven1128 (5) */
            renderer.sea_water.draw();  /* (it sets a scissor of its own) */
            vkCmdSetScissor(renderer.commands.buffer(), 0, 1, &whole);
            /* [rexglue-native] 2026-11-10: the effect layer (ngl_vk.h effect_layer), when this frame has draws for it */
            vk.effect_live = 0;
            if (vk.effect_ready && vk.overlay_pass) {
                for (uint32_t i = 0; i < vk.draw_count && !vk.effect_live; i++)
                    vk.effect_live = vk.draws[i].effect_layer && vk.draws[i].alpha == NGL_VK_ALPHA_BLEND;
            }
            vk.heat_live = 0;       /* [rexglue-native-fx] 2026-11-11 fx1: and the heat haze's mask draws among them */
            if (vk.effect_live && vk.heat_ready) {                                  /* [rexglue-native-fx] */
                for (uint32_t i = 0; i < vk.draw_count && !vk.heat_live; i++)       /* [rexglue-native-fx] */
                    vk.heat_live = heat_mask_draw(&vk.draws[i]) &&
                                   vk.draws[i].effect_layer && vk.draws[i].alpha == NGL_VK_ALPHA_BLEND;
            }
            vk.soft_live = 1;
            draw_meshes(1);
            vk.soft_live = 0;
            renderer.commands.part_ends(NGL_VK_GPU_SEE_THROUGH);
            if (vk.effect_live) {   /* [rexglue-native] 2026-11-10 */
                VkRenderPassBeginInfo layer_pass = { VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO };
                VkClearValue layer_clear[2] = { { { { 0.0f, 0.0f, 0.0f, 0.0f } } }, { { { 1.0f, 0.0f, 0.0f, 0.0f } } } };
                VkRect2D layer_whole = { { 0, 0 }, { vk.effect_width, vk.effect_height } };
                VkViewport all = { 0.0f, 0.0f, (float)vk.width, (float)vk.height, 0.0f, 1.0f };
                VkViewport layer_all = { 0.0f, 0.0f, (float)vk.effect_width, (float)vk.effect_height, 0.0f, 1.0f };
                /* The layer's pixel (x, y) stands for the picture's pixel (2x, 2y), as the game's does: what the
                 * picture draws at the middle of that pixel, (2x + 0.5, 2y + 0.5), is at (x + 0.25, y + 0.25) of the
                 * layer at half the size, and has to be at the layer pixel's middle: a quarter pixel further on. */
                VkViewport layer_view = { view.x * 0.5f + 0.25f, view.y * 0.5f + 0.25f, view.width * 0.5f,
                                          view.height * 0.5f, 0.0f, 1.0f };
                VkDescriptorSet fill_sets[2] = { vk.dof_quarter_set, vk.shadow_set };   /* (set 0 isn't read) */
                VkDescriptorSet back_sets[2] = { vk.effect_color_set, vk.shadow_set };

                vkCmdEndRenderPass(renderer.commands.buffer());
                effect_count_reset();   /* [acct2-bro] 2026-11-22 rn114 */
                /* its color cleared, its depth from the opaque depth's copy at every second pixel */
                layer_clear[1].depthStencil.depth = renderer.depth_direction.far_end();  /* rz */
                layer_clear[1].depthStencil.stencil = 0;
                layer_pass.renderPass = vk.effect_fill_pass;
                layer_pass.framebuffer = vk.effect_framebuffer;
                layer_pass.renderArea = layer_whole;
                layer_pass.clearValueCount = 2;
                layer_pass.pClearValues = layer_clear;
                vkCmdBeginRenderPass(renderer.commands.buffer(), &layer_pass, VK_SUBPASS_CONTENTS_INLINE);
                vkCmdSetViewport(renderer.commands.buffer(), 0, 1, &layer_all);
                vkCmdSetScissor(renderer.commands.buffer(), 0, 1, &layer_whole);
                vkCmdBindPipeline(renderer.commands.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, vk.effect_fill_pipeline);
                vkCmdBindDescriptorSets(renderer.commands.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, vk.dof_mix_layout,
                                        0, 2, fill_sets, 0, NULL);
                vkCmdDraw(renderer.commands.buffer(), 3, 1, 0, 0);
                vkCmdEndRenderPass(renderer.commands.buffer());
                /* its draws, tested against that depth and fading by it */
                layer_pass.renderPass = vk.effect_pass;
                vkCmdBeginRenderPass(renderer.commands.buffer(), &layer_pass, VK_SUBPASS_CONTENTS_INLINE);
                mesh_viewport(&layer_view);     /* [acct2-bro] 2026-11-28 proven1128 (5) */
                vkCmdSetScissor(renderer.commands.buffer(), 0, 1, &layer_whole);
                effect_count_begin(&view);  /* [acct2-bro] 2026-11-22 rn114: the layer's samples, counted */
                vk.soft_live = 1;
                draw_meshes(3);
                vk.soft_live = 0;
                effect_count_end();     /* [acct2-bro] 2026-11-22 rn114 */
                vkCmdEndRenderPass(renderer.commands.buffer());
                vk.effect_live = 0;
                if (vk.heat_live) {     /* [rexglue-native-fx] 2026-11-11 fx1: the heat haze's mask (part 4) */
                    /* cleared to 1 (no haze) with a transfer clear (the loader has vkCmdClearColorImage) */
                    VkClearColorValue one = { { 1.0f, 1.0f, 1.0f, 1.0f } };                /* [rexglue-native-fx] */
                    VkImageSubresourceRange mask_range = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };

                    renderer.commands.image_barrier(
                        vk.heat_mask,
                        vk.heat_layout_ok ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED,
                        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                        VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
                    vkCmdClearColorImage(renderer.commands.buffer(), vk.heat_mask, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                         &one, 1, &mask_range);
                    renderer.commands.image_barrier(
                        vk.heat_mask, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                        VK_ACCESS_TRANSFER_WRITE_BIT,
                        VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                        VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
                    vk.heat_layout_ok = 1;
                    layer_pass.renderPass = vk.effect_pass;
                    layer_pass.framebuffer = vk.heat_framebuffer;
                    vkCmdBeginRenderPass(renderer.commands.buffer(), &layer_pass, VK_SUBPASS_CONTENTS_INLINE);
                    mesh_viewport(&layer_view);     /* [acct2-bro] 2026-11-28 proven1128 (5) */
                    vkCmdSetScissor(renderer.commands.buffer(), 0, 1, &layer_whole);
                    vk.soft_live = 1;
                    draw_meshes(4);
                    vk.soft_live = 0;
                    vkCmdEndRenderPass(renderer.commands.buffer());
                    layer_pass.framebuffer = vk.effect_framebuffer;
                }
                /* and the layer over the picture (the overlay pass: the target as the second half left it) */
                pass.renderPass = vk.overlay_pass;
                vkCmdBeginRenderPass(renderer.commands.buffer(), &pass, VK_SUBPASS_CONTENTS_INLINE);
                vkCmdSetViewport(renderer.commands.buffer(), 0, 1, &all);
                vkCmdSetScissor(renderer.commands.buffer(), 0, 1, &whole);
                vkCmdBindPipeline(renderer.commands.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, vk.effect_back_pipeline);
                vkCmdBindDescriptorSets(renderer.commands.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, vk.dof_mix_layout,
                                        0, 2, back_sets, 0, NULL);
                /* [acct2-bro] 2026-11-28 tents1128 eb: the world's share (effect_back.frag reads it only with reversed
                 * depth; 1 unless the game gives it), pushed every time so the shader never reads an unset value */
                vkCmdPushConstants(renderer.commands.buffer(), vk.dof_mix_layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                                   sizeof effect_depth_share, &effect_depth_share);
                vkCmdDraw(renderer.commands.buffer(), 3, 1, 0, 0);
                vkCmdSetViewport(renderer.commands.buffer(), 0, 1, &view);
                /* [rexglue-native-fx] 2026-11-11 fx1: the screen warp over the picture as the layer left it, blended by
                 * the heat mask (the game draws its heat haze right after its effects' blend back) */
                if (vk.heat_live && vk.warp_count >= 3u)                                 /* [rexglue-native-fx] */
                    draw_warp(&pass, &view, &whole);                                    /* [rexglue-native-fx] */
                vk.heat_live = 0;                                                       /* [rexglue-native-fx] */
            }
            renderer.commands.part_ends(NGL_VK_GPU_EFFECT_LAYER);
            if (dof) {
                VkViewport all = { 0.0f, 0.0f, (float)vk.width, (float)vk.height, 0.0f, 1.0f };
                VkDescriptorSet sets[2] = { vk.dof_quarter_set, vk.shadow_set };

                vkCmdEndRenderPass(renderer.commands.buffer());
                /* the blanket (the menus' blur) is wider than the depth of field: more rounds, the taps further apart.
                 * [rexglue-native-render] 2026-11-11 rn48m: three rounds 1.25 texels apart, sigma 3.72 quarter texels
                 * against the game's chain's 3.51 (post effect 10; RENDER-NOTES.md, 10:37 item 4); it was two rounds
                 * 2.0 apart: sigma 4.78, every odd texel skipped */
                /* [acct2-bro] 2026-11-13 rn64c: with the bands (dof_focus[4]), the game's own 13 taps */
                if (vk.dof_focus[3] > 0.0f || vk.blanket_rect_count)    /* [rexglue-native thread2]: or by view */
                    record_dof(3, 1.25f, 0);    /* [rexglue-native-render] 2026-11-11 rn48m: was (2, 2.0f) */
                else
                    record_dof(1, 1.5f, vk.dof_focus[4] > 0.0f);
                pass.renderPass = vk.overlay_pass;
                vkCmdBeginRenderPass(renderer.commands.buffer(), &pass, VK_SUBPASS_CONTENTS_INLINE);
                vkCmdSetViewport(renderer.commands.buffer(), 0, 1,
                                 &all);  /* over the whole target, as the blits took it */
                vkCmdSetScissor(renderer.commands.buffer(), 0, 1, &whole);
                vkCmdBindPipeline(renderer.commands.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, vk.dof_mix_pipeline);
                vkCmdBindDescriptorSets(renderer.commands.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, vk.dof_mix_layout,
                                        0, 2, sets, 0, NULL);
                vkCmdPushConstants(renderer.commands.buffer(), vk.dof_mix_layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                                   sizeof vk.dof_focus, vk.dof_focus);
                /* [rexglue-native thread2] 2026-11-24: by view (the menus' blur in split screen): the whole picture's
                 * mix only when it has something to draw (depth of field or its own blanket), then each view's mix
                 * under a scissor of its rectangle in the meshes' viewport, with its blanket and darkening */
                /* [rexglue-native thread2] 2026-11-24 rz: depth of field is on while near_depth is within the depth
                 * range from its far side: at most 1 in standard Z (ngl_vk.h: above 1 none), at least 0 reversed */
                if (!vk.blanket_rect_count || vk.dof_focus[3] > 0.0f ||
                    (renderer.depth_direction.is_reversed() ? vk.dof_focus[0] >= 0.0f : vk.dof_focus[0] <= 1.0f))
                    vkCmdDraw(renderer.commands.buffer(), 3, 1, 0, 0);
                for (uint32_t i = 0; i < vk.blanket_rect_count; i++) {
                    const float *r = vk.blanket_rects[i];
                    float focus[8];
                    float x0 = view.x + r[0] * view.width, y0 = view.y + r[1] * view.height;
                    float x1 = view.x + r[2] * view.width, y1 = view.y + r[3] * view.height;
                    VkRect2D part;

                    x0 = x0 < 0.0f ? 0.0f : x0;
                    y0 = y0 < 0.0f ? 0.0f : y0;
                    x1 = x1 > (float)vk.width ? (float)vk.width : x1;
                    y1 = y1 > (float)vk.height ? (float)vk.height : y1;
                    if (x1 - x0 < 1.0f || y1 - y0 < 1.0f)
                        continue;
                    part.offset.x = (int32_t)(x0 + 0.5f);
                    part.offset.y = (int32_t)(y0 + 0.5f);
                    part.extent.width = (uint32_t)(x1 + 0.5f) - (uint32_t)part.offset.x;
                    part.extent.height = (uint32_t)(y1 + 0.5f) - (uint32_t)part.offset.y;
                    memcpy(focus, vk.dof_focus, sizeof focus);
                    focus[3] = vk.blanket_amounts[i];
                    focus[4] = 0.0f;    /* the blanket alone: no bands */
                    focus[7] = vk.blanket_dims[i];
                    vkCmdSetScissor(renderer.commands.buffer(), 0, 1, &part);
                    vkCmdPushConstants(renderer.commands.buffer(), vk.dof_mix_layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                                       sizeof focus, focus);
                    vkCmdDraw(renderer.commands.buffer(), 3, 1, 0, 0);
                }
                if (vk.blanket_rect_count)
                    vkCmdSetScissor(renderer.commands.buffer(), 0, 1, &whole);
                vkCmdSetViewport(renderer.commands.buffer(), 0, 1, &view);
            }
            renderer.commands.part_ends(NGL_VK_GPU_DEPTH_OF_FIELD);
            if (by_view) {
                /* [rexglue-native thread2] 2026-12-01 P16 #11: as the whole picture's block below, step by step
                 * (the tint's draw, the sky glow, the quads under the effects, the afterimage, the motion blur, post
                 * effect 7), each step's draw repeated for every view given numbers, under its scissor; the copies
                 * between the steps stay whole */
                VkViewport all = { 0.0f, 0.0f, (float)vk.width, (float)vk.height, 0.0f, 1.0f };
                int lookup = renderer.textures.has(vk.lookup_table);
                int history = vk.motion_on && last_frame_is_kept();
                VkDescriptorSet sets[4] = { vk.post_copy_set, vk.shadow_set, vk.post_history_set,
                                            lookup ? renderer.textures.set(vk.lookup_table) : vk.post_copy_set };
                float view_tint[NGL_VK_POST_VIEWS][32], view_motion[NGL_VK_POST_VIEWS][32];
                float view_film[NGL_VK_POST_VIEWS][32];
                VkRect2D view_part[NGL_VK_POST_VIEWS];
                int view_on[NGL_VK_POST_VIEWS], any_motion = 0, any_film = 0, any_after = 0;

                for (int v = 0; v < NGL_VK_POST_VIEWS; v++) {
                    view_on[v] = (vk.post_view_mask & (1u << v)) &&
                                 post_view_scissor(&view, vk.post_view_rect[v], &view_part[v]);
                    if (!view_on[v])
                        continue;
                    post_view_numbers(vk.post_view_tint[v], history, renderer.depth_direction.is_reversed(),
                                      view_tint[v], view_motion[v], view_film[v], lookup);
                    any_motion |= view_motion[v][10] > 0.0f;
                    any_film |= vk.post_view_tint[v][20] > 0.0f;
                    any_after |= vk.post_view_after[v][0] > 0.0f && vk.after_image && vk.after_set;
                }
                vkCmdEndRenderPass(renderer.commands.buffer());
                record_post_copy();
                pass.renderPass = vk.overlay_pass;
                vkCmdBeginRenderPass(renderer.commands.buffer(), &pass, VK_SUBPASS_CONTENTS_INLINE);
                vkCmdSetViewport(renderer.commands.buffer(), 0, 1, &all);
                vkCmdBindPipeline(renderer.commands.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, vk.tint_pipeline);
                vkCmdBindDescriptorSets(renderer.commands.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, vk.tint_layout, 0,
                                        4, sets, 0, NULL);
                for (int v = 0; v < NGL_VK_POST_VIEWS; v++) {
                    if (!view_on[v])
                        continue;
                    vkCmdSetScissor(renderer.commands.buffer(), 0, 1, &view_part[v]);
                    vkCmdPushConstants(renderer.commands.buffer(), vk.tint_layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                                       sizeof view_tint[v], view_tint[v]);
                    vkCmdDraw(renderer.commands.buffer(), 3, 1, 0, 0);
                }
                vkCmdSetScissor(renderer.commands.buffer(), 0, 1, &whole);
                if (glow)
                    draw_glow(&pass, &view, &whole, 1);
                if (renderer.quads.has_any_under_effects() && (any_after || any_film))      /* rn47i */
                    draw_quads_under_effects(&view, &whole);
                if (any_after) {    /* rn47g, by view: one kept picture, each view's share and inset in its part */
                    VkDescriptorSet after_sets[4] = { sets[0], sets[1], vk.after_set, sets[3] };

                    vkCmdEndRenderPass(renderer.commands.buffer());
                    record_film_copy();
                    if (!vk.after_frame)
                        record_after_copy();
                    for (int half = 0; half < 2; half++) {
                        vkCmdBeginRenderPass(renderer.commands.buffer(), &pass, VK_SUBPASS_CONTENTS_INLINE);
                        vkCmdSetViewport(renderer.commands.buffer(), 0, 1, &all);
                        vkCmdBindPipeline(renderer.commands.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS,
                                          vk.tint_pipeline);
                        vkCmdBindDescriptorSets(renderer.commands.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS,
                                                vk.tint_layout, 0, 4, after_sets, 0, NULL);
                        for (int v = 0; v < NGL_VK_POST_VIEWS; v++) {
                            float after_constants[32];

                            if (!view_on[v] || !(vk.post_view_after[v][0] > 0.0f))
                                continue;
                            memset(after_constants, 0, sizeof after_constants);
                            memcpy(after_constants, view_film[v], 12 * sizeof(float));
                            after_constants[10] = vk.post_view_after[v][0];
                            after_constants[24] = half == 0 ? (vk.post_view_after[v][1] > 0.0f
                                                                   ? vk.post_view_after[v][1] : 1.0e-6f)
                                                            : 0.0f;
                            vkCmdSetScissor(renderer.commands.buffer(), 0, 1, &view_part[v]);
                            vkCmdPushConstants(renderer.commands.buffer(), vk.tint_layout, VK_SHADER_STAGE_FRAGMENT_BIT,
                                               0, sizeof after_constants, after_constants);
                            vkCmdDraw(renderer.commands.buffer(), 3, 1, 0, 0);
                        }
                        if (half == 0) {
                            vkCmdEndRenderPass(renderer.commands.buffer());
                            record_after_copy();
                        }
                    }
                }
                for (int step = 0; step < 2; step++) {
                    if (step == 0 ? !any_motion : !any_film)
                        continue;
                    vkCmdEndRenderPass(renderer.commands.buffer());
                    record_film_copy();
                    vkCmdBeginRenderPass(renderer.commands.buffer(), &pass, VK_SUBPASS_CONTENTS_INLINE);
                    vkCmdSetViewport(renderer.commands.buffer(), 0, 1, &all);
                    vkCmdBindPipeline(renderer.commands.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, vk.tint_pipeline);
                    vkCmdBindDescriptorSets(renderer.commands.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, vk.tint_layout,
                                            0, 4, sets, 0, NULL);
                    for (int v = 0; v < NGL_VK_POST_VIEWS; v++) {
                        const float *numbers = step == 0 ? view_motion[v] : view_film[v];

                        if (!view_on[v] || (step == 0 ? !(numbers[10] > 0.0f) : !(vk.post_view_tint[v][20] > 0.0f)))
                            continue;
                        vkCmdSetScissor(renderer.commands.buffer(), 0, 1, &view_part[v]);
                        vkCmdPushConstants(renderer.commands.buffer(), vk.tint_layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                                           32 * sizeof(float), numbers);
                        vkCmdDraw(renderer.commands.buffer(), 3, 1, 0, 0);
                    }
                }
                vkCmdSetScissor(renderer.commands.buffer(), 0, 1, &whole);
                vkCmdSetViewport(renderer.commands.buffer(), 0, 1, &view);
            } else if (tint) {
                VkViewport all = { 0.0f, 0.0f, (float)vk.width, (float)vk.height, 0.0f, 1.0f };
                /* set 3, the color look-up's table: any set when there is none (the shader doesn't read it) */
                int lookup = renderer.textures.has(vk.lookup_table);
                VkDescriptorSet sets[4] = { vk.post_copy_set, vk.shadow_set, vk.post_history_set,
                                            lookup ? renderer.textures.set(vk.lookup_table) : vk.post_copy_set };

                vkCmdEndRenderPass(renderer.commands.buffer());
                record_post_copy();
                /* the last frame's share only when post_history holds the last frame (a motion blur that starts
                 * blends nothing in its first frame) */
                if (!vk.motion_on || !last_frame_is_kept())
                    vk.tint[10] = 0.0f;
                pass.renderPass = vk.overlay_pass;
                vkCmdBeginRenderPass(renderer.commands.buffer(), &pass, VK_SUBPASS_CONTENTS_INLINE);
                vkCmdSetViewport(renderer.commands.buffer(), 0, 1, &all);
                vkCmdSetScissor(renderer.commands.buffer(), 0, 1, &whole);
                vkCmdBindPipeline(renderer.commands.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, vk.tint_pipeline);
                if (!lookup)
                    vk.tint[11] = 0.0f;
                vkCmdBindDescriptorSets(renderer.commands.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, vk.tint_layout, 0,
                                        4, sets, 0, NULL);
                /* rn41b: post effect 7 not in this draw: its own after it (film_constants: the tint pass's
                 * neutral numbers, nothing kept in front, and its own) */
                memset(film_constants, 0, sizeof film_constants);
                /* [rexglue-native thread2] 2026-11-24 rz: keep_depth past every depth on the far side of the
                 * test (tint.frag: in front is under it, or over it reversed), so nothing is kept */
                film_constants[7] = renderer.depth_direction.is_reversed() ? 2.0f : -1.0f;
                film_constants[8] = 1.0f;
                film_constants[9] = 1.0f;
                memcpy(film_constants + 12, vk.tint + 12, 12 * sizeof(float));
                vk.tint[20] = 0.0f;
                /* rn41g: nor the motion blur: its own, before post effect 7's */
                memcpy(motion_constants, film_constants, sizeof motion_constants);
                motion_constants[10] = vk.tint[10];
                motion_constants[20] = 0.0f;
                vk.tint[10] = 0.0f;
                vkCmdPushConstants(renderer.commands.buffer(), vk.tint_layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                                   sizeof vk.tint, vk.tint);
                vkCmdDraw(renderer.commands.buffer(), 3, 1, 0, 0);
                if (glow)   /* [rexglue-native] 2026-11-10: the sky glow, of the picture as the tint left it */
                    draw_glow(&pass, &view, &whole, 1);
                /* rn41g: then the motion blur and post effect 7, each over the whole 3D, the scenes in front
                 * included (the game's concussion blurs its gun): the target copied again and drawn back. The
                 * quads come after them (the game's crosshair stays sharp), and the last frame's picture is kept
                 * after the quads (its compass trails: its motion blur's last frame holds the HUD) */
                /* [rexglue-native] 2026-11-11 rn47g: post effect 4 as the game draws it (ngl_vk_set_afterimage; the
                 * game: decomp 0x82149950), before post effect 7's draw: the picture so far copied (post_copy);
                 * first its shader drawn with the coordinates drawn in, which the game draws into its kept picture
                 * and ngl_vk draws over the target and copies into after_image; then the same over the target with
                 * plain coordinates, which is the tint's mix with "the last frame" with after_image as that frame.
                 * The tint pass's other numbers are neutral in both (film_constants', without post effect 7's). */
                if (renderer.quads.has_any_under_effects() && (after || film))      /* rn47i */
                    draw_quads_under_effects(&view, &whole);
                if (after) {
                    VkDescriptorSet after_sets[4] = { sets[0], sets[1], vk.after_set, sets[3] };
                    float after_constants[32];  /* [waw-decomp] 2026-11-11: 32 (was 28): the film tweak's four 0 */

                    memset(after_constants, 0, sizeof after_constants);
                    memcpy(after_constants, film_constants, 12 * sizeof(float));
                    after_constants[10] = vk.after_share;
                    after_constants[24] = vk.after_inset > 0.0f ? vk.after_inset : 1.0e-6f;
                    vkCmdEndRenderPass(renderer.commands.buffer());
                    record_film_copy();
                    if (!vk.after_frame)    /* the first time ever: the kept picture starts as this frame's */
                        record_after_copy();
                    for (int half = 0; half < 2; half++) {
                        vkCmdBeginRenderPass(renderer.commands.buffer(), &pass, VK_SUBPASS_CONTENTS_INLINE);
                        vkCmdSetViewport(renderer.commands.buffer(), 0, 1, &all);
                        vkCmdSetScissor(renderer.commands.buffer(), 0, 1, &whole);
                        vkCmdBindPipeline(renderer.commands.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS,
                                          vk.tint_pipeline);
                        vkCmdBindDescriptorSets(renderer.commands.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS,
                                                vk.tint_layout, 0, 4, after_sets, 0, NULL);
                        vkCmdPushConstants(renderer.commands.buffer(), vk.tint_layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                                           sizeof after_constants, after_constants);
                        vkCmdDraw(renderer.commands.buffer(), 3, 1, 0, 0);
                        if (half == 0) {
                            vkCmdEndRenderPass(renderer.commands.buffer());
                            record_after_copy();
                            after_constants[24] = 0.0f;     /* the second draw: plain coordinates */
                        }
                    }
                }
                for (int step = 0; step < 2; step++) {
                    const float *constants = step == 0 ? (motion ? motion_constants : NULL)
                                                       : (film ? film_constants : NULL);

                    if (!constants)
                        continue;
                    vkCmdEndRenderPass(renderer.commands.buffer());
                    record_film_copy();
                    vkCmdBeginRenderPass(renderer.commands.buffer(), &pass, VK_SUBPASS_CONTENTS_INLINE);
                    vkCmdSetViewport(renderer.commands.buffer(), 0, 1, &all);
                    vkCmdSetScissor(renderer.commands.buffer(), 0, 1, &whole);
                    vkCmdBindPipeline(renderer.commands.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, vk.tint_pipeline);
                    vkCmdBindDescriptorSets(renderer.commands.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, vk.tint_layout,
                                            0, 4, sets, 0, NULL);
                    vkCmdPushConstants(renderer.commands.buffer(), vk.tint_layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                                       sizeof film_constants, constants);
                    vkCmdDraw(renderer.commands.buffer(), 3, 1, 0, 0);
                }
                vkCmdSetViewport(renderer.commands.buffer(), 0, 1, &view);
            }
            if (glow && !tint)  /* [rexglue-native] 2026-11-10: a frame with a sky glow and no tint */
                draw_glow(&pass, &view, &whole, 0);
            renderer.commands.part_ends(NGL_VK_GPU_POST_EFFECTS);
        } else if (vk.draw_count) {
            draw_meshes(2);
            renderer.commands.part_ends(NGL_VK_GPU_SOLID_SCENE);
        }

        if (scene_is_apart)
            go_on_over_shown_picture(&pass, &view, &whole, screen_width, screen_height);
        /* each run of corners with one texture, with that texture's set */
        renderer.quads.bind();
        while (renderer.quads.next() < renderer.quads.end()) {
            const uint32_t texture = renderer.quads.next_texture();
            VkDescriptorSet set = quad_picture(texture);

            /* [rexglue-native] 2026-11-11 rn47o: the picture so far (NGL_VK_THIS_FRAME), in a frame with meshes (the
             * target can be taken up again by the overlay pass): the pass ended, the target copied into post_copy
             * and the quads gone on with in the overlay pass */
            if (texture == NGL_VK_THIS_FRAME && halves && vk.post_copy && vk.post_copy_set && vk.overlay_pass &&
                pass.renderPass != vk.render_pass && pass.renderPass != vk.opaque_pass) {
                vkCmdEndRenderPass(renderer.commands.buffer());
                record_this_frame_copy();
                pass.renderPass = vk.overlay_pass;      /* the target as it was left, whichever pass that was */
                vkCmdBeginRenderPass(renderer.commands.buffer(), &pass, VK_SUBPASS_CONTENTS_INLINE);
                vkCmdSetViewport(renderer.commands.buffer(), 0, 1, &view);
                vkCmdSetScissor(renderer.commands.buffer(), 0, 1, &whole);
                renderer.quads.bind();
                set = vk.post_copy_set;
            }
            renderer.quads.draw_next_run(set, renderer.quads.end());
        }
    }
    vkCmdEndRenderPass(renderer.commands.buffer());
    if (motion)  /* rn41g: the whole picture, the quads included, kept for the next frame's motion blur */
        record_history_copy();
    if (!motion && vk.keep_frame && vk.post_history)    /* [rexglue-native] 2026-11-11 rn47n: or for its quads */
        record_history_copy();
    renderer.commands.part_ends(NGL_VK_GPU_QUADS);
    vk.warp_count = 0;      /* [rexglue-native-fx] 2026-11-11 fx1: a warp is the frame's it was given for */
    return submit_and_show(showing, window_image);
}

/* [rexglue-native thread2] 2026-11-24: one frame (draw_recorded), marked as being recorded from its start to its
 * submit whichever way it returns, so ngl_vk_set_target_size called from inside it (an overlay's callback, say)
 * refuses instead of freeing what the frame's commands use */
static int draw(const void *pixels, uint32_t width, uint32_t height, uint32_t pitch,
                const struct ngl_vk_vertex *quad_vertices, uint32_t vertex_count,
                float screen_width, float screen_height)
{
    int result;

    renderer.commands.set_recording_frame(true);
    result = draw_recorded(pixels, width, height, pitch, quad_vertices, vertex_count, screen_width, screen_height);
    renderer.commands.set_recording_frame(false);
    return result;
}
