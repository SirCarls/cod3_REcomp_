/* Part of ngl_vk.cpp (included there, in order; lines 3934-4211 of the one-file version): the multisampled twins of the mesh, water and layer pipelines. */

/* [rexglue-native thread2] 2026-11-24: MSAA's twins made again at another sample count (ngl_vk_set_target_size steps
 * MSAA down when a new size is too large for its samples). A twin is the opaque mesh pipeline's create info with the
 * samples and the multisampled pass (msaa_twin); that info lives in make_mesh_pipeline's locals, so the state it had
 * when the first twin was made is kept here (copied, its pointers pointed at the copies). The three twins differ only
 * in their culling (msaa_slot's order: none, the front faces, the back faces). The shader modules are made again from
 * the same SPIR-V and freed after, as make_mesh_pipeline does. */
static struct {
    int kept;
    VkVertexInputBindingDescription binding;
    VkVertexInputAttributeDescription attributes[8];
    VkPipelineVertexInputStateCreateInfo vertex_input;
    VkPipelineInputAssemblyStateCreateInfo assembly;
    VkPipelineViewportStateCreateInfo viewport;
    VkPipelineRasterizationStateCreateInfo raster;
    VkPipelineMultisampleStateCreateInfo multisample;
    VkPipelineColorBlendAttachmentState blend_attachment;
    VkPipelineColorBlendStateCreateInfo blend;
    VkPipelineDepthStencilStateCreateInfo depth;
    VkDynamicState dynamic_states[2];
    VkPipelineDynamicStateCreateInfo dynamic;
    VkPipelineLayout layout;
} msaa_recipe;

static void msaa_keep_recipe(const VkGraphicsPipelineCreateInfo *info)
{
    const VkPipelineVertexInputStateCreateInfo *input = info->pVertexInputState;

    msaa_recipe.kept = 0;
    if (input->vertexBindingDescriptionCount != 1u || input->vertexAttributeDescriptionCount > 8u ||
        info->pColorBlendState->attachmentCount != 1u || info->pDynamicState->dynamicStateCount != 2u)
        return;     /* (not the shape it has today: not kept, and MSAA can't be stepped down) */
    msaa_recipe.binding = input->pVertexBindingDescriptions[0];
    memcpy(msaa_recipe.attributes, input->pVertexAttributeDescriptions,
           input->vertexAttributeDescriptionCount * sizeof msaa_recipe.attributes[0]);
    msaa_recipe.vertex_input = *input;
    msaa_recipe.vertex_input.pVertexBindingDescriptions = &msaa_recipe.binding;
    msaa_recipe.vertex_input.pVertexAttributeDescriptions = msaa_recipe.attributes;
    msaa_recipe.assembly = *info->pInputAssemblyState;
    msaa_recipe.viewport = *info->pViewportState;
    msaa_recipe.raster = *info->pRasterizationState;
    msaa_recipe.multisample = *info->pMultisampleState;
    msaa_recipe.blend_attachment = info->pColorBlendState->pAttachments[0];
    msaa_recipe.blend = *info->pColorBlendState;
    msaa_recipe.blend.pAttachments = &msaa_recipe.blend_attachment;
    msaa_recipe.depth = *info->pDepthStencilState;
    memcpy(msaa_recipe.dynamic_states, info->pDynamicState->pDynamicStates, sizeof msaa_recipe.dynamic_states);
    msaa_recipe.dynamic = *info->pDynamicState;
    msaa_recipe.dynamic.pDynamicStates = msaa_recipe.dynamic_states;
    msaa_recipe.layout = info->layout;
    msaa_recipe.kept = 1;
}

/* The three twins at vk.msaa_samples into the multisampled pass vk.msaa_opaque_pass (both new; vk.msaa_twin empty);
 * 0 when every one-sample pipeline has its twin */
