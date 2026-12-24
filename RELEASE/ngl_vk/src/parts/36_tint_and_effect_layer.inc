/* Part of ngl_vk.cpp (included there, in order; lines 10583-10834 of the one-file version): the tint pass's images and the effect layer. */

/* [rexglue-native thread2] 2026-11-24: the tint's images, sized from the target (make_tint, and
 * ngl_vk_set_target_size): the last frame's picture and the target's copy (both needed: -1 without them), then the
 * afterimage's kept picture (want_after) and its quarter (want_small). At init (must 0) those two may be missing (no
 * afterimage, or the full-size one: as before); at a resize (must 1) the ones the init made must be made again, else
 * -1 and the old ones stay. *after_made: the kept picture was made. */
static int make_post_images(int want_after, int want_small, int must, int *after_made)
{
    const VkExtent2D shown = shown_size();

    *after_made = 0;
    if (renderer.gpu.make_image(vk.width, vk.height, 1, TARGET_FORMAT,
                                VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, &vk.post_history,
                                &vk.post_history_memory, &vk.post_history_view))
        return -1;
    if (renderer.gpu.make_image(vk.width, vk.height, 1, TARGET_FORMAT,
                                VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, &vk.post_copy,
                                &vk.post_copy_memory, &vk.post_copy_view))
        return -1;
    if (want_after) {
        if (!renderer.gpu.make_image(vk.width, vk.height, 1, TARGET_FORMAT,
                                     VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, &vk.after_image,
                                     &vk.after_memory, &vk.after_view))
            *after_made = 1;
        else if (must)
            return -1;
    }
    /* [rexglue-native] 2026-11-11 rn48b: the afterimage's kept picture at a quarter size; without it the full-size one is used */
    /* [acct2-bro] 2026-11-12 rn61a: of the shown picture, as the depth of field's quarter */
    vk.after_small_width = shown.width / (4u * shown_scale) ? shown.width / (4u * shown_scale) : 1u;
    vk.after_small_height = shown.height / (4u * shown_scale) ? shown.height / (4u * shown_scale) : 1u;
    /* [rexglue-native] 2026-11-11 rn48c: a blit source too (stretched back into after_image); no set of its own */
    if (want_small && renderer.gpu.make_image(vk.after_small_width, vk.after_small_height, 1, TARGET_FORMAT,
                                              VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                                                  VK_IMAGE_USAGE_SAMPLED_BIT,
                                              &vk.after_small_image, &vk.after_small_memory, &vk.after_small_view)) {
        if (must)
            return -1;
        vk.after_small_image = VK_NULL_HANDLE;
    }
    return 0;
}

