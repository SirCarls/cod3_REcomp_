/* Part of ngl_vk.c (included there, in order; lines 3233-3472 of the one-file version): building a pipeline, and the 2D quad pipelines. */

static int make_pipeline(void)
{
    VkSamplerCreateInfo sampler_info = { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
    VkDescriptorSetLayoutBinding binding = { 0 };
    VkDescriptorSetLayoutCreateInfo set_layout_info = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
    VkDescriptorPoolSize pool_size = { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                                       1 + MAX_TEXTURES + DOF_SETS + POST_SETS + OUTPUT_SETS + EMPTY_CUBE_SETS + WINDOW_FX_SETS };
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
    VkPipelineColorBlendAttachmentState blend_attachment = { 0 };
    VkPipelineColorBlendStateCreateInfo blend = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO };
    VkPipelineDepthStencilStateCreateInfo no_depth = {
        VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO };     /* drawn over everything */
    VkDynamicState dynamic_states[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    VkPipelineDynamicStateCreateInfo dynamic = { VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO };
    VkGraphicsPipelineCreateInfo info = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };
    VkResult result;

    sampler_info.magFilter = VK_FILTER_LINEAR;
    sampler_info.minFilter = VK_FILTER_LINEAR;
    sampler_info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;   /* a texture's own levels blended, as the GPU does */
    sampler_info.maxLod = VK_LOD_CLAMP_NONE;
    sampler_info.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sampler_info.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sampler_info.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    CHECK(vkCreateSampler(vk.device, &sampler_info, NULL, &vk.sampler));
    /* [acct2-bro] 2026-11-12: the anisotropic one (ngl_vk_set_anisotropy), the same otherwise */
    if (vk.anisotropy_feature && anisotropy_asked > 1.0f) {
        VkPhysicalDeviceProperties gpu;

        vkGetPhysicalDeviceProperties(vk.gpu, &gpu);
        vk.anisotropy = anisotropy_asked < gpu.limits.maxSamplerAnisotropy ? anisotropy_asked
                                                                           : gpu.limits.maxSamplerAnisotropy;
        if (vk.anisotropy < 1.0f)
            vk.anisotropy = 1.0f;
        sampler_info.anisotropyEnable = VK_TRUE;
        sampler_info.maxAnisotropy = vk.anisotropy;
        CHECK(vkCreateSampler(vk.device, &sampler_info, NULL, &vk.aniso_sampler));
        sampler_info.anisotropyEnable = VK_FALSE;
        sampler_info.maxAnisotropy = 0.0f;
    }

    binding.binding = 0;
    binding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    binding.descriptorCount = 1;
    binding.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;    /* the grass reads two in its
                                                                                      * vertex shader */
    set_layout_info.bindingCount = 1;
    set_layout_info.pBindings = &binding;
    CHECK(vkCreateDescriptorSetLayout(vk.device, &set_layout_info, NULL, &vk.set_layout));
    pool_info.maxSets = 1 + MAX_TEXTURES + DOF_SETS + POST_SETS + OUTPUT_SETS + EMPTY_CUBE_SETS + WINDOW_FX_SETS;
    pool_info.poolSizeCount = 1;
    pool_info.pPoolSizes = &pool_size;
    CHECK(vkCreateDescriptorPool(vk.device, &pool_info, NULL, &vk.descriptor_pool));
    set_info.descriptorPool = vk.descriptor_pool;
    set_info.descriptorSetCount = 1;
    set_info.pSetLayouts = &vk.set_layout;
    CHECK(vkAllocateDescriptorSets(vk.device, &set_info, &vk.set));
    layout_info.setLayoutCount = 1;
    layout_info.pSetLayouts = &vk.set_layout;
    CHECK(vkCreatePipelineLayout(vk.device, &layout_info, NULL, &vk.pipeline_layout));

    if (make_shader(quad_vert_spirv, sizeof quad_vert_spirv, &vertex_shader) ||
        make_shader(quad_frag_spirv, sizeof quad_frag_spirv, &fragment_shader))
        return -1;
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
    raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    raster.lineWidth = 1.0f;
    multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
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
    info.layout = vk.pipeline_layout;
    info.renderPass = vk.render_pass;
    info.subpass = 0;
    result = renderer.pipeline_cache.make_pipelines(1, &info, NULL, &vk.pipeline);
    vkDestroyShaderModule(vk.device, vertex_shader, NULL);
    vkDestroyShaderModule(vk.device, fragment_shader, NULL);
    if (result != VK_SUCCESS) {
        fprintf(stderr, "[ngl_vk] vkCreateGraphicsPipelines failed (%d)\n", (int)result);
        return -1;
    }
    return 0;
}

/* [rexglue-native-render] 2026-11-11 rn48l: in the quads' loops (the plain quad pipeline bound before the loop and
 * vk.quad_bound_added set to 0 there): the adding pipeline for a run of NGL_VK_QUAD_ADD corners, else the plain one,
 * bound only when it changes (both have quad_layout, so the bound sets and push constants stay) */
