/* Part of ngl_vk.cpp (included there, in order; lines 10835-11294 of the one-file version): sky glow, bloom and the heat warp. */

/* [rexglue-native] 2026-11-10: the sky glow's two small targets, their sets and its three pipelines (the struct's note
 * has the whole of it). After make_dof (its blur pass serves: one color attachment left ready to sample) and make_tint
 * (the target's copy is what the first pass reads). A pool and a layout of its own (a sampled picture, the shadow set,
 * eight floats). */
static int make_glow(void)
{
    VkPushConstantRange range = { VK_SHADER_STAGE_FRAGMENT_BIT, 0, 8 * sizeof(float) };
    const VkDescriptorSetLayout picture = renderer.picture_set_layout.handle();
    VkDescriptorSetLayout set_layouts[2] = { picture, vk.shadow_set_layout };
    VkPipelineLayoutCreateInfo layout_info = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
    VkFramebufferCreateInfo framebuffer_info = { VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO };
    VkDescriptorPoolSize pool_size = { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 2 };
    VkDescriptorPoolCreateInfo pool_info = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
    VkDescriptorSetLayout layouts[2] = { picture, picture };
    VkDescriptorSetAllocateInfo set_info = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
    VkDescriptorImageInfo images[2] = { { 0 }, { 0 } };
    VkWriteDescriptorSet writes[2] = { { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET },
                                       { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET } };
    VkSamplerCreateInfo sampler_info = { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };

    vk.glow_ready = 0;
    if (!vk.overlay_pass || !vk.dof_blur_pass || !vk.shadow_set_layout || !vk.tint_pipeline ||
        !vk.post_copy_set || !vk.shadow_set || !vk.soft_depth)
        return -1;
    layout_info.setLayoutCount = 2;
    layout_info.pSetLayouts = set_layouts;
    layout_info.pushConstantRangeCount = 1;
    layout_info.pPushConstantRanges = &range;
    CHECK(vkCreatePipelineLayout(renderer.gpu.device(), &layout_info, NULL, &vk.glow_layout));
    framebuffer_info.renderPass = vk.dof_blur_pass;
    framebuffer_info.attachmentCount = 1;
    framebuffer_info.width = GLOW_SIZE;
    framebuffer_info.height = GLOW_SIZE;
    framebuffer_info.layers = 1;
    for (uint32_t i = 0; i < 2; i++) {
        if (renderer.gpu.make_image(GLOW_SIZE, GLOW_SIZE, 1, TARGET_FORMAT,
                                    VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, &vk.glow_image[i],
                                    &vk.glow_memory[i], &vk.glow_view[i]))
            return -1;
        framebuffer_info.pAttachments = &vk.glow_view[i];
        CHECK(vkCreateFramebuffer(renderer.gpu.device(), &framebuffer_info, NULL, &vk.glow_framebuffer[i]));
    }
    pool_info.maxSets = 2;
    pool_info.poolSizeCount = 1;
    pool_info.pPoolSizes = &pool_size;
    CHECK(vkCreateDescriptorPool(renderer.gpu.device(), &pool_info, NULL, &vk.glow_pool));
    set_info.descriptorPool = vk.glow_pool;
    set_info.descriptorSetCount = 2;
    set_info.pSetLayouts = layouts;
    CHECK(vkAllocateDescriptorSets(renderer.gpu.device(), &set_info, vk.glow_set));
    /* On purpose not the game's: it reads black past its glow targets' edges (0x820D1A10: address mode 6 both ways,
     * border color 0), so its glow fades out toward every edge of the picture and of each split-screen view, a dark
     * border that a TV's overscan hid. Here the glow keeps its strength up to the edge: a texel at the edge is not mixed
     * with anything beyond it, and the blurs leave out the taps past the edge (glow_blur.frag, bloom_blur.frag). */
    sampler_info.magFilter = VK_FILTER_LINEAR;
    sampler_info.minFilter = VK_FILTER_LINEAR;
    sampler_info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    sampler_info.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sampler_info.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sampler_info.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    CHECK(vkCreateSampler(renderer.gpu.device(), &sampler_info, NULL, &vk.glow_sampler));
    for (uint32_t i = 0; i < 2; i++) {
        images[i].sampler = vk.glow_sampler;
        images[i].imageView = vk.glow_view[i];
        images[i].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        writes[i].dstSet = vk.glow_set[i];
        writes[i].dstBinding = 0;
        writes[i].descriptorCount = 1;
        writes[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        writes[i].pImageInfo = &images[i];
    }
    vkUpdateDescriptorSets(renderer.gpu.device(), 2, writes, 0, NULL);
    if (renderer.fullscreen_pipelines.make(shaders::glow_first_frag, vk.glow_layout, vk.dof_blur_pass,
                                           FullscreenPipelines::Blend::none, &vk.glow_first_pipeline) ||
        renderer.fullscreen_pipelines.make(shaders::glow_blur_frag, vk.glow_layout, vk.dof_blur_pass,
                                           FullscreenPipelines::Blend::none, &vk.glow_blur_pipeline) ||
        renderer.fullscreen_pipelines.make(shaders::glow_add_frag, vk.glow_layout, vk.render_pass,
                                           FullscreenPipelines::Blend::add, &vk.glow_add_pipeline))
        return -1;
    vk.glow_ready = 1;
    return 0;
}

void ngl_vk_set_glow(float tap, float gain, uint32_t passes, float strength, float lean, const float toward[2])
{
    vk.glow_on = strength > 0.0f;
    vk.glow_tap = tap;
    vk.glow_gain = gain;
    vk.glow_passes = passes < GLOW_MOST_BLURS ? passes : GLOW_MOST_BLURS;
    vk.glow_strength = strength;
    vk.glow_lean = lean;
    vk.glow_toward[0] = toward ? toward[0] : 0.0f;
    vk.glow_toward[1] = toward ? toward[1] : 0.0f;
}

/* [rexglue-native thread2 ssview] 2026-12-08: the glow by split-screen view (ngl_vk.h). A rectangle is kept in the
 * game's screen's 0..1, within it; one that is not a number or has no area is left out. */
void ngl_vk_set_glow_views(uint32_t count, const float rects[][4], const float leans[], const float toward[][2])
{
    vk.glow_view_count = 0;
    if (!rects || !leans || !toward)
        return;
    for (uint32_t v = 0; v < count && vk.glow_view_count < NGL_VK_GLOW_VIEWS; v++) {
        uint32_t n = vk.glow_view_count;
        int numbers = leans[v] == leans[v] && toward[v][0] == toward[v][0] && toward[v][1] == toward[v][1];

        for (int k = 0; k < 4; k++) {
            float e = rects[v][k];

            numbers = numbers && e == e;
            vk.glow_view_rect[n][k] = e < 0.0f ? 0.0f : e > 1.0f ? 1.0f : e;
        }
        if (!numbers || vk.glow_view_rect[n][2] <= vk.glow_view_rect[n][0] ||
            vk.glow_view_rect[n][3] <= vk.glow_view_rect[n][1])
            continue;
        vk.glow_view_lean[n] = leans[v];
        vk.glow_view_toward[n][0] = toward[v][0];
        vk.glow_view_toward[n][1] = toward[v][1];
        vk.glow_view_count = n + 1;
    }
}

/* [cod2-native] 2026-11-24: the IW bloom's layout (the sky glow's two sets, 32 floats) and its two pipelines; the
 * targets, sets and adding are the sky glow's (make_glow, before). */
static int make_bloom(void)
{
    VkPushConstantRange range = { VK_SHADER_STAGE_FRAGMENT_BIT, 0, 32 * sizeof(float) };
    const VkDescriptorSetLayout picture = renderer.picture_set_layout.handle();
    VkDescriptorSetLayout set_layouts[2] = { picture, vk.shadow_set_layout };
    VkPipelineLayoutCreateInfo layout_info = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };

    vk.bloom_ready = 0;
    if (!vk.glow_ready)
        return -1;
    layout_info.setLayoutCount = 2;
    layout_info.pSetLayouts = set_layouts;
    layout_info.pushConstantRangeCount = 1;
    layout_info.pPushConstantRanges = &range;
    CHECK(vkCreatePipelineLayout(renderer.gpu.device(), &layout_info, NULL, &vk.bloom_layout));
    if (renderer.fullscreen_pipelines.make(shaders::bloom_first_frag, vk.bloom_layout, vk.dof_blur_pass,
                                           FullscreenPipelines::Blend::none, &vk.bloom_first_pipeline) ||
        renderer.fullscreen_pipelines.make(shaders::bloom_blur_frag, vk.bloom_layout, vk.dof_blur_pass,
                                           FullscreenPipelines::Blend::none, &vk.bloom_blur_pipeline) ||
        renderer.fullscreen_pipelines.make(shaders::sky_bleed_frag, vk.glow_layout, vk.render_pass,   /* g4 */
                                           FullscreenPipelines::Blend::by_alpha, &vk.bloom_bleed_pipeline))
        return -1;
    vk.bloom_ready = 1;
    return 0;
}

