/* Part of ngl_vk.cpp (included there, in order; lines 2647-3132 of the one-file version): multisampling: its images, passes and depth resolve. */

/* the one-sample pipeline whose twin is vk.msaa_twin[slot]: the first half's (draw_meshes(0)) */
static VkPipeline *msaa_slot(int slot)
{
    switch (slot) {
    case MSAA_CULL_CW: return &vk.mesh_cull_pipeline[0];
    case MSAA_CULL_CCW: return &vk.mesh_cull_pipeline[1];
    default: return &vk.mesh_pipeline;
    }
}

/* The twins into the one-sample pipelines' places and back: the draw code binds whatever those places hold, so the
 * first half draws with the twins and every other pass (the grass, the second half, the effect layer, the shadow)
 * with the one-sample ones. */
static void msaa_swap_pipelines(void)
{
    for (int i = 0; i < MSAA_TWINS; i++) {
        VkPipeline *slot = msaa_slot(i), kept = *slot;

        *slot = vk.msaa_twin[i];
        vk.msaa_twin[i] = kept;
    }
    vk.msaa_swapped = !vk.msaa_swapped;
}

/* A one-sample pipeline's twin: the same create info with the samples and the multisampled pass, made right after it
 * (the info and multisample state as they were for it), with the coverage build of mesh.frag when it was made
 * (rn113b: told MSAA's count); not made when MSAA is off or the pipeline wasn't made. */
static void msaa_twin(VkGraphicsPipelineCreateInfo *info, VkPipelineMultisampleStateCreateInfo *multisample, int slot,
                      VkPipeline made)
{
    VkRenderPass kept_pass = info->renderPass;
    VkSampleCountFlagBits kept_samples = multisample->rasterizationSamples;
    VkGraphicsPipelineCreateInfo twin = *info;
    VkPipelineShaderStageCreateInfo stages[2];
    /* [rexglue-native thread2] 2026-11-24 rz: and, reversed, REVERSED_DEPTH after it (the coverage build's stage
     * replaces the one-sample stage and its specialization); standard Z: one entry, the samples, as before */
    VkSpecializationMapEntry entries[2] = { { 0, 0, sizeof(int32_t) },
                                            { DepthDirection::SHADER_CONSTANT_ID, sizeof(int32_t), sizeof(int32_t) } };
    int32_t values[2] = { (int32_t)vk.msaa_samples, 1 };
    const uint32_t entry_count = renderer.depth_direction.is_reversed() ? 2u : 1u;
    VkSpecializationInfo special = { entry_count, entries, entry_count * sizeof(int32_t), values };

    if (vk.msaa_samples < 2u || made == VK_NULL_HANDLE || slot < 0 || slot >= MSAA_TWINS)
        return;
    multisample->rasterizationSamples = (VkSampleCountFlagBits)vk.msaa_samples;
    info->renderPass = vk.msaa_opaque_pass;
    twin = *info;
    if (vk.msaa_mesh_fragment && info->stageCount == 2u) {
        memcpy(stages, info->pStages, sizeof stages);
        stages[1].module = vk.msaa_mesh_fragment;
        stages[1].pSpecializationInfo = &special;
        twin.pStages = stages;
        vk.msaa_coverage = 1;
    }
    if (renderer.pipeline_cache.make_pipelines(1, &twin, NULL, &vk.msaa_twin[slot]) != VK_SUCCESS)
        vk.msaa_twin[slot] = VK_NULL_HANDLE;
    multisample->rasterizationSamples = kept_samples;
    info->renderPass = kept_pass;
}

