/* Part of ngl_vk.cpp (included there, in order; lines 14148-14443 of the one-file version): shutting the renderer down. */

void ngl_vk_shutdown(void)
{
    if (renderer.gpu.device()) {
        renderer.gpu.wait_until_idle();
        renderer.pipeline_cache.end();  /* [rexglue-native thread2] 2026-12-07 vkcache: the last save, then the cache */
#if defined(NGL_VK_GRASS_SIZED)
        ngl_vk_set_grass_capacity(0, 0);    /* [rexglue-native thread2] 2026-12-01 tr8: the grass arrays */
#endif
        renderer.swapchain.destroy();
        renderer.window_overlay.destroy();
        renderer.window_readback.free_buffer();
        renderer.game_picture.destroy();
        renderer.window_color_table.free_image();
        renderer.window_sharpening.destroy();
        renderer.shown_picture.destroy();
        msaa_free();            /* [acct2-bro] 2026-11-22 rn113: MSAA's parts (made only when asked) */
        effect_count_free();    /* [acct2-bro] 2026-11-22 rn114 */
        renderer.depth_probe.destroy();
        renderer.grass_twin.destroy();
        renderer.device_loss_probe.destroy();
        renderer.pixel_probe.destroy();
        renderer.lamp_lights.destroy();
        renderer.sea_water.destroy();
        renderer.cut_outs.destroy();
        renderer.picture_output.destroy();
        renderer.color_table_pass.destroy();
        renderer.textures.destroy();
        renderer.texture_uploads.destroy();
        renderer.geometry.destroy();
        vkDestroyPipeline(renderer.gpu.device(), vk.mesh_pipeline, NULL);
        vkDestroyPipeline(renderer.gpu.device(), vk.mesh_cull_pipeline[0], NULL);  /* [acct2-bro] 2026-11-13 rn69a */
        vkDestroyPipeline(renderer.gpu.device(), vk.mesh_cull_pipeline[1], NULL);  /* [acct2-bro] */
        vkDestroyPipeline(renderer.gpu.device(), vk.mesh_blend_pipeline, NULL);
        vkDestroyPipeline(renderer.gpu.device(), vk.mesh_add_pipeline, NULL);
        vkDestroyPipeline(renderer.gpu.device(), vk.mesh_subtract_pipeline, NULL);
        vkDestroyPipeline(renderer.gpu.device(), vk.mesh_premultiplied_pipeline,
                          NULL);  /* [acct2-bro] 2026-11-22 defect E */
        vk.mesh_premultiplied_pipeline = VK_NULL_HANDLE;
        vkDestroyPipeline(renderer.gpu.device(), vk.mesh_multiply_pipeline, NULL);  /* [waw-decomp] */
        vkDestroyPipeline(renderer.gpu.device(), vk.mesh_decal_pipeline, NULL);  /* [rexglue-native stlo 2026-11-16] */
        vkDestroyPipeline(renderer.gpu.device(), vk.mesh_decal_alpha_pipeline,
                          NULL);  /* [rexglue-native stlo 2026-11-16] */
        vkDestroyPipeline(renderer.gpu.device(), vk.mesh_decal_depth_pipeline,
                          NULL);  /* [rexglue-native stlo 2026-11-17] */
        vkDestroyPipeline(renderer.gpu.device(), vk.mesh_mark_pipeline, NULL);  /* impactmark */
        vk.mesh_mark_pipeline = VK_NULL_HANDLE;
        vkDestroyPipeline(renderer.gpu.device(), vk.mesh_product_pipeline, NULL);  /* oldclasses batch 5 */
        vk.mesh_product_pipeline = VK_NULL_HANDLE;
        vkDestroyPipeline(renderer.gpu.device(), vk.mesh_blend_depth_pipeline, NULL);  /* oldclasses batch 8 */
        vk.mesh_blend_depth_pipeline = VK_NULL_HANDLE;
        {   /* oldclasses batch 9 */
            VkPipeline *const batch9[] = { &vk.mesh_depth_only_pipeline, &vk.mesh_alpha_behind_pipeline,
                                           &vk.mesh_add_behind_pipeline, &vk.mesh_subtract_behind_pipeline,
                                           &vk.mesh_opaque_depth_pipeline };

            for (size_t k = 0; k < sizeof batch9 / sizeof batch9[0]; k++) {
                vkDestroyPipeline(renderer.gpu.device(), *batch9[k], NULL);
                *batch9[k] = VK_NULL_HANDLE;
            }
        }
        vkDestroyPipeline(renderer.gpu.device(), vk.mesh_heat_pipeline, NULL);  /* [rexglue-native-fx] 2026-11-11 fx1 */
        vkDestroyPipeline(renderer.gpu.device(), vk.mesh_heat_add_pipeline, NULL);  /* [clock-effects-audit] 2026-12-22 */
        renderer.camo_paint.destroy();
        vkDestroyPipeline(renderer.gpu.device(), vk.layer_msaa_pipeline,
                          NULL);  /* [acct2-bro] 2026-11-28 proven1128 (3) */
        vk.layer_msaa_pipeline = VK_NULL_HANDLE;
        for (int k = 0; k < 2; k++) {   /* oldclasses batch 11 */
            vkDestroyPipeline(renderer.gpu.device(), vk.water_msaa_pipeline[k], NULL);
            vk.water_msaa_pipeline[k] = VK_NULL_HANDLE;
        }
        vkDestroyPipeline(renderer.gpu.device(), vk.mesh_shadow_pipeline, NULL);
        vkDestroyPipelineLayout(renderer.gpu.device(), vk.mesh_layout, NULL);
        if (vk.shadow_uniform_memory)
            vkUnmapMemory(renderer.gpu.device(), vk.shadow_uniform_memory);
        vkDestroyBuffer(renderer.gpu.device(), vk.shadow_uniform, NULL);
        vkFreeMemory(renderer.gpu.device(), vk.shadow_uniform_memory, NULL);
        if (vk.draw_light_memory)
            vkUnmapMemory(renderer.gpu.device(), vk.draw_light_memory);
        vkDestroyBuffer(renderer.gpu.device(), vk.draw_lights, NULL);
        vkFreeMemory(renderer.gpu.device(), vk.draw_light_memory, NULL);
        vkDestroyDescriptorPool(renderer.gpu.device(), vk.shadow_pool, NULL);
        vkDestroyDescriptorSetLayout(renderer.gpu.device(), vk.shadow_set_layout, NULL);
        vkDestroySampler(renderer.gpu.device(), vk.shadow_sampler, NULL);
        for (uint32_t map = 0; map < NGL_VK_SUN_SHADOWS; map++) {  /* [rexglue-native thread2] 2026-11-24 split */
            vkDestroyFramebuffer(renderer.gpu.device(), vk.shadow_framebuffers[map], NULL);
            vkDestroyImageView(renderer.gpu.device(), vk.shadow_views[map], NULL);     /* shadow_view is views[0] */
        }
        vkDestroyRenderPass(renderer.gpu.device(), vk.shadow_pass, NULL);
        vkDestroyImage(renderer.gpu.device(), vk.shadow_image, NULL);
        vkFreeMemory(renderer.gpu.device(), vk.shadow_memory, NULL);
        if (vk.grass_constant_memory)
            vkUnmapMemory(renderer.gpu.device(), vk.grass_constant_memory);
        if (vk.grass_vertex_memory)
            vkUnmapMemory(renderer.gpu.device(), vk.grass_vertex_memory);
        if (vk.grass_index_memory)
            vkUnmapMemory(renderer.gpu.device(), vk.grass_index_memory);
        vkDestroyBuffer(renderer.gpu.device(), vk.grass_constants, NULL);
        if (vk.grass_extra_constant_memory)     /* [rexglue-native thread2] 2026-11-24 split */
            vkUnmapMemory(renderer.gpu.device(), vk.grass_extra_constant_memory);
        vkDestroyBuffer(renderer.gpu.device(), vk.grass_extra_constants, NULL);
        vkFreeMemory(renderer.gpu.device(), vk.grass_extra_constant_memory, NULL);
        vkDestroyBuffer(renderer.gpu.device(), vk.grass_vertices, NULL);
        vkDestroyBuffer(renderer.gpu.device(), vk.grass_indices, NULL);
        vkFreeMemory(renderer.gpu.device(), vk.grass_constant_memory, NULL);
        vkFreeMemory(renderer.gpu.device(), vk.grass_vertex_memory, NULL);
        vkFreeMemory(renderer.gpu.device(), vk.grass_index_memory, NULL);
        vkDestroyPipeline(renderer.gpu.device(), vk.grass_pipeline, NULL);
        vkDestroyPipelineLayout(renderer.gpu.device(), vk.grass_layout, NULL);
        vkDestroyDescriptorPool(renderer.gpu.device(), vk.grass_pool, NULL);
        vkDestroyDescriptorSetLayout(renderer.gpu.device(), vk.grass_set_layout, NULL);
        renderer.quads.destroy();
        renderer.empty_cube.destroy();      /* (its set goes with the pool) */
        renderer.picture_sets.destroy();
        renderer.picture_set_layout.destroy();
        renderer.samplers.destroy();
        renderer.draw_filters.destroy();    /* (these three: nothing unless a draw used them) */
        renderer.draw_addressing.destroy();
        renderer.draw_sampling.destroy();
        if (vk.readback_memory)
            vkUnmapMemory(renderer.gpu.device(), vk.readback_memory);
        vkDestroyBuffer(renderer.gpu.device(), vk.readback, NULL);
        vkFreeMemory(renderer.gpu.device(), vk.readback_memory, NULL);
        vkDestroyPipeline(renderer.gpu.device(), vk.tint_pipeline, NULL);
        vkDestroyPipelineLayout(renderer.gpu.device(), vk.tint_layout, NULL);
        vkDestroyImageView(renderer.gpu.device(), vk.post_copy_view, NULL);
        vkDestroyImage(renderer.gpu.device(), vk.post_copy, NULL);
        vkFreeMemory(renderer.gpu.device(), vk.post_copy_memory, NULL);
        vkDestroyImageView(renderer.gpu.device(), vk.post_history_view, NULL);
        vkDestroyImage(renderer.gpu.device(), vk.post_history, NULL);
        vkFreeMemory(renderer.gpu.device(), vk.post_history_memory, NULL);
        /* [rexglue-native] 2026-11-11 rn47g: the afterimage's kept picture; null handles where it wasn't made */
        vkDestroyImageView(renderer.gpu.device(), vk.after_view, NULL);
        vkDestroyImage(renderer.gpu.device(), vk.after_image, NULL);
        vkFreeMemory(renderer.gpu.device(), vk.after_memory, NULL);
        /* [rexglue-native] 2026-11-11 rn48b: and its quarter-size one */
        vkDestroyImageView(renderer.gpu.device(), vk.after_small_view, NULL);
        vkDestroyImage(renderer.gpu.device(), vk.after_small_image, NULL);
        vkFreeMemory(renderer.gpu.device(), vk.after_small_memory, NULL);
        /* [rexglue-native-fx] 2026-11-11 fx1: the screen warp (make_heat); null handles where it wasn't made */
        vkDestroyPipeline(renderer.gpu.device(), vk.heat_pipeline, NULL);
        vkDestroyPipelineLayout(renderer.gpu.device(), vk.heat_layout, NULL);
        vkDestroyDescriptorPool(renderer.gpu.device(), vk.heat_pool, NULL);
        vkDestroyFramebuffer(renderer.gpu.device(), vk.heat_framebuffer, NULL);
        vkDestroyImageView(renderer.gpu.device(), vk.heat_mask_view, NULL);
        vkDestroyImage(renderer.gpu.device(), vk.heat_mask, NULL);
        vkFreeMemory(renderer.gpu.device(), vk.heat_mask_memory, NULL);
        vkDestroyBuffer(renderer.gpu.device(), vk.warp_buffer, NULL);
        vkFreeMemory(renderer.gpu.device(), vk.warp_memory, NULL);
        free(vk.warp_corners);
        vk.warp_corners = NULL;
        vk.heat_ready = 0;
        /* [rexglue-native] 2026-11-10: the effect layer (make_effect_layer); null handles where it wasn't made */
        vkDestroyPipeline(renderer.gpu.device(), vk.effect_fill_pipeline, NULL);
        vkDestroyPipeline(renderer.gpu.device(), vk.effect_back_pipeline, NULL);
        vkDestroyDescriptorPool(renderer.gpu.device(), vk.effect_pool, NULL);
        vkDestroyFramebuffer(renderer.gpu.device(), vk.effect_framebuffer, NULL);
        vkDestroyRenderPass(renderer.gpu.device(), vk.effect_fill_pass, NULL);
        vkDestroyRenderPass(renderer.gpu.device(), vk.effect_pass, NULL);
        vkDestroyImageView(renderer.gpu.device(), vk.effect_color_view, NULL);
        vkDestroyImageView(renderer.gpu.device(), vk.effect_depth_view, NULL);
        vkDestroyImage(renderer.gpu.device(), vk.effect_color, NULL);
        vkDestroyImage(renderer.gpu.device(), vk.effect_depth, NULL);
        vkFreeMemory(renderer.gpu.device(), vk.effect_color_memory, NULL);
        vkFreeMemory(renderer.gpu.device(), vk.effect_depth_memory, NULL);
        /* [rexglue-native] 2026-11-10: the sky glow (make_glow); null handles where it wasn't made */
        vkDestroyPipeline(renderer.gpu.device(), vk.glow_first_pipeline, NULL);
        vkDestroyPipeline(renderer.gpu.device(), vk.glow_blur_pipeline, NULL);
        vkDestroyPipeline(renderer.gpu.device(), vk.glow_add_pipeline, NULL);
        /* [cod2-native] 2026-11-24: the IW bloom and sky bleed (make_bloom); null handles where not made */
        vkDestroyPipeline(renderer.gpu.device(), vk.bloom_first_pipeline, NULL);
        vkDestroyPipeline(renderer.gpu.device(), vk.bloom_blur_pipeline, NULL);
        vkDestroyPipeline(renderer.gpu.device(), vk.bloom_bleed_pipeline, NULL);
        vkDestroyPipelineLayout(renderer.gpu.device(), vk.bloom_layout, NULL);
        vkDestroyPipelineLayout(renderer.gpu.device(), vk.glow_layout, NULL);
        vkDestroyDescriptorPool(renderer.gpu.device(), vk.glow_pool, NULL);
        vkDestroySampler(renderer.gpu.device(), vk.glow_sampler, NULL);
        for (uint32_t i = 0; i < 2; i++) {
            vkDestroyFramebuffer(renderer.gpu.device(), vk.glow_framebuffer[i], NULL);
            vkDestroyImageView(renderer.gpu.device(), vk.glow_view[i], NULL);
            vkDestroyImage(renderer.gpu.device(), vk.glow_image[i], NULL);
            vkFreeMemory(renderer.gpu.device(), vk.glow_memory[i], NULL);
        }
        vkDestroyPipeline(renderer.gpu.device(), vk.dof_blur_pipeline, NULL);
        vkDestroyPipeline(renderer.gpu.device(), vk.dof_mix_pipeline, NULL);
        vkDestroyPipelineLayout(renderer.gpu.device(), vk.dof_blur_layout, NULL);
        vkDestroyPipelineLayout(renderer.gpu.device(), vk.dof_mix_layout, NULL);
        vkDestroyFramebuffer(renderer.gpu.device(), vk.dof_quarter_framebuffer, NULL);
        vkDestroyFramebuffer(renderer.gpu.device(), vk.dof_temp_framebuffer, NULL);
        vkDestroyRenderPass(renderer.gpu.device(), vk.dof_blur_pass, NULL);
        vkDestroyRenderPass(renderer.gpu.device(), vk.overlay_pass, NULL);
        vkDestroyImageView(renderer.gpu.device(), vk.dof_half_view, NULL);
        vkDestroyImageView(renderer.gpu.device(), vk.dof_quarter_view, NULL);
        vkDestroyImageView(renderer.gpu.device(), vk.dof_temp_view, NULL);
        vkDestroyImage(renderer.gpu.device(), vk.dof_half, NULL);
        vkDestroyImage(renderer.gpu.device(), vk.dof_quarter, NULL);
        vkDestroyImage(renderer.gpu.device(), vk.dof_temp, NULL);
        vkFreeMemory(renderer.gpu.device(), vk.dof_half_memory, NULL);
        vkFreeMemory(renderer.gpu.device(), vk.dof_quarter_memory, NULL);
        vkFreeMemory(renderer.gpu.device(), vk.dof_temp_memory, NULL);
        vkDestroySampler(renderer.gpu.device(), vk.soft_sampler, NULL);
        vkDestroyImageView(renderer.gpu.device(), vk.soft_depth_view, NULL);
        vkDestroyImage(renderer.gpu.device(), vk.soft_depth, NULL);
        vkFreeMemory(renderer.gpu.device(), vk.soft_depth_memory, NULL);
        vkDestroyRenderPass(renderer.gpu.device(), vk.opaque_pass, NULL);
        vkDestroyRenderPass(renderer.gpu.device(), vk.blend_pass, NULL);
        vkDestroyFramebuffer(renderer.gpu.device(), vk.framebuffer, NULL);
        vkDestroyRenderPass(renderer.gpu.device(), vk.render_pass, NULL);
        vkDestroyImageView(renderer.gpu.device(), vk.target_view, NULL);
        vkDestroyImage(renderer.gpu.device(), vk.target, NULL);
        vkFreeMemory(renderer.gpu.device(), vk.target_memory, NULL);
        vkDestroyImageView(renderer.gpu.device(), vk.depth_view, NULL);
        vkDestroyImage(renderer.gpu.device(), vk.depth, NULL);
        vkFreeMemory(renderer.gpu.device(), vk.depth_memory, NULL);
        renderer.commands.destroy();
        renderer.gpu.destroy_device();
    }
    renderer.swapchain.destroy_surface();
    renderer.gpu.destroy_instance();
    free(vk.draws);
    msaa_recipe.kept = 0;   /* [rexglue-native thread2] 2026-11-24: its layout went with the device's parts */
    memset(&vk, 0, sizeof vk);
    /* what was made or asked for without a device too */
    renderer.meshes.destroy();
    renderer.geometry.forget_this_start();
    renderer.frame_corners.forget_this_start();
    renderer.quads.forget_frame_settings();
    renderer.pipeline_cache.forget_this_start();    /* [rexglue-native thread2] 2026-12-07 vkcache */
}