static int msaa_make_twins(void)
{
    static const VkCullModeFlags culls[MSAA_TWINS] = { VK_CULL_MODE_NONE, VK_CULL_MODE_FRONT_BIT,
                                                       VK_CULL_MODE_BACK_BIT };
    VkShaderModule vertex_shader = VK_NULL_HANDLE, fragment_shader = VK_NULL_HANDLE;
    VkPipelineShaderStageCreateInfo stages[2] = {
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO },
    };
    VkPipelineRasterizationStateCreateInfo raster = msaa_recipe.raster;
    VkPipelineMultisampleStateCreateInfo multisample = msaa_recipe.multisample;
    VkGraphicsPipelineCreateInfo info = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };
    int missing = 0;

    if (!msaa_recipe.kept || vk.msaa_samples < 2u)
        return -1;
    if (make_mesh_vertex(&vertex_shader) ||     /* [rexglue-native thread2] 2026-12-01 weapon-p1: the builds */
        make_mesh_fragment(renderer.material_kinds.fabric_sets() ? MESH_FABRIC : MESH_FOUR_SETS, &fragment_shader)) {
        vkDestroyShaderModule(renderer.gpu.device(), vertex_shader, NULL);
        return -1;
    }
    /* the coverage build, as make_mesh_pipeline makes it (rn113b: told the new count by msaa_twin) */
    if (renderer.material_kinds.fabric_sets() && make_mesh_fragment(MESH_COVERAGE, &vk.msaa_mesh_fragment))
        vk.msaa_mesh_fragment = VK_NULL_HANDLE;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vertex_shader;
    stages[0].pName = "main";
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fragment_shader;
    stages[1].pName = "main";
    /* [rexglue-native thread2] 2026-11-24 rz: as make_mesh_pipeline's stages (NULL in standard Z, as before) */
    stages[0].pSpecializationInfo = renderer.depth_direction.shader_constants();
    stages[1].pSpecializationInfo = renderer.depth_direction.shader_constants();
    info.stageCount = 2;
    info.pStages = stages;
    info.pVertexInputState = &msaa_recipe.vertex_input;
    info.pInputAssemblyState = &msaa_recipe.assembly;
    info.pViewportState = &msaa_recipe.viewport;
    info.pRasterizationState = &raster;
    info.pMultisampleState = &multisample;
    info.pColorBlendState = &msaa_recipe.blend;
    info.pDepthStencilState = &msaa_recipe.depth;
    info.pDynamicState = &msaa_recipe.dynamic;
    info.layout = msaa_recipe.layout;
    info.renderPass = vk.render_pass;
    info.subpass = 0;
    vk.msaa_coverage = 0;
    for (int slot = 0; slot < MSAA_TWINS; slot++) {
        raster.cullMode = culls[slot];
        msaa_twin(&info, &multisample, slot, *msaa_slot(slot));
        missing += *msaa_slot(slot) && !vk.msaa_twin[slot];
    }
    vkDestroyShaderModule(renderer.gpu.device(), vertex_shader, NULL);
    vkDestroyShaderModule(renderer.gpu.device(), fragment_shader, NULL);
    vkDestroyShaderModule(renderer.gpu.device(), vk.msaa_mesh_fragment, NULL);
    vk.msaa_mesh_fragment = VK_NULL_HANDLE;
    return missing ? -1 : 0;
}

/* [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 11: the NGL_VK_TAIL_WATER draws' twins for the
 * multisampled first half (ngl_vk.h tail_draw): the opaque mesh pipeline's state as kept for the twins (msaa_recipe),
 * blended as mesh_blend_pipeline is ([0]: color SRC_ALPHA / ONE_MINUS_SRC_ALPHA, alpha ONE / ONE_MINUS_SRC_ALPHA, no
 * depth written) and as mesh_blend_depth_pipeline is ([1]: SRC_ALPHA / ONE_MINUS_SRC_ALPHA on the alpha too, depth
 * written with the meshes' test), no culling (blended_cull drops faces in mesh.frag), at vk.msaa_samples into
 * vk.msaa_opaque_pass, with the one-sample fragment build (MESH_FABRIC / MESH_FOUR_SETS, not the coverage build): the
 * shader runs once a pixel and its alpha test keeps or kills the whole pixel, as the one-sample draw's does, so no
 * sample takes a share of a killed pixel (its depth included). Made with the second layers' pipeline, kept aside and
 * let go with it. Not made: the tail isn't drawn under MSAA (ngl_vk_tail_ready 0). */