/* MSAA's parts let go (each may be missing), the twins back out of the pipelines' places first */
static void msaa_free(void)
{
    if (!renderer.gpu.device())
        return;
    if (vk.msaa_swapped)
        msaa_swap_pipelines();
    for (int i = 0; i < MSAA_TWINS; i++) {
        vkDestroyPipeline(renderer.gpu.device(), vk.msaa_twin[i], NULL);
        vk.msaa_twin[i] = VK_NULL_HANDLE;
    }
    vkDestroyPipeline(renderer.gpu.device(), vk.layer_msaa_pipeline, NULL);  /* [acct2-bro] 2026-11-28 proven1128 (3) */
    vk.layer_msaa_pipeline = VK_NULL_HANDLE;
    for (int k = 0; k < 2; k++) {   /* oldclasses batch 11 */
        vkDestroyPipeline(renderer.gpu.device(), vk.water_msaa_pipeline[k], NULL);
        vk.water_msaa_pipeline[k] = VK_NULL_HANDLE;
    }
    vkDestroyPipeline(renderer.gpu.device(), vk.msaa_depth_pipeline, NULL);
    vkDestroyPipelineLayout(renderer.gpu.device(), vk.msaa_depth_layout, NULL);
    vkDestroyDescriptorPool(renderer.gpu.device(), vk.msaa_pool, NULL);     /* and its set */
    vkDestroyDescriptorSetLayout(renderer.gpu.device(), vk.msaa_set_layout, NULL);
    vkDestroySampler(renderer.gpu.device(), vk.msaa_sampler, NULL);
    vkDestroyFramebuffer(renderer.gpu.device(), vk.msaa_framebuffer, NULL);
    vkDestroyFramebuffer(renderer.gpu.device(), vk.msaa_depth_framebuffer, NULL);
    vkDestroyRenderPass(renderer.gpu.device(), vk.msaa_opaque_pass, NULL);
    vkDestroyRenderPass(renderer.gpu.device(), vk.msaa_depth_pass, NULL);
    vkDestroyImageView(renderer.gpu.device(), vk.msaa_color_view, NULL);
    vkDestroyImageView(renderer.gpu.device(), vk.msaa_depth_view, NULL);
    vkDestroyImage(renderer.gpu.device(), vk.msaa_color, NULL);
    vkDestroyImage(renderer.gpu.device(), vk.msaa_depth, NULL);
    vkFreeMemory(renderer.gpu.device(), vk.msaa_color_memory, NULL);
    vkFreeMemory(renderer.gpu.device(), vk.msaa_depth_memory, NULL);
    vk.msaa_depth_pipeline = VK_NULL_HANDLE;
    vk.msaa_depth_layout = VK_NULL_HANDLE;
    vk.msaa_pool = VK_NULL_HANDLE;
    vk.msaa_set = VK_NULL_HANDLE;
    vk.msaa_set_layout = VK_NULL_HANDLE;
    vk.msaa_sampler = VK_NULL_HANDLE;
    vk.msaa_framebuffer = VK_NULL_HANDLE;
    vk.msaa_depth_framebuffer = VK_NULL_HANDLE;
    vk.msaa_opaque_pass = VK_NULL_HANDLE;
    vk.msaa_depth_pass = VK_NULL_HANDLE;
    vk.msaa_color_view = VK_NULL_HANDLE;
    vk.msaa_depth_view = VK_NULL_HANDLE;
    vk.msaa_color = VK_NULL_HANDLE;
    vk.msaa_depth = VK_NULL_HANDLE;
    vk.msaa_color_memory = VK_NULL_HANDLE;
    vk.msaa_depth_memory = VK_NULL_HANDLE;
    vk.msaa_coverage = 0;
    vk.msaa_samples = 1u;
}

/* A multisampled image of the target's size (vk.msaa_samples), in the GPU's own memory, and its view */
static int make_msaa_image(VkFormat format, VkImageUsageFlags usage, VkImage *image, VkDeviceMemory *memory,
                           VkImageView *view)
{
    VkImageCreateInfo info = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
    VkImageViewCreateInfo view_info = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
    VkMemoryAllocateInfo allocation = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
    VkMemoryRequirements needs;

    info.imageType = VK_IMAGE_TYPE_2D;
    info.format = format;
    info.extent.width = vk.width;
    info.extent.height = vk.height;
    info.extent.depth = 1;
    info.mipLevels = 1;
    info.arrayLayers = 1;
    info.samples = (VkSampleCountFlagBits)vk.msaa_samples;
    info.tiling = VK_IMAGE_TILING_OPTIMAL;
    info.usage = usage;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    CHECK(vkCreateImage(renderer.gpu.device(), &info, NULL, image));
    vkGetImageMemoryRequirements(renderer.gpu.device(), *image, &needs);
    allocation.allocationSize = needs.size;
    if (renderer.gpu.find_memory(needs.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                                 &allocation.memoryTypeIndex)) {
        fprintf(stderr, "[ngl_vk] rn113: no GPU memory for a %ux%u image of %u samples\n", vk.width, vk.height,
                vk.msaa_samples);
        return -1;
    }
    CHECK(vkAllocateMemory(renderer.gpu.device(), &allocation, NULL, memory));
    CHECK(vkBindImageMemory(renderer.gpu.device(), *image, *memory, 0));
    view_info.image = *image;
    view_info.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view_info.format = format;
    view_info.subresourceRange.aspectMask = format == DEPTH_FORMAT ? VK_IMAGE_ASPECT_DEPTH_BIT
                                                                   : VK_IMAGE_ASPECT_COLOR_BIT;
    view_info.subresourceRange.levelCount = 1;
    view_info.subresourceRange.layerCount = 1;
    CHECK(vkCreateImageView(renderer.gpu.device(), &view_info, NULL, view));
    return 0;
}