void ngl_vk_set_bloom(const float setup[4], const float *taps, uint32_t blurs, float intensity, float sky_bleed)
{
    /* [cod2-native] g5: made on the first call that wants a bloom, so a port that never asks makes nothing */
    if (!vk.bloom_ready && !vk.bloom_tried && renderer.gpu.device() && setup && taps &&
        (intensity > 0.0f || sky_bleed > 0.0f)) {
        vk.bloom_tried = 1;
        if (make_bloom())
            fprintf(stderr, "[ngl_vk] no bloom: drawn without it\n");
        else
            fprintf(stderr, "[ngl_vk] bloom made (first ngl_vk_set_bloom)\n");
    }
    vk.bloom_on = vk.bloom_ready && setup && taps && (intensity > 0.0f || sky_bleed > 0.0f);   /* g4: or a bleed */
    vk.bloom_sky_bleed = vk.bloom_on && sky_bleed > 0.0f ? sky_bleed : 0.0f;
    if (!vk.bloom_on)
        return;
    vk.glow_on = 1;
    vk.glow_strength = intensity > 0.0f ? intensity : 0.0f;
    memcpy(vk.bloom_setup, setup, sizeof vk.bloom_setup);
    vk.bloom_blurs = blurs < BLOOM_MOST_BLURS ? blurs : BLOOM_MOST_BLURS;
    memset(vk.bloom_taps, 0, sizeof vk.bloom_taps);
    memcpy(vk.bloom_taps, taps, (size_t)vk.bloom_blurs * sizeof vk.bloom_taps[0]);
}