static void make_water_msaa(void)
{
    VkShaderModule vertex_shader = VK_NULL_HANDLE, fragment_shader = VK_NULL_HANDLE;
    VkPipelineShaderStageCreateInfo stages[2] = {
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO },
    };
    VkPipelineRasterizationStateCreateInfo raster = msaa_recipe.raster;
    VkPipelineMultisampleStateCreateInfo multisample = msaa_recipe.multisample;
    VkPipelineColorBlendAttachmentState blend_attachment = msaa_recipe.blend_attachment;
    VkPipelineColorBlendStateCreateInfo blend = msaa_recipe.blend;
    VkPipelineDepthStencilStateCreateInfo depth = msaa_recipe.depth;
    VkGraphicsPipelineCreateInfo info = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };

    if (vk.water_msaa_pipeline[0] || vk.water_msaa_pipeline[1] || !renderer.gpu.device() || vk.msaa_samples < 2u ||
        !vk.msaa_opaque_pass || !msaa_recipe.kept)
        return;
    if (make_mesh_vertex(&vertex_shader) ||
        make_mesh_fragment(renderer.material_kinds.fabric_sets() ? MESH_FABRIC : MESH_FOUR_SETS, &fragment_shader)) {
        vkDestroyShaderModule(renderer.gpu.device(), vertex_shader, NULL);
        fprintf(stderr, "[ngl_vk] oldclasses batch 11: the water's MSAA shaders couldn't be made: no tail under "
                "MSAA\n");
        return;
    }
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vertex_shader;
    stages[0].pName = "main";
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fragment_shader;
    stages[1].pName = "main";
    stages[0].pSpecializationInfo = renderer.depth_direction.shader_constants();   /* as msaa_make_twins' stages */
    stages[1].pSpecializationInfo = renderer.depth_direction.shader_constants();
    raster.cullMode = VK_CULL_MODE_NONE;
    multisample.rasterizationSamples = (VkSampleCountFlagBits)vk.msaa_samples;
    blend_attachment.blendEnable = VK_TRUE;
    blend_attachment.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
    blend_attachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    blend_attachment.colorBlendOp = VK_BLEND_OP_ADD;
    blend_attachment.alphaBlendOp = VK_BLEND_OP_ADD;
    blend.pAttachments = &blend_attachment;
    info.stageCount = 2;
    info.pStages = stages;
    info.pVertexInputState = &msaa_recipe.vertex_input;
    info.pInputAssemblyState = &msaa_recipe.assembly;
    info.pViewportState = &msaa_recipe.viewport;
    info.pRasterizationState = &raster;
    info.pMultisampleState = &multisample;
    info.pColorBlendState = &blend;
    info.pDepthStencilState = &depth;
    info.pDynamicState = &msaa_recipe.dynamic;
    info.layout = msaa_recipe.layout;
    info.renderPass = vk.msaa_opaque_pass;
    info.subpass = 0;
    for (int k = 0; k < 2; k++) {
        blend_attachment.srcAlphaBlendFactor = k ? VK_BLEND_FACTOR_SRC_ALPHA : VK_BLEND_FACTOR_ONE;
        blend_attachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        depth.depthWriteEnable = k ? VK_TRUE : VK_FALSE;
        if (renderer.pipeline_cache.make_pipelines(1, &info, NULL, &vk.water_msaa_pipeline[k]) != VK_SUCCESS)
            vk.water_msaa_pipeline[k] = VK_NULL_HANDLE;
    }
    if (!vk.water_msaa_pipeline[0] || !vk.water_msaa_pipeline[1])
        fprintf(stderr, "[ngl_vk] oldclasses batch 11: a water MSAA pipeline couldn't be made: no tail under MSAA\n");
    vkDestroyShaderModule(renderer.gpu.device(), vertex_shader, NULL);
    vkDestroyShaderModule(renderer.gpu.device(), fragment_shader, NULL);
}

/* [acct2-bro] 2026-11-28 proven1128 (3): the second layers' pipeline for the multisampled first half
 * (ngl_vk_set_msaa_layers): the opaque mesh pipeline's state as kept for the twins (msaa_recipe), blended as
 * mesh_blend_pipeline is (color: source alpha, one minus source alpha; alpha: one, one minus source alpha), not
 * writing depth, no culling (as the blended pipeline), at vk.msaa_samples into vk.msaa_opaque_pass, with the twins'
 * fragment shader (mesh.frag's coverage build with the fabric's sets: every sample, a blended draw being no
 * cut-out; the four-sets build without them). Not made without MSAA or the kept state: the layers then go into the
 * blended half, as before. Made after the camos' (make_camo_paint), kept aside with them while MSAA steps
 * down (msaa_parts), let go with MSAA (msaa_free) and at shutdown. */
