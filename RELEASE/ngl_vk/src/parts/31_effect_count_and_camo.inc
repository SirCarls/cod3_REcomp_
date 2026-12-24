/* Part of ngl_vk.c (included there, in order; lines 8783-9053 of the one-file version): the empty cube map, the effect pixel count and the camo pipelines. */

/* [rexglue-native] 2026-11-09 rn34: the empty cube (set 6 for every mesh draw without a cube of its own): 1 x 1, black,
 * cleared once and left ready to sample, with its own set of the textures' one-sampler layout */
static int make_empty_cube(void)
{
    VkCommandBufferBeginInfo begin = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    VkSubmitInfo submit = { VK_STRUCTURE_TYPE_SUBMIT_INFO };
    VkDescriptorSetAllocateInfo set_info = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
    VkWriteDescriptorSet write = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
    VkDescriptorImageInfo image_info;
    VkClearColorValue black = { { 0.0f, 0.0f, 0.0f, 1.0f } };
    VkImageSubresourceRange all = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 6 };

    if (make_image_or_cube(1, 1, 1, 1, PICTURE_FORMAT, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                           &vk.empty_cube, &vk.empty_cube_memory, &vk.empty_cube_view))
        return -1;
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &vk.commands;
    CHECK(vkResetFences(vk.device, 1, &vk.done));
    CHECK(vkResetCommandBuffer(vk.commands, 0));
    CHECK(vkBeginCommandBuffer(vk.commands, &begin));
    layers_barrier(vk.empty_cube, 1, 6, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
                   VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
    vkCmdClearColorImage(vk.commands, vk.empty_cube, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &all);
    layers_barrier(vk.empty_cube, 1, 6, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                   VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                   VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
    CHECK(vkEndCommandBuffer(vk.commands));
    CHECK(submit_to_queue(&submit, vk.done));
    CHECK(vkWaitForFences(vk.device, 1, &vk.done, VK_TRUE, WAIT_NS));
    set_info.descriptorPool = vk.descriptor_pool;
    set_info.descriptorSetCount = 1;
    set_info.pSetLayouts = &vk.set_layout;
    CHECK(vkAllocateDescriptorSets(vk.device, &set_info, &vk.empty_cube_set));
    image_info.sampler = vk.sampler;
    image_info.imageView = vk.empty_cube_view;
    image_info.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    write.dstSet = vk.empty_cube_set;
    write.dstBinding = 0;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.pImageInfo = &image_info;
    vkUpdateDescriptorSets(vk.device, 1, &write, 0, NULL);
    return 0;
}

/* Everything a draw needs, once the device and its commands exist: the target and its passes, the pipelines, the
 * shadow; then the parts drawn without when they can't be made. */
/* ---------------------------------------------------------------------------------------------------------------
 * [acct2-bro] 2026-11-22 rn114: the effect layer's samples (ngl_vk_set_effect_count, ngl_vk_effect_count), for Call of
 * Duty 3's effects governor: the game thins its new particles by the samples its effects drew the frame before (an
 * occlusion query around its effects pass, a half-size target on the Xbox 360 too); the port's GPU emulation
 * answers that query with a stand-in count, so nothing is ever thinned (the owner, 11-22 08:02: "ambient fog spawns
 * too quickly"). Here an occlusion query is wrapped around the effect layer's draws (draw_meshes(3)), every sample
 * that passes the depth test counted, overdraw included, as the game's query counts them. Two queries in turn: the
 * frame's is reset before the layer's passes, begun and ended around its draws, and read at the next draw, after
 * finish_frame has waited for that frame. Nothing is made unless the count is asked for. */
static void effect_count_free(void)
{
    if (vk.device && vk.effect_queries)
        vkDestroyQueryPool(vk.device, vk.effect_queries, NULL);
    vk.effect_queries = VK_NULL_HANDLE;
    vk.effect_query_frame = vk.effect_query_last = -1;
    __atomic_store_n(&vk.effect_count, 0, __ATOMIC_RELEASE);
}

/* the two queries, when asked for and the effect layer is there (its draws are what is counted) */
static void make_effect_count(void)
{
    VkQueryPoolCreateInfo info = { VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO };

    vk.effect_query_frame = vk.effect_query_last = -1;
    if (!effect_count_wanted || !vk.effect_ready || !vkCreateQueryPool)
        return;
    info.queryType = VK_QUERY_TYPE_OCCLUSION;
    info.queryCount = 2;
    if (vkCreateQueryPool(vk.device, &info, NULL, &vk.effect_queries) != VK_SUCCESS) {
        vk.effect_queries = VK_NULL_HANDLE;
        fprintf(stderr, "[ngl_vk] rn114: no query pool: the effect layer's samples aren't counted\n");
        return;
    }
    fprintf(stderr, "[ngl_vk] rn114: the effect layer's samples are counted (%s)\n",
            vk.effect_query_flags ? "exact" : "not exact: the device has no precise occlusion queries on");
}

/* At a draw, after finish_frame: the last frame's count, when it counted (none counted: no effect drawn, 0) */
static void effect_count_read(void)
{
    uint64_t samples = 0;

    if (!vk.effect_queries)
        return;
    if (vk.effect_query_last >= 0 &&
        vkGetQueryPoolResults(vk.device, vk.effect_queries, (uint32_t)vk.effect_query_last, 1, sizeof samples,
                              &samples, sizeof samples, VK_QUERY_RESULT_64_BIT) != VK_SUCCESS)
        return;     /* not there yet: the count before stays */
    if (vk.effect_query_last >= 0 && vk.effect_screen_last)
        __atomic_store_n(&vk.effect_count, vk.effect_screen_last << 32 | (samples > 0xFFFFFFFFull ? 0xFFFFFFFFull
                                                                                                   : samples),
                         __ATOMIC_RELEASE);
    else if (vk.effect_screen_last)
        __atomic_store_n(&vk.effect_count, vk.effect_screen_last << 32, __ATOMIC_RELEASE);
    vk.effect_query_last = -1;
}

/* Before the effect layer's passes (outside a pass): this frame's query reset */
static void effect_count_reset(void)
{
    if (!vk.effect_queries)
        return;
    vk.effect_query_frame = (int)vk.effect_query_next;
    vk.effect_query_next ^= 1u;
    vkCmdResetQueryPool(vk.commands, vk.effect_queries, (uint32_t)vk.effect_query_frame, 1);
}

/* Around the layer's draws: the count, and the layer's pixels over the game's screen (view, at the layer's half size) */
static void effect_count_begin(const VkViewport *view)
{
    if (!vk.effect_queries || vk.effect_query_frame < 0)
        return;
    vk.effect_screen_frame = (uint64_t)(view->width * 0.5f + 0.5f) * (uint64_t)(view->height * 0.5f + 0.5f);
    vkCmdBeginQuery(vk.commands, vk.effect_queries, (uint32_t)vk.effect_query_frame, vk.effect_query_flags);
}

static void effect_count_end(void)
{
    if (!vk.effect_queries || vk.effect_query_frame < 0)
        return;
    vkCmdEndQuery(vk.commands, vk.effect_queries, (uint32_t)vk.effect_query_frame);
    vk.effect_query_last = vk.effect_query_frame;
    vk.effect_screen_last = vk.effect_screen_frame;
    vk.effect_query_frame = -1;
}

/* [acct2-bro] 2026-11-22 Camo lane: the camo pass's pipelines (ngl_vk.h camo_texture; draw_camo draws with them).
 * The mesh pipelines' layout and corners, camo.vert and camo.frag; one for each culling the mesh draws use (none,
 * then the front and the back faces dropped, as mesh_cull_pipeline[0] and [1]), so the pass covers the faces its
 * draw drew and no others. Depth tested and not written, pulled toward the eye as the multiplied decals are (so it
 * lands on exactly the pixels its own draw just left, where something nearer hasn't covered them); blended as
 * DST_COLOR x out + SRC_COLOR x behind = the picture x 2 x out: camo.frag's factor (0 to 2) over 2 multiplies what
 * the draw left; red, green and blue only. With MSAA (msaa_finish kept it) each also gets a multisampled twin for the
 * first half. What isn't made is left out: no camo is drawn there (said once on stderr); nothing else uses them. */
/* [rexglue-native thread2] 2026-11-24: msaa_only 1: only the multisampled twins, for the one-sample ones made
 * already (ngl_vk_set_target_size, after MSAA stepped down to fewer samples and a new multisampled pass) */
static void make_camo_pipelines(int msaa_only)
{
    VkShaderModule vertex_shader = VK_NULL_HANDLE, fragment_shader = VK_NULL_HANDLE;
    VkPipelineShaderStageCreateInfo stages[2] = {
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO },
    };
    VkVertexInputBindingDescription binding = { 0, CORNER_FLOATS * sizeof(float), VK_VERTEX_INPUT_RATE_VERTEX };
    VkVertexInputAttributeDescription attributes[2] = {
        { 0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0 },                   /* position, as the mesh pipelines read it */
        { 1, 0, VK_FORMAT_R32G32_SFLOAT, 3 * sizeof(float) },      /* the base texture's coordinates */
    };
    VkPipelineVertexInputStateCreateInfo vertex_input = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
    VkPipelineInputAssemblyStateCreateInfo assembly = {
        VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO };
    VkPipelineViewportStateCreateInfo viewport = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO };
    VkPipelineRasterizationStateCreateInfo raster = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
    VkPipelineMultisampleStateCreateInfo multisample = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO };
    VkPipelineColorBlendAttachmentState blend_attachment = { 0 };
    VkPipelineColorBlendStateCreateInfo blend = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO };
    VkPipelineDepthStencilStateCreateInfo depth = { VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO };
    /* [rexglue-native thread2] 2026-12-01 weapon-p1: the depth bias set per draw (draw_camo; proof switch) */
    VkDynamicState dynamic_states[3] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR,
                                         VK_DYNAMIC_STATE_DEPTH_BIAS };
    VkPipelineDynamicStateCreateInfo dynamic = { VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO };
    VkGraphicsPipelineCreateInfo info = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };
    static const VkCullModeFlags culls[3] = { VK_CULL_MODE_NONE, VK_CULL_MODE_FRONT_BIT, VK_CULL_MODE_BACK_BIT };
    int made = 0;

    if (!vk.device || !vk.mesh_layout || !vk.render_pass || (!msaa_only && vk.camo_pipeline[0]))
        return;
    /* [rexglue-native thread2] 2026-12-01 weapon-p1: the builds in use (loose positions: proof only; the probe) */
    if ((loose_positions_built ? make_shader(camo_loose_vert_spirv, sizeof camo_loose_vert_spirv, &vertex_shader)
                               : make_shader(camo_vert_spirv, sizeof camo_vert_spirv, &vertex_shader)) ||
        (zprobe_built ? make_shader(camo_zprobe_frag_spirv, sizeof camo_zprobe_frag_spirv, &fragment_shader)
                      : make_shader(camo_frag_spirv, sizeof camo_frag_spirv, &fragment_shader))) {
        fprintf(stderr, "[ngl_vk] camo: its shaders couldn't be made: no camo is drawn\n");
        if (vertex_shader)
            vkDestroyShaderModule(vk.device, vertex_shader, NULL);
        return;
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
    assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    viewport.viewportCount = 1;
    viewport.scissorCount = 1;
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.frontFace = VK_FRONT_FACE_CLOCKWISE;     /* as the mesh pipelines */
    raster.lineWidth = 1.0f;
    /* [rexglue-native thread2] 2026-12-01 weapon-p1: no bias of its own. The pass re-draws its draw's corners with
     * the same matrix, and with `invariant gl_Position` in both vertex shaders it gets the same depth bits, so the
     * nearer-or-level test passes it exactly where its draw was kept; the old one-step pull toward the eye (ours: the
     * game's gun is one pass a material, no camo) was 1 ulp in the gun's band and hid the real cause. The bias stays
     * on and dynamic only for the proof switch ngl_vk_debug_camo_bias (draw_camo sets 0 or the old step); at
     * landing: depthBiasEnable VK_FALSE and two dynamic states. */
    raster.depthBiasEnable = VK_TRUE;
    raster.depthBiasConstantFactor = 0.0f;
    raster.depthBiasSlopeFactor = 0.0f;
    multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    blend_attachment.blendEnable = VK_TRUE;
    blend_attachment.srcColorBlendFactor = VK_BLEND_FACTOR_DST_COLOR;
    blend_attachment.dstColorBlendFactor = VK_BLEND_FACTOR_SRC_COLOR;
    blend_attachment.colorBlendOp = VK_BLEND_OP_ADD;
    blend_attachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
    blend_attachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    blend_attachment.alphaBlendOp = VK_BLEND_OP_ADD;
    blend_attachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT;
    blend.attachmentCount = 1;
    blend.pAttachments = &blend_attachment;
    depth.depthTestEnable = VK_TRUE;
    depth.depthWriteEnable = VK_FALSE;
    depth.depthCompareOp = scene_depth_compare();  /* [rexglue-native thread2] 2026-11-24 rz: the meshes' test */
    dynamic.dynamicStateCount = 3;
    dynamic.pDynamicStates = dynamic_states;
    info.stageCount = 2;
    info.pStages = stages;
    info.pVertexInputState = &vertex_input;
    info.pInputAssemblyState = &assembly;
    info.pViewportState = &viewport;
    info.pRasterizationState = &raster;
    info.pMultisampleState = &multisample;
    info.pColorBlendState = &blend;
    info.pDepthStencilState = &depth;
    info.pDynamicState = &dynamic;
    info.layout = vk.mesh_layout;
    info.subpass = 0;
    for (int k = 0; k < 3; k++) {
        raster.cullMode = culls[k];
        multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        info.renderPass = vk.render_pass;
        if (!msaa_only &&
            renderer.pipeline_cache.make_pipelines(1, &info, NULL, &vk.camo_pipeline[k]) != VK_SUCCESS)
            vk.camo_pipeline[k] = VK_NULL_HANDLE;
        made += vk.camo_pipeline[k] != VK_NULL_HANDLE;
        if (vk.camo_pipeline[k] && vk.msaa_samples >= 2u && vk.msaa_opaque_pass) {
            multisample.rasterizationSamples = (VkSampleCountFlagBits)vk.msaa_samples;
            info.renderPass = vk.msaa_opaque_pass;
            if (renderer.pipeline_cache.make_pipelines(1, &info, NULL, &vk.camo_msaa_pipeline[k]) !=
                VK_SUCCESS)
                vk.camo_msaa_pipeline[k] = VK_NULL_HANDLE;
        }
    }
    vkDestroyShaderModule(vk.device, vertex_shader, NULL);
    vkDestroyShaderModule(vk.device, fragment_shader, NULL);
    if (!msaa_only && made < 3)
        fprintf(stderr, "[ngl_vk] camo: %d of its 3 pipelines made: the draws without one get no camo\n", made);
    make_layer_msaa();      /* [acct2-bro] 2026-11-28 proven1128 (3): with MSAA's other blended twins */
}

static void make_camo(void)
{
    make_camo_pipelines(0);
}

uint32_t ngl_vk_camo_count(void)    /* [acct2-bro] 2026-11-22 Camo lane (ngl_vk.h) */
{
    return vk.camo_count;
}