static void record_post_copy(void);     /* [rexglue-native-fx] 2026-11-11 fx1: (draw_warp copies the target first) */

/* [rexglue-native-fx] 2026-11-11 fx1: the screen warp's pipeline: heat_warp.vert / heat_warp.frag, one triangle strip
 * of corners (x, y, u, v) from warp_buffer, blended by the source alpha (the mask) over what is there, the target's
 * alpha kept, in the overlay pass. */
static int make_warp_pipeline(void)
{
    VkShaderModule vertex_shader = VK_NULL_HANDLE, fragment_shader = VK_NULL_HANDLE;
    VkPipelineShaderStageCreateInfo stages[2] = {
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO },
    };
    VkVertexInputBindingDescription binding = { 0, 4 * sizeof(float), VK_VERTEX_INPUT_RATE_VERTEX };
    VkVertexInputAttributeDescription attributes[2] = {
        { 0, 0, VK_FORMAT_R32G32_SFLOAT, 0 },                   /* where the corner goes */
        { 1, 0, VK_FORMAT_R32G32_SFLOAT, 2 * sizeof(float) },   /* where it reads the picture */
    };
    VkPipelineVertexInputStateCreateInfo vertex_input = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
    VkPipelineInputAssemblyStateCreateInfo assembly = {
        VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO };
    VkPipelineViewportStateCreateInfo viewport = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO };
    VkPipelineRasterizationStateCreateInfo raster = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
    VkPipelineMultisampleStateCreateInfo multisample = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO };
    VkPipelineColorBlendAttachmentState blend_attachment = { 0 };
    VkPipelineColorBlendStateCreateInfo blend = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO };
    VkPipelineDepthStencilStateCreateInfo no_depth = { VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO };
    VkDynamicState dynamic_states[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    VkPipelineDynamicStateCreateInfo dynamic = { VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO };
    VkGraphicsPipelineCreateInfo info = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };
    VkResult result;

    if (renderer.gpu.make_shader(heat_warp_vert_spirv, sizeof heat_warp_vert_spirv, &vertex_shader) ||
        renderer.gpu.make_shader(heat_warp_frag_spirv, sizeof heat_warp_frag_spirv, &fragment_shader)) {
        vkDestroyShaderModule(renderer.gpu.device(), vertex_shader, NULL);
        return -1;
    }
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vertex_shader;
    stages[0].pName = "main";
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fragment_shader;
    stages[1].pName = "main";
    vertex_input.vertexBindingDescriptionCount = 1;
    vertex_input.pVertexBindingDescriptions = &binding;
    vertex_input.vertexAttributeDescriptionCount = 2;
    vertex_input.pVertexAttributeDescriptions = attributes;
    assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;   /* the game's own strip, its joins included */
    viewport.viewportCount = 1;
    viewport.scissorCount = 1;
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.cullMode = VK_CULL_MODE_NONE;
    raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    raster.lineWidth = 1.0f;
    multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    blend_attachment.blendEnable = VK_TRUE;     /* the game's: source alpha, one less source alpha */
    blend_attachment.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
    blend_attachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    blend_attachment.colorBlendOp = VK_BLEND_OP_ADD;
    blend_attachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;   /* the target's alpha kept */
    blend_attachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    blend_attachment.alphaBlendOp = VK_BLEND_OP_ADD;
    blend_attachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                                      VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    blend.attachmentCount = 1;
    blend.pAttachments = &blend_attachment;
    dynamic.dynamicStateCount = 2;
    dynamic.pDynamicStates = dynamic_states;
    info.stageCount = 2;
    info.pStages = stages;
    info.pVertexInputState = &vertex_input;
    info.pInputAssemblyState = &assembly;
    info.pViewportState = &viewport;
    info.pRasterizationState = &raster;
    info.pMultisampleState = &multisample;
    info.pColorBlendState = &blend;
    info.pDepthStencilState = &no_depth;
    info.pDynamicState = &dynamic;
    info.layout = vk.heat_layout;
    info.renderPass = vk.render_pass;       /* (the overlay pass is compatible) */
    info.subpass = 0;
    result = renderer.pipeline_cache.make_pipelines(1, &info, NULL, &vk.heat_pipeline);
    vkDestroyShaderModule(renderer.gpu.device(), vertex_shader, NULL);
    vkDestroyShaderModule(renderer.gpu.device(), fragment_shader, NULL);
    if (result != VK_SUCCESS) {
        fprintf(stderr, "[ngl_vk] vkCreateGraphicsPipelines (screen warp) failed (%d)\n", (int)result);
        return -1;
    }
    return 0;
}