/* The first half, multisampled: color (0) and depth (1) of vk.msaa_samples, both cleared, the target (2) the color's
 * resolve. The color isn't kept (the resolve is what is needed); the depth is, for msaa_resolve_depth. The target is
 * left as the one-sample first half leaves it (a color attachment, for the pass that follows). */
static int make_msaa_opaque_pass(void)
{
    VkAttachmentDescription attachments[3] = { { 0 }, { 0 }, { 0 } };
    VkAttachmentReference color = { 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
    VkAttachmentReference depth = { 1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL };
    VkAttachmentReference resolve = { 2, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
    VkSubpassDescription subpass = { 0 };
    VkSubpassDependency dependencies[2];
    VkRenderPassCreateInfo pass_info = { VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO };

    attachments[0].format = TARGET_FORMAT;
    attachments[0].samples = (VkSampleCountFlagBits)vk.msaa_samples;
    attachments[0].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    attachments[0].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachments[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachments[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachments[0].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    attachments[0].finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    attachments[1].format = DEPTH_FORMAT;
    attachments[1].samples = (VkSampleCountFlagBits)vk.msaa_samples;
    attachments[1].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    attachments[1].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    attachments[1].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachments[1].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachments[1].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    attachments[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    attachments[2].format = TARGET_FORMAT;
    attachments[2].samples = VK_SAMPLE_COUNT_1_BIT;
    attachments[2].loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachments[2].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    attachments[2].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachments[2].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachments[2].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    attachments[2].finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &color;
    subpass.pResolveAttachments = &resolve;
    subpass.pDepthStencilAttachment = &depth;
    target_pass_dependencies(dependencies);     /* the one-sample main pass's own set */
    pass_info.attachmentCount = 3;
    pass_info.pAttachments = attachments;
    pass_info.subpassCount = 1;
    pass_info.pSubpasses = &subpass;
    pass_info.dependencyCount = 2;
    pass_info.pDependencies = dependencies;
    CHECK(vkCreateRenderPass(renderer.gpu.device(), &pass_info, NULL, &vk.msaa_opaque_pass));
    return 0;
}

/* The pass after the resolve, with one sample over the target and the one-sample depth (compatible with the main
 * pass, so the grass's one-sample pipeline draws in it): the target loaded and kept, the depth written whole by the
 * depth's pipeline (quad.vert's one triangle, msaa_depth.frag reading the samples, no color written) and left in the
 * transfer layout for copy_soft_depth, as the one-sample first half leaves it. */
static int make_msaa_depth_parts(void)
{
    VkAttachmentDescription attachments[2] = { { 0 }, { 0 } };
    VkAttachmentReference color = { 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
    VkAttachmentReference depth = { 1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL };
    VkSubpassDescription subpass = { 0 };
    VkSubpassDependency dependencies[2];
    VkRenderPassCreateInfo pass_info = { VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO };
    VkSamplerCreateInfo sampler_info = { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
    VkDescriptorSetLayoutBinding binding = { 0 };
    VkDescriptorSetLayoutCreateInfo set_layout_info = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
    VkDescriptorPoolSize pool_size = { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1 };
    VkDescriptorPoolCreateInfo pool_info = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
    VkDescriptorSetAllocateInfo set_info = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
    VkPipelineLayoutCreateInfo layout_info = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
    VkShaderModule vertex_shader = VK_NULL_HANDLE, fragment_shader = VK_NULL_HANDLE;
    VkPipelineShaderStageCreateInfo stages[2] = {
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO },
    };
    VkPipelineVertexInputStateCreateInfo vertex_input = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
    VkPipelineInputAssemblyStateCreateInfo assembly = {
        VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO };
    VkPipelineViewportStateCreateInfo viewport = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO };
    VkPipelineRasterizationStateCreateInfo raster = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
    VkPipelineMultisampleStateCreateInfo multisample = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO };
    VkPipelineColorBlendAttachmentState blend_attachment = { 0 };   /* no color written (colorWriteMask 0) */
    VkPipelineColorBlendStateCreateInfo blend = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO };
    VkPipelineDepthStencilStateCreateInfo depth_state = {
        VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO };
    VkDynamicState dynamic_states[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    VkPipelineDynamicStateCreateInfo dynamic = { VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO };
    VkGraphicsPipelineCreateInfo info = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };
    VkResult result;

    attachments[0].format = TARGET_FORMAT;
    attachments[0].samples = VK_SAMPLE_COUNT_1_BIT;
    attachments[0].loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    attachments[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    attachments[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachments[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachments[0].initialLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    attachments[0].finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    attachments[1].format = DEPTH_FORMAT;
    attachments[1].samples = VK_SAMPLE_COUNT_1_BIT;
    attachments[1].loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachments[1].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    attachments[1].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachments[1].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachments[1].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    attachments[1].finalLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &color;
    subpass.pDepthStencilAttachment = &depth;
    target_pass_dependencies(dependencies);     /* the main pass's own set: after the resolve, before the copy */
    pass_info.attachmentCount = 2;
    pass_info.pAttachments = attachments;
    pass_info.subpassCount = 1;
    pass_info.pSubpasses = &subpass;
    pass_info.dependencyCount = 2;
    pass_info.pDependencies = dependencies;
    CHECK(vkCreateRenderPass(renderer.gpu.device(), &pass_info, NULL, &vk.msaa_depth_pass));
    /* (its framebuffer is sized from the target: make_msaa_sized) */

    /* the samples read texel by texel (texelFetch: the sampler's filters aren't used) */
    sampler_info.magFilter = VK_FILTER_NEAREST;
    sampler_info.minFilter = VK_FILTER_NEAREST;
    sampler_info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    sampler_info.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sampler_info.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sampler_info.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sampler_info.maxLod = 0.0f;
    CHECK(vkCreateSampler(renderer.gpu.device(), &sampler_info, NULL, &vk.msaa_sampler));
    binding.binding = 0;
    binding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    binding.descriptorCount = 1;
    binding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    set_layout_info.bindingCount = 1;
    set_layout_info.pBindings = &binding;
    CHECK(vkCreateDescriptorSetLayout(renderer.gpu.device(), &set_layout_info, NULL, &vk.msaa_set_layout));
    pool_info.maxSets = 1;
    pool_info.poolSizeCount = 1;
    pool_info.pPoolSizes = &pool_size;
    CHECK(vkCreateDescriptorPool(renderer.gpu.device(), &pool_info, NULL, &vk.msaa_pool));
    set_info.descriptorPool = vk.msaa_pool;
    set_info.descriptorSetCount = 1;
    set_info.pSetLayouts = &vk.msaa_set_layout;
    CHECK(vkAllocateDescriptorSets(renderer.gpu.device(), &set_info, &vk.msaa_set));   /* (pointed by msaa_point) */
    layout_info.setLayoutCount = 1;
    layout_info.pSetLayouts = &vk.msaa_set_layout;
    CHECK(vkCreatePipelineLayout(renderer.gpu.device(), &layout_info, NULL, &vk.msaa_depth_layout));

    if (renderer.gpu.make_shader(quad_vert_spirv, sizeof quad_vert_spirv, &vertex_shader) ||
        renderer.gpu.make_shader(msaa_depth_frag_spirv, sizeof msaa_depth_frag_spirv, &fragment_shader)) {
        vkDestroyShaderModule(renderer.gpu.device(), vertex_shader, NULL);
        return -1;
    }
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vertex_shader;
    stages[0].pName = "main";
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fragment_shader;
    stages[1].pName = "main";
    assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    viewport.viewportCount = 1;
    viewport.scissorCount = 1;
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.cullMode = VK_CULL_MODE_NONE;
    raster.frontFace = VK_FRONT_FACE_CLOCKWISE;
    raster.lineWidth = 1.0f;
    multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    blend.attachmentCount = 1;
    blend.pAttachments = &blend_attachment;
    depth_state.depthTestEnable = VK_TRUE;      /* (a depth is written only with the test on) */
    depth_state.depthWriteEnable = VK_TRUE;
    depth_state.depthCompareOp = VK_COMPARE_OP_ALWAYS;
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
    info.pDepthStencilState = &depth_state;
    info.pDynamicState = &dynamic;
    info.layout = vk.msaa_depth_layout;
    info.renderPass = vk.msaa_depth_pass;
    info.subpass = 0;
    result = renderer.pipeline_cache.make_pipelines(1, &info, NULL, &vk.msaa_depth_pipeline);
    vkDestroyShaderModule(renderer.gpu.device(), vertex_shader, NULL);
    vkDestroyShaderModule(renderer.gpu.device(), fragment_shader, NULL);
    if (result != VK_SUCCESS) {
        vk.msaa_depth_pipeline = VK_NULL_HANDLE;
        fprintf(stderr, "[ngl_vk] rn113: vkCreateGraphicsPipelines (MSAA's depth) failed (%d)\n", (int)result);
        return -1;
    }
    return 0;
}

/* MSAA's images, passes, framebuffers and depth parts, at the end of make_target (the target and depth are made): the
 * samples asked for (msaa_wanted), fewer where the device can't draw or sample that many or the picture is very large
 * (MSAA_MOST_SAMPLES); none of it when 1 is asked or something can't be made (said on stderr: drawn with one sample).
 * The twins are made with the pipelines (msaa_twin) and checked when all are made (msaa_finish). */
/* [rexglue-native thread2] 2026-11-24: MSAA's parts sized from the target (at init and at ngl_vk_set_target_size):
 * the multisampled color and depth, the first half's framebuffer (their resolve into the target) and the depth
 * pass's (the target and the one-sample depth). The passes are made already; vk.target_view and vk.depth_view are
 * the current target's. */
static int make_msaa_sized(void)
{
    VkImageView views[3];
    VkFramebufferCreateInfo framebuffer_info = { VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO };

    if (make_msaa_image(TARGET_FORMAT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, &vk.msaa_color, &vk.msaa_color_memory,
                        &vk.msaa_color_view) ||
        make_msaa_image(DEPTH_FORMAT, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                        &vk.msaa_depth, &vk.msaa_depth_memory, &vk.msaa_depth_view))
        return -1;
    views[0] = vk.msaa_color_view;
    views[1] = vk.msaa_depth_view;
    views[2] = vk.target_view;
    framebuffer_info.renderPass = vk.msaa_opaque_pass;
    framebuffer_info.attachmentCount = 3;
    framebuffer_info.pAttachments = views;
    framebuffer_info.width = vk.width;
    framebuffer_info.height = vk.height;
    framebuffer_info.layers = 1;
    CHECK(vkCreateFramebuffer(renderer.gpu.device(), &framebuffer_info, NULL, &vk.msaa_framebuffer));
    views[0] = vk.target_view;
    views[1] = vk.depth_view;
    framebuffer_info.renderPass = vk.msaa_depth_pass;
    framebuffer_info.attachmentCount = 2;
    CHECK(vkCreateFramebuffer(renderer.gpu.device(), &framebuffer_info, NULL, &vk.msaa_depth_framebuffer));
    return 0;
}

/* [rexglue-native thread2] 2026-11-24: the depth pass's set pointed at the multisampled depth (read texel by texel
 * in its read-only layout), once it and the set are made */
static void msaa_point(void)
{
    renderer.gpu.point_image(vk.msaa_set, 0, vk.msaa_sampler, vk.msaa_depth_view,
                             VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
}

static int make_msaa_target(void)
{
    VkPhysicalDeviceProperties properties;
    VkSampleCountFlags can;
    uint32_t samples = msaa_wanted;

    vk.msaa_samples = 1u;
    if (samples < 2u)
        return 0;
    vkGetPhysicalDeviceProperties(renderer.gpu.physical_device(), &properties);
    can = properties.limits.framebufferColorSampleCounts & properties.limits.framebufferDepthSampleCounts &
          properties.limits.sampledImageDepthSampleCounts;
    while (samples >= 2u && (!(can & samples) || (uint64_t)vk.width * vk.height * samples > MSAA_MOST_SAMPLES))
        samples /= 2u;
    if (samples < 2u) {
        fprintf(stderr, "[ngl_vk] rn113: MSAA x%u asked for, but the device or the picture's size (%ux%u) allows "
                "none: drawn with one sample\n", msaa_wanted, vk.width, vk.height);
        return -1;
    }
    vk.msaa_samples = samples;
    /* [rexglue-native thread2] 2026-11-24: the passes and the depth's parts first, then what is sized from the
     * target (make_msaa_sized, shared with ngl_vk_set_target_size), then the set pointed at it */
    if (make_msaa_opaque_pass() || make_msaa_depth_parts() || make_msaa_sized())
        goto failed;
    msaa_point();
    return 0;
failed:
    fprintf(stderr, "[ngl_vk] rn113: MSAA x%u's parts couldn't all be made: drawn with one sample\n", samples);
    msaa_free();
    return -1;
}

/* When make_drawing has made every pipeline: each one-sample pipeline of the first half must have its twin, and the
 * passes the multisampled frame goes on with must be there; else MSAA is let go (said on stderr) */
static void msaa_finish(void)
{
    int missing = 0;

    if (vk.msaa_samples < 2u)
        return;
    for (int i = 0; i < MSAA_TWINS; i++) {
        if (*msaa_slot(i) && !vk.msaa_twin[i])
            missing++;
    }
    if (missing || !vk.msaa_depth_pipeline || !vk.opaque_pass || !vk.blend_pass || !vk.soft_depth) {
        fprintf(stderr, "[ngl_vk] rn113: MSAA let go (%d pipeline twins not made, or the halves' passes missing): "
                "drawn with one sample\n", missing);
        msaa_free();
        return;
    }
    fprintf(stderr, "[ngl_vk] rn113c: MSAA, %u samples a pixel for the 3D scene's opaque half (%ux%u)%s\n",
            vk.msaa_samples, vk.width, vk.height, vk.msaa_coverage ? ", cut-outs by coverage" : "");
}

/* After the multisampled first half (its color resolved into the target): the pass with one sample. The samples'
 * depth into the one-sample depth (msaa_depth.frag: each pixel's first sample; read in the depth's read-only
 * layout), then this frame's grass with its one-sample pipeline over the game's screen (view), as the one-sample
 * first half ends with it. Leaves the target and the depth as the one-sample first half does, for copy_soft_depth
 * and the second half. */
static void msaa_resolve_depth(const VkViewport *view)
{
    VkRenderPassBeginInfo pass = { VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO };
    VkRect2D whole = { { 0, 0 }, { vk.width, vk.height } };
    VkViewport all = { 0.0f, 0.0f, (float)vk.width, (float)vk.height, 0.0f, 1.0f };

    renderer.commands.depth_barrier(vk.msaa_depth, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                                    VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL,
                                    VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
                                    VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
    pass.renderPass = vk.msaa_depth_pass;
    pass.framebuffer = vk.msaa_depth_framebuffer;
    pass.renderArea = whole;
    vkCmdBeginRenderPass(renderer.commands.buffer(), &pass, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdSetViewport(renderer.commands.buffer(), 0, 1, &all);
    vkCmdSetScissor(renderer.commands.buffer(), 0, 1, &whole);
    vkCmdBindPipeline(renderer.commands.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, vk.msaa_depth_pipeline);
    vkCmdBindDescriptorSets(renderer.commands.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, vk.msaa_depth_layout, 0, 1,
                            &vk.msaa_set, 0, NULL);
    vkCmdDraw(renderer.commands.buffer(), 3, 1, 0, 0);
    mesh_viewport(view);        /* [acct2-bro] 2026-11-28 proven1128 (5): (vkCmdSetViewport, kept) */
    draw_grass_floored(NULL);   /* (the whole target as its scissor, given back; proven1128 (5): with the floor) */
    vkCmdEndRenderPass(renderer.commands.buffer());
    renderer.commands.depth_barrier(
        vk.msaa_depth, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL,
        VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, VK_ACCESS_SHADER_READ_BIT,
        VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
        VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
        VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT);
}