static void bind_quad_pipeline(int added)
{
    if (added && !vk.quad_add_pipeline)
        added = 0;
    if (added == vk.quad_bound_added)
        return;
    vkCmdBindPipeline(vk.commands, VK_PIPELINE_BIND_POINT_GRAPHICS, added ? vk.quad_add_pipeline : vk.quad_pipeline);
    vk.quad_bound_added = added;
}

static int make_quad_pipeline(void)
{
    VkPushConstantRange screen_size = { VK_SHADER_STAGE_VERTEX_BIT, 0, 2 * sizeof(float) };
    VkPipelineLayoutCreateInfo layout_info = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
    VkShaderModule vertex_shader = VK_NULL_HANDLE, fragment_shader = VK_NULL_HANDLE;
    VkPipelineShaderStageCreateInfo stages[2] = {
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO },
    };
    VkVertexInputBindingDescription binding = { 0, sizeof(struct ngl_vk_vertex), VK_VERTEX_INPUT_RATE_VERTEX };
    VkVertexInputAttributeDescription attributes[4] = {
        { 0, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(struct ngl_vk_vertex, x) },
        { 1, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(struct ngl_vk_vertex, u) },
        { 2, 0, VK_FORMAT_B8G8R8A8_UNORM, offsetof(struct ngl_vk_vertex, color) },
        { 3, 0, VK_FORMAT_R32_SFLOAT, offsetof(struct ngl_vk_vertex, textured) },
    };
    VkPipelineVertexInputStateCreateInfo vertex_input = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
    VkPipelineInputAssemblyStateCreateInfo assembly = {
        VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO };
    VkPipelineViewportStateCreateInfo viewport = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO };
    VkPipelineRasterizationStateCreateInfo raster = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
    VkPipelineMultisampleStateCreateInfo multisample = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO };
    VkPipelineColorBlendAttachmentState blend_attachment = { 0 };
    VkPipelineColorBlendStateCreateInfo blend = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO };
    VkPipelineDepthStencilStateCreateInfo no_depth = {
        VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO };     /* drawn over everything */
    VkDynamicState dynamic_states[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    VkPipelineDynamicStateCreateInfo dynamic = { VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO };
    VkGraphicsPipelineCreateInfo info = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };
    VkResult result;

    layout_info.setLayoutCount = 1;
    layout_info.pSetLayouts = &vk.set_layout;
    layout_info.pushConstantRangeCount = 1;
    layout_info.pPushConstantRanges = &screen_size;
    CHECK(vkCreatePipelineLayout(vk.device, &layout_info, NULL, &vk.quad_layout));

    if (make_shader(quad2d_vert_spirv, sizeof quad2d_vert_spirv, &vertex_shader) ||
        make_shader(quad2d_frag_spirv, sizeof quad2d_frag_spirv, &fragment_shader))
        return -1;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vertex_shader;
    stages[0].pName = "main";
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fragment_shader;
    stages[1].pName = "main";
    vertex_input.vertexBindingDescriptionCount = 1;
    vertex_input.pVertexBindingDescriptions = &binding;
    vertex_input.vertexAttributeDescriptionCount = (uint32_t)(sizeof attributes / sizeof attributes[0]);
    vertex_input.pVertexAttributeDescriptions = attributes;
    assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    viewport.viewportCount = 1;
    viewport.scissorCount = 1;
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.cullMode = VK_CULL_MODE_NONE;
    raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    raster.lineWidth = 1.0f;
    multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    /* ordinary alpha blending, in the order the quads come */
    blend_attachment.blendEnable = VK_TRUE;
    blend_attachment.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
    blend_attachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    blend_attachment.colorBlendOp = VK_BLEND_OP_ADD;
    blend_attachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    blend_attachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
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
    info.layout = vk.quad_layout;
    info.renderPass = vk.render_pass;
    info.subpass = 0;
    result = renderer.pipeline_cache.make_pipelines(1, &info, NULL, &vk.quad_pipeline);
    /* [rexglue-native-render] 2026-11-11 rn48l: the same pipeline adding (source x source alpha + what is there, the
     * target's alpha kept), for quads marked NGL_VK_QUAD_ADD; without it they are drawn alpha-blended, as before */
    if (result == VK_SUCCESS) {
        blend_attachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
        blend_attachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
        blend_attachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        if (renderer.pipeline_cache.make_pipelines(1, &info, NULL, &vk.quad_add_pipeline) != VK_SUCCESS)
            vk.quad_add_pipeline = VK_NULL_HANDLE;
    }
    vkDestroyShaderModule(vk.device, vertex_shader, NULL);
    vkDestroyShaderModule(vk.device, fragment_shader, NULL);
    if (result != VK_SUCCESS) {
        fprintf(stderr, "[ngl_vk] vkCreateGraphicsPipelines (quads) failed (%d)\n", (int)result);
        return -1;
    }
    return make_host_buffer((VkDeviceSize)MAX_VERTICES * sizeof(struct ngl_vk_vertex),
                            VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, &vk.vertices, &vk.vertex_memory, &vk.vertex_data);
}