/* [rexglue-native thread2] 2026-11-24: the tint's sets pointed at its images (the sets not made are left out) */
static void post_point(void)
{
    renderer.gpu.point_image(vk.post_copy_set, 0, renderer.samplers.plain(), vk.post_copy_view,
                             VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    renderer.gpu.point_image(vk.post_history_set, 0, renderer.samplers.plain(), vk.post_history_view,
                             VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    renderer.gpu.point_image(vk.after_set, 0, renderer.samplers.plain(), vk.after_view,
                             VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
}

/* The tint's copy of the target (sampled through set 0) and its pipeline, drawn in the overlay pass. */
static int make_tint(void)
{
    VkPushConstantRange range = { VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof vk.tint };  /* rn41b: (was 12 floats) */
    const VkDescriptorSetLayout picture = renderer.picture_set_layout.handle();
    /* the target's copy, the opaque depth, the last frame's picture, the color look-up's table */
    VkDescriptorSetLayout layouts[4] = { picture, vk.shadow_set_layout, picture, picture };
    VkPipelineLayoutCreateInfo layout_info = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };

    int after_made = 0;

    if (!vk.overlay_pass || !vk.shadow_set_layout)
        return -1;
    /* [rexglue-native thread2] 2026-11-24: the images first (make_post_images, as ngl_vk_set_target_size makes them
     * again), then their sets, pointed by post_point */
    if (make_post_images(1, 1, 0, &after_made))
        return -1;
    CHECK(renderer.picture_sets.allocate(&vk.post_copy_set));
    CHECK(renderer.picture_sets.allocate(&vk.post_history_set));
    /* [rexglue-native] 2026-11-11 rn47g: the afterimage's kept picture (ngl_vk_set_afterimage); without it (no
     * memory) the afterimage is left out (draw: after) */
    if (after_made)
        renderer.picture_sets.allocate(&vk.after_set);
    post_point();

    layout_info.setLayoutCount = 4;
    layout_info.pSetLayouts = layouts;
    layout_info.pushConstantRangeCount = 1;
    layout_info.pPushConstantRanges = &range;
    CHECK(vkCreatePipelineLayout(renderer.gpu.device(), &layout_info, NULL, &vk.tint_layout));
    return renderer.fullscreen_pipelines.make(shaders::tint_frag, vk.tint_layout, vk.render_pass,
                                              FullscreenPipelines::Blend::none, &vk.tint_pipeline);
}

/* [rexglue-native] 2026-11-10: one of the effect layer's two passes (make_effect_layer). fill 1: the color cleared, the
 * depth written whole by the fill draw and left to be read; fill 0: both loaded, the depth read only (tested and
 * sampled at once), the color left to be sampled by the blend back. Both are compatible with the main pass (the same
 * formats and dependencies), so the mesh pipelines serve the second. */
static int make_effect_pass(int fill, VkRenderPass *pass)
{
    VkAttachmentDescription attachments[2] = { { 0 }, { 0 } };
    VkAttachmentReference color = { 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
    VkAttachmentReference depth = { 1, fill ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL
                                           : VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL };
    VkSubpassDescription subpass = { 0 };
    VkSubpassDependency dependencies[2];
    VkRenderPassCreateInfo pass_info = { VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO };

    attachments[0].format = TARGET_FORMAT;
    attachments[0].samples = VK_SAMPLE_COUNT_1_BIT;
    attachments[0].loadOp = fill ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
    attachments[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    attachments[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachments[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachments[0].initialLayout = fill ? VK_IMAGE_LAYOUT_UNDEFINED : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    attachments[0].finalLayout = fill ? VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL
                                      : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    attachments[1].format = DEPTH_FORMAT;
    attachments[1].samples = VK_SAMPLE_COUNT_1_BIT;
    attachments[1].loadOp = fill ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
    attachments[1].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    attachments[1].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachments[1].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachments[1].initialLayout = fill ? VK_IMAGE_LAYOUT_UNDEFINED : VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
    attachments[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &color;
    subpass.pDepthStencilAttachment = &depth;
    target_pass_dependencies(dependencies);     /* the main pass's own set, so the passes stay compatible */
    pass_info.attachmentCount = 2;
    pass_info.pAttachments = attachments;
    pass_info.subpassCount = 1;
    pass_info.pSubpasses = &subpass;
    pass_info.dependencyCount = 2;
    pass_info.pDependencies = dependencies;
    CHECK(vkCreateRenderPass(renderer.gpu.device(), &pass_info, NULL, pass));
    return 0;
}

/* [rexglue-native thread2] 2026-11-24: the effect layer's images, half the target's size (make_effect_layer, and
 * ngl_vk_set_target_size) */
static int make_effect_images(void)
{
    vk.effect_width = (vk.width + 1u) / 2u;
    vk.effect_height = (vk.height + 1u) / 2u;
    if (renderer.gpu.make_image(vk.effect_width, vk.effect_height, 1, TARGET_FORMAT,
                                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, &vk.effect_color,
                                &vk.effect_color_memory, &vk.effect_color_view) ||
        renderer.gpu.make_image(vk.effect_width, vk.effect_height, 1, DEPTH_FORMAT,
                                VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                                &vk.effect_depth, &vk.effect_depth_memory, &vk.effect_depth_view))
        return -1;
    return 0;
}

/* [rexglue-native thread2] 2026-11-24: the layer's framebuffer (its color and depth, for both of its passes) */
static int make_effect_framebuffer(void)
{
    VkImageView views[2];
    VkFramebufferCreateInfo framebuffer_info = { VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO };

    views[0] = vk.effect_color_view;
    views[1] = vk.effect_depth_view;
    framebuffer_info.renderPass = vk.effect_fill_pass;
    framebuffer_info.attachmentCount = 2;
    framebuffer_info.pAttachments = views;
    framebuffer_info.width = vk.effect_width;
    framebuffer_info.height = vk.effect_height;
    framebuffer_info.layers = 1;
    CHECK(vkCreateFramebuffer(renderer.gpu.device(), &framebuffer_info, NULL, &vk.effect_framebuffer));
    return 0;
}

/* [rexglue-native thread2] 2026-11-24: the layer's images in its sets: its color for the blend back (unfiltered:
 * fetched texel by texel), its depth in the layer's shadow set's binding 2 (the opaque depth's place) */
static void effect_point(void)
{
    renderer.gpu.point_image(vk.effect_color_set, 0, vk.soft_sampler, vk.effect_color_view,
                             VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    renderer.gpu.point_image(vk.effect_shadow_set, 2, vk.soft_sampler, vk.effect_depth_view,
                             VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
}

/* [rexglue-native] 2026-11-10: the effect layer (ngl_vk.h effect_layer): its two images, passes, framebuffer, sets and
 * pipelines. After make_dof (the overlay pass and the mix's layout, which the fill and the blend back use: set 0 a
 * texture, set 1 the shadow set's layout) and the shadow's set. Returns 0 when made (effect_ready 1); when something
 * can't be made the layer stays off and its draws go into the main target, as before. */
static int make_effect_layer(void)
{
    VkDescriptorPoolSize pool_sizes[3] = {
        { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 4 },   /* the layer's color; the shadow map, the layer's
                                                             * depth and the lamps' shadow maps */
        { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1 },
        { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 3 },           /* the lights; the probe's; the lamps' rows */
    };
    VkDescriptorPoolCreateInfo pool_info = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
    VkDescriptorSetLayout layouts[2] = { renderer.picture_set_layout.handle(), vk.shadow_set_layout };
    VkDescriptorSet sets[2] = { VK_NULL_HANDLE, VK_NULL_HANDLE };
    VkDescriptorSetAllocateInfo set_info = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
    VkDescriptorImageInfo shadow_info = { VK_NULL_HANDLE, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
    VkDescriptorBufferInfo buffer_info = { VK_NULL_HANDLE, 0, VK_WHOLE_SIZE };
    VkDescriptorBufferInfo lights_info = { VK_NULL_HANDLE, 0, VK_WHOLE_SIZE };
    VkWriteDescriptorSet writes[3] = {
        { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET }, { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET },
        { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET },
    };

    vk.effect_ready = 0;
    if (!vk.overlay_pass || !vk.dof_mix_layout || !vk.shadow_set_layout || !vk.shadow_view || !vk.soft_depth ||
        !vk.blend_pass || !vk.shadow_uniform || !vk.draw_lights)
        return -1;
    /* [rexglue-native thread2] 2026-11-24: the images, the passes, then the framebuffer, in the order they always
     * were made; the images and the framebuffer are made the same way again by ngl_vk_set_target_size */
    if (make_effect_images() || make_effect_pass(1, &vk.effect_fill_pass) || make_effect_pass(0, &vk.effect_pass) ||
        make_effect_framebuffer())
        return -1;

    pool_info.maxSets = 2;
    pool_info.poolSizeCount = 3;
    pool_info.pPoolSizes = pool_sizes;
    CHECK(vkCreateDescriptorPool(renderer.gpu.device(), &pool_info, NULL, &vk.effect_pool));
    set_info.descriptorPool = vk.effect_pool;
    set_info.descriptorSetCount = 2;
    set_info.pSetLayouts = layouts;
    CHECK(vkAllocateDescriptorSets(renderer.gpu.device(), &set_info, sets));
    vk.effect_color_set = sets[0];
    vk.effect_shadow_set = sets[1];
    /* the shadow set over again (make_shadow), but for binding 2: the layer's depth in the opaque depth's place
     * (effect_point, with the layer's color) */
    shadow_info.sampler = vk.shadow_sampler;
    shadow_info.imageView = vk.shadow_view;
    writes[0].dstSet = vk.effect_shadow_set;
    writes[0].dstBinding = 0;
    writes[0].descriptorCount = 1;
    writes[0].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    writes[0].pImageInfo = &shadow_info;
    buffer_info.buffer = vk.shadow_uniform;
    /* [rexglue-native thread2] 2026-11-24 split: map 0's block (the buffer now holds one per map; shadow_view is map
     * 0's layer), so the layer reads exactly what it read with the one map */
    buffer_info.range = SHADOW_UNIFORM_BYTES;
    writes[1].dstSet = vk.effect_shadow_set;
    writes[1].dstBinding = 1;
    writes[1].descriptorCount = 1;
    writes[1].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    writes[1].pBufferInfo = &buffer_info;
    lights_info.buffer = vk.draw_lights;
    writes[2].dstSet = vk.effect_shadow_set;
    writes[2].dstBinding = 3;
    writes[2].descriptorCount = 1;
    writes[2].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    writes[2].pBufferInfo = &lights_info;
    vkUpdateDescriptorSets(renderer.gpu.device(), 3, writes, 0, NULL);
    renderer.pixel_probe.point(vk.effect_shadow_set);   /* (binding 4, while it has its buffer) */
    point_lamp_lights(vk.effect_shadow_set);
    effect_point();

    if (renderer.fullscreen_pipelines.make(shaders::effect_depth_frag, vk.dof_mix_layout, vk.effect_fill_pass,
                                           FullscreenPipelines::Blend::depth_only, &vk.effect_fill_pipeline) ||
        renderer.fullscreen_pipelines.make(shaders::effect_back_frag, vk.dof_mix_layout, vk.render_pass,
                                           FullscreenPipelines::Blend::premultiplied, &vk.effect_back_pipeline))
        return -1;
    vk.effect_ready = 1;
    return 0;
}