/* [rexglue-native thread2] 2026-11-24: the heat mask, the effect layer's size, and its framebuffer (the mask and the
 * layer's depth, for the effect pass), at make_heat and again at ngl_vk_set_target_size (after the layer's images) */
static int make_heat_sized(void)
{
    VkImageView views[2];
    VkFramebufferCreateInfo framebuffer_info = { VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO };

    if (renderer.gpu.make_image(vk.effect_width, vk.effect_height, 1, TARGET_FORMAT,
                                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
                                    VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                                &vk.heat_mask, &vk.heat_mask_memory, &vk.heat_mask_view))
        return -1;
    views[0] = vk.heat_mask_view;
    views[1] = vk.effect_depth_view;
    framebuffer_info.renderPass = vk.effect_pass;
    framebuffer_info.attachmentCount = 2;
    framebuffer_info.pAttachments = views;
    framebuffer_info.width = vk.effect_width;
    framebuffer_info.height = vk.effect_height;
    framebuffer_info.layers = 1;
    CHECK(vkCreateFramebuffer(renderer.gpu.device(), &framebuffer_info, NULL, &vk.heat_framebuffer));
    return 0;
}

/* [rexglue-native thread2] 2026-11-24: the mask's set pointed at it */
static void heat_point(void)
{
    renderer.gpu.point_image(vk.heat_mask_set, 0, renderer.samplers.plain(), vk.heat_mask_view,
                             VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
}

/* [rexglue-native-fx] 2026-11-11 fx1: the heat mask, its framebuffer (effect_pass: the mask and the layer's depth), its
 * set, the warp's layout, buffers and pipeline. After make_effect_layer (its size, depth and pass) and make_tint
 * (post_copy). */
static int make_heat(void)
{
    VkDescriptorPoolSize pool_size = { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1 };
    VkDescriptorPoolCreateInfo pool_info = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
    VkDescriptorSetAllocateInfo set_info = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
    const VkDescriptorSetLayout picture = renderer.picture_set_layout.handle();
    VkDescriptorSetLayout layouts[2] = { picture, picture };    /* the picture's copy, the mask */
    VkPipelineLayoutCreateInfo layout_info = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };

    vk.heat_ready = 0;
    if (!vk.effect_ready || !vk.mesh_heat_pipeline || !vk.post_copy_set || !vk.overlay_pass)
        return -1;
    if (make_heat_sized())      /* [rexglue-native thread2] 2026-11-24: shared with ngl_vk_set_target_size */
        return -1;
    pool_info.maxSets = 1;
    pool_info.poolSizeCount = 1;
    pool_info.pPoolSizes = &pool_size;
    CHECK(vkCreateDescriptorPool(renderer.gpu.device(), &pool_info, NULL, &vk.heat_pool));
    set_info.descriptorPool = vk.heat_pool;
    set_info.descriptorSetCount = 1;
    set_info.pSetLayouts = &renderer.picture_set_layout.handle();
    CHECK(vkAllocateDescriptorSets(renderer.gpu.device(), &set_info, &vk.heat_mask_set));
    heat_point();
    layout_info.setLayoutCount = 2;
    layout_info.pSetLayouts = layouts;
    CHECK(vkCreatePipelineLayout(renderer.gpu.device(), &layout_info, NULL, &vk.heat_layout));
    vk.warp_corners = (float *)calloc((size_t)NGL_VK_WARP_MOST_CORNERS * 4u, sizeof(float));
    if (!vk.warp_corners ||
        renderer.gpu.make_host_buffer((VkDeviceSize)NGL_VK_WARP_MOST_CORNERS * 4u * sizeof(float),
                                      VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, &vk.warp_buffer, &vk.warp_memory,
                                      (void **)&vk.warp_data) ||
        make_warp_pipeline())
        return -1;
    vk.heat_ready = 1;
    return 0;
}