static void make_layer_msaa(void)
{
    VkShaderModule vertex_shader = VK_NULL_HANDLE, fragment_shader = VK_NULL_HANDLE;
    VkPipelineShaderStageCreateInfo stages[2] = {
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO },
    };
    VkPipelineRasterizationStateCreateInfo raster = msaa_recipe.raster;
    VkPipelineMultisampleStateCreateInfo multisample = msaa_recipe.multisample;
    VkPipelineColorBlendAttachmentState blend_attachment = msaa_recipe.blend_attachment;
    VkPipelineColorBlendStateCreateInfo blend = msaa_recipe.blend;
    VkPipelineDepthStencilStateCreateInfo depth = msaa_recipe.depth;
    VkGraphicsPipelineCreateInfo info = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };
    /* [acct2-bro] 2026-11-28 rz-on-popv: and, reversed, REVERSED_DEPTH after the samples, as msaa_twin's
     * coverage stage takes them; standard Z: the samples alone, as before */
    VkSpecializationMapEntry entries[2] = { { 0, 0, sizeof(int32_t) },
                                            { DepthDirection::SHADER_CONSTANT_ID, sizeof(int32_t), sizeof(int32_t) } };
    int32_t values[2] = { (int32_t)vk.msaa_samples, 1 };
    const uint32_t entry_count = renderer.depth_direction.is_reversed() ? 2u : 1u;
    VkSpecializationInfo special = { entry_count, entries, entry_count * sizeof(int32_t), values };

    make_water_msaa();  /* oldclasses batch 11: with it, whatever happens to it below */
    if (vk.layer_msaa_pipeline || !renderer.gpu.device() || vk.msaa_samples < 2u || !vk.msaa_opaque_pass ||
        !msaa_recipe.kept)
        return;
    if (make_mesh_vertex(&vertex_shader) ||     /* [rexglue-native thread2] 2026-12-01 weapon-p1: the builds */
        make_mesh_fragment(renderer.material_kinds.fabric_sets() ? MESH_COVERAGE : MESH_FOUR_SETS, &fragment_shader)) {
        vkDestroyShaderModule(renderer.gpu.device(), vertex_shader, NULL);
        fprintf(stderr, "[ngl_vk] proven1128: the second layers' MSAA shaders couldn't be made: they stay in the "
                "blended half\n");
        return;
    }
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vertex_shader;
    stages[0].pName = "main";
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fragment_shader;
    stages[1].pName = "main";
    /* [acct2-bro] 2026-11-28 rz-on-popv: the vertex stage and the four-sets build as the twins' (rz's
     * constants: NULL in standard Z, as before) */
    stages[0].pSpecializationInfo = renderer.depth_direction.shader_constants();
    stages[1].pSpecializationInfo = renderer.material_kinds.fabric_sets() ? &special
                                                                          : renderer.depth_direction.shader_constants();
    raster.cullMode = VK_CULL_MODE_NONE;
    multisample.rasterizationSamples = (VkSampleCountFlagBits)vk.msaa_samples;
    blend_attachment.blendEnable = VK_TRUE;
    blend_attachment.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
    blend_attachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    blend_attachment.colorBlendOp = VK_BLEND_OP_ADD;
    blend_attachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    blend_attachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    blend_attachment.alphaBlendOp = VK_BLEND_OP_ADD;
    blend.pAttachments = &blend_attachment;
    depth.depthWriteEnable = VK_FALSE;
    info.stageCount = 2;
    info.pStages = stages;
    info.pVertexInputState = &msaa_recipe.vertex_input;
    info.pInputAssemblyState = &msaa_recipe.assembly;
    info.pViewportState = &msaa_recipe.viewport;
    info.pRasterizationState = &raster;
    info.pMultisampleState = &multisample;
    info.pColorBlendState = &blend;
    info.pDepthStencilState = &depth;
    info.pDynamicState = &msaa_recipe.dynamic;
    info.layout = msaa_recipe.layout;
    info.renderPass = vk.msaa_opaque_pass;
    info.subpass = 0;
    if (renderer.pipeline_cache.make_pipelines(1, &info, NULL, &vk.layer_msaa_pipeline) != VK_SUCCESS) {
        vk.layer_msaa_pipeline = VK_NULL_HANDLE;
        fprintf(stderr, "[ngl_vk] proven1128: the second layers' MSAA pipeline couldn't be made: they stay in the "
                "blended half\n");
    }
    vkDestroyShaderModule(renderer.gpu.device(), vertex_shader, NULL);
    vkDestroyShaderModule(renderer.gpu.device(), fragment_shader, NULL);
}

/* [acct2-bro] 2026-11-28 proven1128 (3): a world's second layer (ngl_vk.h ngl_vk_set_msaa_layers): blended by its
 * alpha, its alpha its corners' alone, not of the effect layer or soft */
static int msaa_layer_kind(const struct ngl_vk_mesh_draw *d)
{
    return d->alpha == NGL_VK_ALPHA_BLEND && d->corner_alpha == 1 && d->blend == NGL_VK_BLEND_ALPHA &&
           !d->effect_layer && !d->soft_depth;
}
