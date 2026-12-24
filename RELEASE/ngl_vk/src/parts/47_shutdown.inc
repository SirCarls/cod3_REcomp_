/* Part of ngl_vk.c (included there, in order; lines 14148-14443 of the one-file version): shutting the renderer down. */

void ngl_vk_shutdown(void)
{
    uint32_t row;

    if (vk.device) {
        wait_until_idle();
        renderer.pipeline_cache.end();  /* [rexglue-native thread2] 2026-12-07 vkcache: the last save, then the cache */
#if defined(NGL_VK_GRASS_SIZED)
        ngl_vk_set_grass_capacity(0, 0);    /* [rexglue-native thread2] 2026-12-01 tr8: the grass arrays */
#endif
        free_swapchain();
        window_overlay_free();  /* [rexglue-native thread2] 2026-12-01 winfit: its render pass (the setting stays) */
        window_readback_free(); /* [rexglue-native thread2] winfit round 3: its buffer (the setting stays) */
        free_picture();
        window_ramp_free();     /* [acct2-ocr] 2026-11-13: the window's color table image (made only when used) */
        window_fx_free();       /* [acct2-fh] 2026-11-14: the window's CAS / FSR 1 parts (made only when used) */
        msaa_free();            /* [acct2-bro] 2026-11-22 rn113: MSAA's parts (made only when asked) */
        effect_count_free();    /* [acct2-bro] 2026-11-22 rn114 */
        probe_free();           /* [rexglue-native thread2] 2026-11-24: the depth probes' buffer (made only when used) */
        f1_free();              /* [thread2] tr7 F1: its twin, list and messenger */
        zprobe_free();          /* [rexglue-native thread2] 2026-12-01 weapon-p1: the one-pixel probe's (the same) */
        /* ngl_vk_output's (none of it made unless it was used) */
        vkDestroyFramebuffer(vk.device, vk.output_framebuffer, NULL);
        vkDestroyPipeline(vk.device, vk.output_pipeline, NULL);
        vkDestroyPipelineLayout(vk.device, vk.output_layout, NULL);
        vkDestroyRenderPass(vk.device, vk.output_pass, NULL);
        vkDestroyFence(vk.device, vk.output_done, NULL);
        if (vk.table_upload_memory)
            vkUnmapMemory(vk.device, vk.table_upload_memory);
        vkDestroyBuffer(vk.device, vk.table_upload, NULL);
        vkFreeMemory(vk.device, vk.table_upload_memory, NULL);
        vkDestroyImageView(vk.device, vk.table_view, NULL);
        vkDestroyImage(vk.device, vk.table_image, NULL);
        vkFreeMemory(vk.device, vk.table_memory, NULL);
        for (row = 1; row <= vk.texture_count; row++) {
            vkDestroyImageView(vk.device, vk.textures[row].view, NULL);
            vkDestroyImage(vk.device, vk.textures[row].image, NULL);
            vkFreeMemory(vk.device, vk.textures[row].memory, NULL);
        }
        {   /* [acct2-bro] 2026-11-28 pools1128: the grey picture (null handles when not made), the lists; the reuse
             * callback stays for a restart */
            ngl_vk_texture_reused_fn reused = pool.reused;
            void *reused_user = pool.reused_user;

            vkDestroyImageView(vk.device, pool.grey_view, NULL);
            vkDestroyImage(vk.device, pool.grey, NULL);
            vkFreeMemory(vk.device, pool.grey_memory, NULL);
            memset(&pool, 0, sizeof pool);
            pool.reused = reused;
            pool.reused_user = reused_user;
        }
        if (vk.mesh_corner_data)
            vkUnmapMemory(vk.device, vk.mesh_corner_memory);
        if (vk.mesh_index_data)
            vkUnmapMemory(vk.device, vk.mesh_index_memory);
        if (vk.staging_data)        /* side220 */
            vkUnmapMemory(vk.device, vk.staging_memory);
        vkDestroyBuffer(vk.device, vk.staging, NULL);
        vkFreeMemory(vk.device, vk.staging_memory, NULL);
        if (vk.texture_staging_data)    /* [rexglue-native] 2026-11-09: batched textures */
            vkUnmapMemory(vk.device, vk.texture_staging_memory);
        vkDestroyBuffer(vk.device, vk.texture_staging, NULL);
        vkFreeMemory(vk.device, vk.texture_staging_memory, NULL);
        vkDestroyBuffer(vk.device, vk.mesh_corners, NULL);
        vkDestroyBuffer(vk.device, vk.mesh_indices, NULL);
        vkFreeMemory(vk.device, vk.mesh_corner_memory, NULL);
        vkFreeMemory(vk.device, vk.mesh_index_memory, NULL);
        vkDestroyPipeline(vk.device, vk.mesh_pipeline, NULL);
        vkDestroyPipeline(vk.device, vk.mesh_cull_pipeline[0], NULL);  /* [acct2-bro] 2026-11-13 rn69a */
        vkDestroyPipeline(vk.device, vk.mesh_cull_pipeline[1], NULL);  /* [acct2-bro] */
        vkDestroyPipeline(vk.device, vk.mesh_blend_pipeline, NULL);
        vkDestroyPipeline(vk.device, vk.mesh_add_pipeline, NULL);
        vkDestroyPipeline(vk.device, vk.mesh_subtract_pipeline, NULL);
        vkDestroyPipeline(vk.device, vk.mesh_premultiplied_pipeline, NULL);  /* [acct2-bro] 2026-11-22 defect E */
        vk.mesh_premultiplied_pipeline = VK_NULL_HANDLE;
        vkDestroyPipeline(vk.device, vk.mesh_multiply_pipeline, NULL);  /* [waw-decomp] */
        vkDestroyPipeline(vk.device, vk.mesh_decal_pipeline, NULL);     /* [rexglue-native stlo 2026-11-16] */
        vkDestroyPipeline(vk.device, vk.mesh_decal_alpha_pipeline, NULL);   /* [rexglue-native stlo 2026-11-16] */
        vkDestroyPipeline(vk.device, vk.mesh_decal_depth_pipeline, NULL);   /* [rexglue-native stlo 2026-11-17] */
        vkDestroyPipeline(vk.device, vk.mesh_mark_pipeline, NULL);  /* impactmark */
        vk.mesh_mark_pipeline = VK_NULL_HANDLE;
        vkDestroyPipeline(vk.device, vk.mesh_product_pipeline, NULL);  /* oldclasses batch 5 */
        vk.mesh_product_pipeline = VK_NULL_HANDLE;
        vkDestroyPipeline(vk.device, vk.mesh_blend_depth_pipeline, NULL);  /* oldclasses batch 8 */
        vk.mesh_blend_depth_pipeline = VK_NULL_HANDLE;
        {   /* oldclasses batch 9 */
            VkPipeline *const batch9[] = { &vk.mesh_depth_only_pipeline, &vk.mesh_alpha_behind_pipeline,
                                           &vk.mesh_add_behind_pipeline, &vk.mesh_subtract_behind_pipeline,
                                           &vk.mesh_opaque_depth_pipeline };

            for (size_t k = 0; k < sizeof batch9 / sizeof batch9[0]; k++) {
                vkDestroyPipeline(vk.device, *batch9[k], NULL);
                *batch9[k] = VK_NULL_HANDLE;
            }
        }
        vkDestroyPipeline(vk.device, vk.mesh_heat_pipeline, NULL);      /* [rexglue-native-fx] 2026-11-11 fx1 */
        vkDestroyPipeline(vk.device, vk.mesh_heat_add_pipeline, NULL);  /* [clock-effects-audit] 2026-12-22 */
        for (int k = 0; k < 3; k++) {   /* [acct2-bro] 2026-11-22 Camo lane: the camo pass (make_camo) */
            vkDestroyPipeline(vk.device, vk.camo_pipeline[k], NULL);
            vkDestroyPipeline(vk.device, vk.camo_msaa_pipeline[k], NULL);
        }
        vkDestroyPipeline(vk.device, vk.layer_msaa_pipeline, NULL);   /* [acct2-bro] 2026-11-28 proven1128 (3) */
        vk.layer_msaa_pipeline = VK_NULL_HANDLE;
        for (int k = 0; k < 2; k++) {   /* oldclasses batch 11 */
            vkDestroyPipeline(vk.device, vk.water_msaa_pipeline[k], NULL);
            vk.water_msaa_pipeline[k] = VK_NULL_HANDLE;
        }
        vkDestroyPipeline(vk.device, vk.mesh_shadow_pipeline, NULL);
        vkDestroyPipelineLayout(vk.device, vk.mesh_layout, NULL);
        if (vk.shadow_uniform_memory)
            vkUnmapMemory(vk.device, vk.shadow_uniform_memory);
        vkDestroyBuffer(vk.device, vk.shadow_uniform, NULL);
        vkFreeMemory(vk.device, vk.shadow_uniform_memory, NULL);
        if (vk.draw_light_memory)
            vkUnmapMemory(vk.device, vk.draw_light_memory);
        vkDestroyBuffer(vk.device, vk.draw_lights, NULL);
        vkFreeMemory(vk.device, vk.draw_light_memory, NULL);
        vkDestroyDescriptorPool(vk.device, vk.shadow_pool, NULL);
        vkDestroyDescriptorSetLayout(vk.device, vk.shadow_set_layout, NULL);
        vkDestroySampler(vk.device, vk.shadow_sampler, NULL);
        for (uint32_t map = 0; map < NGL_VK_SUN_SHADOWS; map++) {  /* [rexglue-native thread2] 2026-11-24 split */
            vkDestroyFramebuffer(vk.device, vk.shadow_framebuffers[map], NULL);
            vkDestroyImageView(vk.device, vk.shadow_views[map], NULL);     /* shadow_view is views[0] */
        }
        vkDestroyRenderPass(vk.device, vk.shadow_pass, NULL);
        vkDestroyImage(vk.device, vk.shadow_image, NULL);
        vkFreeMemory(vk.device, vk.shadow_memory, NULL);
        if (vk.grass_constant_memory)
            vkUnmapMemory(vk.device, vk.grass_constant_memory);
        if (vk.grass_vertex_memory)
            vkUnmapMemory(vk.device, vk.grass_vertex_memory);
        if (vk.grass_index_memory)
            vkUnmapMemory(vk.device, vk.grass_index_memory);
        vkDestroyBuffer(vk.device, vk.grass_constants, NULL);
        if (vk.grass_extra_constant_memory)     /* [rexglue-native thread2] 2026-11-24 split */
            vkUnmapMemory(vk.device, vk.grass_extra_constant_memory);
        vkDestroyBuffer(vk.device, vk.grass_extra_constants, NULL);
        vkFreeMemory(vk.device, vk.grass_extra_constant_memory, NULL);
        vkDestroyBuffer(vk.device, vk.grass_vertices, NULL);
        vkDestroyBuffer(vk.device, vk.grass_indices, NULL);
        vkFreeMemory(vk.device, vk.grass_constant_memory, NULL);
        vkFreeMemory(vk.device, vk.grass_vertex_memory, NULL);
        vkFreeMemory(vk.device, vk.grass_index_memory, NULL);
        vkDestroyPipeline(vk.device, vk.grass_pipeline, NULL);
        vkDestroyPipelineLayout(vk.device, vk.grass_layout, NULL);
        vkDestroyDescriptorPool(vk.device, vk.grass_pool, NULL);
        vkDestroyDescriptorSetLayout(vk.device, vk.grass_set_layout, NULL);
        if (vk.vertex_memory)
            vkUnmapMemory(vk.device, vk.vertex_memory);
        vkDestroyBuffer(vk.device, vk.vertices, NULL);
        vkFreeMemory(vk.device, vk.vertex_memory, NULL);
        vkDestroyPipeline(vk.device, vk.quad_pipeline, NULL);
        if (vk.quad_add_pipeline)   /* [rexglue-native-render] 2026-11-11 rn48l */
            vkDestroyPipeline(vk.device, vk.quad_add_pipeline, NULL);
        vkDestroyPipelineLayout(vk.device, vk.quad_layout, NULL);
        vkDestroyPipeline(vk.device, vk.pipeline, NULL);
        vkDestroyPipelineLayout(vk.device, vk.pipeline_layout, NULL);
        vkDestroyImageView(vk.device, vk.empty_cube_view, NULL);   /* [rexglue-native] rn34 (its set goes with the pool) */
        vkDestroyImage(vk.device, vk.empty_cube, NULL);
        vkFreeMemory(vk.device, vk.empty_cube_memory, NULL);
        vkDestroyDescriptorPool(vk.device, vk.descriptor_pool, NULL);
        vkDestroyDescriptorSetLayout(vk.device, vk.set_layout, NULL);
        vkDestroySampler(vk.device, vk.sampler, NULL);
        if (vk.aniso_sampler)   /* [acct2-bro] 2026-11-12 */
            vkDestroySampler(vk.device, vk.aniso_sampler, NULL);
        if (filters.pool)       /* [acct2-bro] 2026-11-28 bro1128 F5: the draws' own filters, when made */
            vkDestroyDescriptorPool(vk.device, filters.pool, NULL);
        for (int k = 0; k < FILTER_KINDS; k++)
            if (filters.sampler[k])
                vkDestroySampler(vk.device, filters.sampler[k], NULL);
        memset(&filters, 0, sizeof filters);
        if (addresses.pool)     /* [acct2-bro] 2026-11-29 C11: the draws' own addressing, when made */
            vkDestroyDescriptorPool(vk.device, addresses.pool, NULL);
        for (int k = 0; k < ADDRESS_KINDS; k++)
            for (int aniso = 0; aniso < 2; aniso++)
                if (addresses.sampler[k][aniso])
                    vkDestroySampler(vk.device, addresses.sampler[k][aniso], NULL);
        memset(&addresses, 0, sizeof addresses);
        if (sampled.pool)       /* [rexglue-native thread2] 2026-12-01 weapon-p1: the draws' own sampling, when made */
            vkDestroyDescriptorPool(vk.device, sampled.pool, NULL);
        for (int k = 0; k < SAMPLED_KINDS; k++)
            if (sampled.sampler[k])
                vkDestroySampler(vk.device, sampled.sampler[k], NULL);
        memset(&sampled, 0, sizeof sampled);
        if (vk.readback_memory)
            vkUnmapMemory(vk.device, vk.readback_memory);
        vkDestroyBuffer(vk.device, vk.readback, NULL);
        vkFreeMemory(vk.device, vk.readback_memory, NULL);
        vkDestroyPipeline(vk.device, vk.tint_pipeline, NULL);
        vkDestroyPipelineLayout(vk.device, vk.tint_layout, NULL);
        vkDestroyImageView(vk.device, vk.post_copy_view, NULL);
        vkDestroyImage(vk.device, vk.post_copy, NULL);
        vkFreeMemory(vk.device, vk.post_copy_memory, NULL);
        vkDestroyImageView(vk.device, vk.post_history_view, NULL);
        vkDestroyImage(vk.device, vk.post_history, NULL);
        vkFreeMemory(vk.device, vk.post_history_memory, NULL);
        /* [rexglue-native] 2026-11-11 rn47g: the afterimage's kept picture; null handles where it wasn't made */
        vkDestroyImageView(vk.device, vk.after_view, NULL);
        vkDestroyImage(vk.device, vk.after_image, NULL);
        vkFreeMemory(vk.device, vk.after_memory, NULL);
        /* [rexglue-native] 2026-11-11 rn48b: and its quarter-size one */
        vkDestroyImageView(vk.device, vk.after_small_view, NULL);
        vkDestroyImage(vk.device, vk.after_small_image, NULL);
        vkFreeMemory(vk.device, vk.after_small_memory, NULL);
        /* [rexglue-native-fx] 2026-11-11 fx1: the screen warp (make_heat); null handles where it wasn't made */
        vkDestroyPipeline(vk.device, vk.heat_pipeline, NULL);
        vkDestroyPipelineLayout(vk.device, vk.heat_layout, NULL);
        vkDestroyDescriptorPool(vk.device, vk.heat_pool, NULL);
        vkDestroyFramebuffer(vk.device, vk.heat_framebuffer, NULL);
        vkDestroyImageView(vk.device, vk.heat_mask_view, NULL);
        vkDestroyImage(vk.device, vk.heat_mask, NULL);
        vkFreeMemory(vk.device, vk.heat_mask_memory, NULL);
        vkDestroyBuffer(vk.device, vk.warp_buffer, NULL);
        vkFreeMemory(vk.device, vk.warp_memory, NULL);
        free(vk.warp_corners);
        vk.warp_corners = NULL;
        vk.heat_ready = 0;
        /* [rexglue-native] 2026-11-10: the effect layer (make_effect_layer); null handles where it wasn't made */
        vkDestroyPipeline(vk.device, vk.effect_fill_pipeline, NULL);
        vkDestroyPipeline(vk.device, vk.effect_back_pipeline, NULL);
        vkDestroyDescriptorPool(vk.device, vk.effect_pool, NULL);
        vkDestroyFramebuffer(vk.device, vk.effect_framebuffer, NULL);
        vkDestroyRenderPass(vk.device, vk.effect_fill_pass, NULL);
        vkDestroyRenderPass(vk.device, vk.effect_pass, NULL);
        vkDestroyImageView(vk.device, vk.effect_color_view, NULL);
        vkDestroyImageView(vk.device, vk.effect_depth_view, NULL);
        vkDestroyImage(vk.device, vk.effect_color, NULL);
        vkDestroyImage(vk.device, vk.effect_depth, NULL);
        vkFreeMemory(vk.device, vk.effect_color_memory, NULL);
        vkFreeMemory(vk.device, vk.effect_depth_memory, NULL);
        /* [rexglue-native] 2026-11-10: the sky glow (make_glow); null handles where it wasn't made */
        vkDestroyPipeline(vk.device, vk.glow_first_pipeline, NULL);
        vkDestroyPipeline(vk.device, vk.glow_blur_pipeline, NULL);
        vkDestroyPipeline(vk.device, vk.glow_add_pipeline, NULL);
        /* [cod2-native] 2026-11-24: the IW bloom and sky bleed (make_bloom); null handles where not made */
        vkDestroyPipeline(vk.device, vk.bloom_first_pipeline, NULL);
        vkDestroyPipeline(vk.device, vk.bloom_blur_pipeline, NULL);
        vkDestroyPipeline(vk.device, vk.bloom_bleed_pipeline, NULL);
        vkDestroyPipelineLayout(vk.device, vk.bloom_layout, NULL);
        vkDestroyPipelineLayout(vk.device, vk.glow_layout, NULL);
        vkDestroyDescriptorPool(vk.device, vk.glow_pool, NULL);
        vkDestroySampler(vk.device, vk.glow_sampler, NULL);
        for (uint32_t i = 0; i < 2; i++) {
            vkDestroyFramebuffer(vk.device, vk.glow_framebuffer[i], NULL);
            vkDestroyImageView(vk.device, vk.glow_view[i], NULL);
            vkDestroyImage(vk.device, vk.glow_image[i], NULL);
            vkFreeMemory(vk.device, vk.glow_memory[i], NULL);
        }
        vkDestroyPipeline(vk.device, vk.dof_blur_pipeline, NULL);
        vkDestroyPipeline(vk.device, vk.dof_mix_pipeline, NULL);
        vkDestroyPipelineLayout(vk.device, vk.dof_blur_layout, NULL);
        vkDestroyPipelineLayout(vk.device, vk.dof_mix_layout, NULL);
        vkDestroyFramebuffer(vk.device, vk.dof_quarter_framebuffer, NULL);
        vkDestroyFramebuffer(vk.device, vk.dof_temp_framebuffer, NULL);
        vkDestroyRenderPass(vk.device, vk.dof_blur_pass, NULL);
        vkDestroyRenderPass(vk.device, vk.overlay_pass, NULL);
        vkDestroyImageView(vk.device, vk.dof_half_view, NULL);
        vkDestroyImageView(vk.device, vk.dof_quarter_view, NULL);
        vkDestroyImageView(vk.device, vk.dof_temp_view, NULL);
        vkDestroyImage(vk.device, vk.dof_half, NULL);
        vkDestroyImage(vk.device, vk.dof_quarter, NULL);
        vkDestroyImage(vk.device, vk.dof_temp, NULL);
        vkFreeMemory(vk.device, vk.dof_half_memory, NULL);
        vkFreeMemory(vk.device, vk.dof_quarter_memory, NULL);
        vkFreeMemory(vk.device, vk.dof_temp_memory, NULL);
        vkDestroySampler(vk.device, vk.soft_sampler, NULL);
        vkDestroyImageView(vk.device, vk.soft_depth_view, NULL);
        vkDestroyImage(vk.device, vk.soft_depth, NULL);
        vkFreeMemory(vk.device, vk.soft_depth_memory, NULL);
        vkDestroyRenderPass(vk.device, vk.opaque_pass, NULL);
        vkDestroyRenderPass(vk.device, vk.blend_pass, NULL);
        vkDestroyFramebuffer(vk.device, vk.framebuffer, NULL);
        vkDestroyRenderPass(vk.device, vk.render_pass, NULL);
        vkDestroyImageView(vk.device, vk.target_view, NULL);
        vkDestroyImage(vk.device, vk.target, NULL);
        vkFreeMemory(vk.device, vk.target_memory, NULL);
        vkDestroyImageView(vk.device, vk.depth_view, NULL);
        vkDestroyImage(vk.device, vk.depth, NULL);
        vkFreeMemory(vk.device, vk.depth_memory, NULL);
        vkDestroyFence(vk.device, vk.done, NULL);
        vkDestroyCommandPool(vk.device, vk.command_pool, NULL);   /* and the command buffers made from it */
        if (!vk.borrowed)
            vkDestroyDevice(vk.device, NULL);
    }
    /* [rexglue-native] 2026-11-09: (not found when the instance's functions couldn't be: the instance is then left) */
    if (vk.instance && vk.surface && vkDestroySurfaceKHR)
        vkDestroySurfaceKHR(vk.instance, vk.surface, NULL);
    if (vk.instance && !vk.borrowed && vkDestroyInstance)
        vkDestroyInstance(vk.instance, NULL);
    free(vk.draws);
    msaa_recipe.kept = 0;   /* [rexglue-native thread2] 2026-11-24: its layout went with the device's parts */
    mesh_pool_release();    /* [native1201] 2026-12-01 H2c (review B2): a restart's meshes from 1 and room 0 again */
    memset(&vk, 0, sizeof vk);
    renderer.pipeline_cache.forget_this_start();    /* [rexglue-native thread2] 2026-12-07 vkcache */
    device_name[0] = '\0';
}