void ngl_vk_set_screen_warp(const float *corners, uint32_t count)     /* [rexglue-native-fx] 2026-11-11 fx1 */
{
    if (!vk.heat_ready || !vk.warp_corners || !corners || count < 3u || count > NGL_VK_WARP_MOST_CORNERS) {
        vk.warp_count = 0;
        return;
    }
    memcpy(vk.warp_corners, corners, (size_t)count * 4u * sizeof(float));
    vk.warp_count = count;
}

/* [rexglue-native-fx] 2026-11-11 fx1: the screen warp, in the overlay pass the effect layer's blend back left open (the
 * pass ends, the target is copied into post_copy, the pass goes on): the strip drawn over the game's screen (`view`),
 * each corner reading the copy where the game's screen lies in the target, blended by the heat mask. The pass is left
 * open. */
static void draw_warp(VkRenderPassBeginInfo *pass, const VkViewport *view, const VkRect2D *whole)
{
    VkDescriptorSet sets[2] = { vk.post_copy_set, vk.heat_mask_set };
    VkDeviceSize no_offset = 0;
    float from_u = view->x / (float)vk.width, from_v = view->y / (float)vk.height;
    float to_u = view->width / (float)vk.width, to_v = view->height / (float)vk.height;

    vkCmdEndRenderPass(renderer.commands.buffer());
    record_post_copy();
    for (uint32_t i = 0; i < vk.warp_count; i++) {     /* (the last frame is done with the buffer) */
        vk.warp_data[4 * i + 0] = vk.warp_corners[4 * i + 0];
        vk.warp_data[4 * i + 1] = vk.warp_corners[4 * i + 1];
        vk.warp_data[4 * i + 2] = from_u + vk.warp_corners[4 * i + 2] * to_u;
        vk.warp_data[4 * i + 3] = from_v + vk.warp_corners[4 * i + 3] * to_v;
    }
    pass->renderPass = vk.overlay_pass;
    vkCmdBeginRenderPass(renderer.commands.buffer(), pass, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdSetViewport(renderer.commands.buffer(), 0, 1, view);
    vkCmdSetScissor(renderer.commands.buffer(), 0, 1, whole);
    vkCmdBindPipeline(renderer.commands.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, vk.heat_pipeline);
    vkCmdBindDescriptorSets(renderer.commands.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, vk.heat_layout, 0, 2, sets, 0,
                            NULL);
    vkCmdBindVertexBuffers(renderer.commands.buffer(), 0, 1, &vk.warp_buffer, &no_offset);
    vkCmdDraw(renderer.commands.buffer(), vk.warp_count, 1, 0, 0);
}

/* [rexglue-native] 2026-11-10: the sky glow's small passes, between two parts of the overlay pass (the target left
 * ready to be copied, post_copy holding the picture as it is now): the sky alone into glow 0, then glow_passes blurs
 * to and fro; returns which of the two holds the last one. screen: the game's screen within the target (0..1). */
/* [cod2-native] 2026-11-24: the IW bloom's small passes (ngl_vk_set_bloom), where record_glow's are and as they
 * are drawn: the bright part into glow 0, then each blur to and fro; returns which of the two holds the last. */
/* g4: sky 1: the first pass keeps the sky's own color times its share instead of the bright part (sky_bleed) */
static int record_bloom(const float screen[4], int sky)
{
    VkRenderPassBeginInfo pass = { VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO };
    VkViewport view = { 0.0f, 0.0f, (float)GLOW_SIZE, (float)GLOW_SIZE, 0.0f, 1.0f };
    VkRect2D area = { { 0, 0 }, { GLOW_SIZE, GLOW_SIZE } };
    VkDescriptorSet first_sets[2] = { vk.post_copy_set, vk.shadow_set };
    float first[8];
    int from = 0;

    memcpy(first, screen, 4 * sizeof(float));
    memcpy(first + 4, vk.bloom_setup, 4 * sizeof(float));
    first[6] = sky ? 1.0f : 0.0f;   /* [cod2-native] g4: the setup's z, unused by the game's glow_setup */
    pass.renderPass = vk.dof_blur_pass;
    pass.renderArea = area;
    pass.framebuffer = vk.glow_framebuffer[0];
    vkCmdBeginRenderPass(renderer.commands.buffer(), &pass, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdSetViewport(renderer.commands.buffer(), 0, 1, &view);
    vkCmdSetScissor(renderer.commands.buffer(), 0, 1, &area);
    vkCmdBindPipeline(renderer.commands.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, vk.bloom_first_pipeline);
    vkCmdBindDescriptorSets(renderer.commands.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, vk.bloom_layout, 0, 2,
                            first_sets, 0, NULL);
    vkCmdPushConstants(renderer.commands.buffer(), vk.bloom_layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof first,
                       first);
    vkCmdDraw(renderer.commands.buffer(), 3, 1, 0, 0);
    vkCmdEndRenderPass(renderer.commands.buffer());
    for (uint32_t k = 0; k < vk.bloom_blurs; k++) {
        pass.framebuffer = vk.glow_framebuffer[from ^ 1];
        vkCmdBeginRenderPass(renderer.commands.buffer(), &pass, VK_SUBPASS_CONTENTS_INLINE);
        vkCmdSetViewport(renderer.commands.buffer(), 0, 1, &view);
        vkCmdSetScissor(renderer.commands.buffer(), 0, 1, &area);
        vkCmdBindPipeline(renderer.commands.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, vk.bloom_blur_pipeline);
        vkCmdBindDescriptorSets(renderer.commands.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, vk.bloom_layout, 0, 1,
                                &vk.glow_set[from], 0, NULL);
        vkCmdPushConstants(renderer.commands.buffer(), vk.bloom_layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                           sizeof vk.bloom_taps[k], vk.bloom_taps[k]);
        vkCmdDraw(renderer.commands.buffer(), 3, 1, 0, 0);
        vkCmdEndRenderPass(renderer.commands.buffer());
        from ^= 1;
    }
    return from;
}

/* The glow's small passes for the part `screen` of the target (corner and size in its 0..1), its blurs leaning by
 * `lean` toward `toward` (in the small target's 0..1, which is that part); returns the target holding the last. */
static int record_glow_part(const float screen[4], float lean, const float toward[2])
{
    VkRenderPassBeginInfo pass = { VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO };
    VkViewport view = { 0.0f, 0.0f, (float)GLOW_SIZE, (float)GLOW_SIZE, 0.0f, 1.0f };
    VkRect2D area = { { 0, 0 }, { GLOW_SIZE, GLOW_SIZE } };
    VkDescriptorSet first_sets[2] = { vk.post_copy_set, vk.shadow_set };
    int from = 0;

    pass.renderPass = vk.dof_blur_pass;
    pass.renderArea = area;
    pass.framebuffer = vk.glow_framebuffer[0];
    vkCmdBeginRenderPass(renderer.commands.buffer(), &pass, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdSetViewport(renderer.commands.buffer(), 0, 1, &view);
    vkCmdSetScissor(renderer.commands.buffer(), 0, 1, &area);
    vkCmdBindPipeline(renderer.commands.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, vk.glow_first_pipeline);
    vkCmdBindDescriptorSets(renderer.commands.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, vk.glow_layout, 0, 2,
                            first_sets, 0, NULL);
    vkCmdPushConstants(renderer.commands.buffer(), vk.glow_layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, 4 * sizeof(float),
                       screen);
    vkCmdDraw(renderer.commands.buffer(), 3, 1, 0, 0);
    vkCmdEndRenderPass(renderer.commands.buffer());
    for (uint32_t k = 1; k <= vk.glow_passes; k++) {
        /* the taps' distance in the small target's 0..1, the gain, the lean; the point the taps lean toward */
        float blur[8] = { (float)k * vk.glow_tap / (float)GLOW_SIZE, vk.glow_gain, lean, 0.0f,
                          toward[0], toward[1], 0.0f, 0.0f };

        pass.framebuffer = vk.glow_framebuffer[from ^ 1];
        vkCmdBeginRenderPass(renderer.commands.buffer(), &pass, VK_SUBPASS_CONTENTS_INLINE);
        vkCmdSetViewport(renderer.commands.buffer(), 0, 1, &view);
        vkCmdSetScissor(renderer.commands.buffer(), 0, 1, &area);
        vkCmdBindPipeline(renderer.commands.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, vk.glow_blur_pipeline);
        vkCmdBindDescriptorSets(renderer.commands.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, vk.glow_layout, 0, 1,
                                &vk.glow_set[from], 0, NULL);
        vkCmdPushConstants(renderer.commands.buffer(), vk.glow_layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof blur,
                           blur);
        vkCmdDraw(renderer.commands.buffer(), 3, 1, 0, 0);
        vkCmdEndRenderPass(renderer.commands.buffer());
        from ^= 1;
    }
    return from;
}

static int record_glow(const float screen[4])
{
    if (vk.bloom_on)    /* [cod2-native] 2026-11-24: this frame's glow is the IW bloom */
        return record_bloom(screen, 0);
    return record_glow_part(screen, vk.glow_lean, vk.glow_toward);
}
