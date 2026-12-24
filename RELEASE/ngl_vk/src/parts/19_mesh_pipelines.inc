/* Part of ngl_vk.cpp (included there, in order; lines 4212-4584 of the one-file version): the mesh pipelines. */

/* [rexglue-native thread2] 2026-11-24 rz: pipelines_only 1: only the pipelines and their MSAA twins, into the layout
 * made already (apply_reversed_depth makes them again for the other depth convention); 0: all of it, as before */
static int make_mesh_pipeline_parts(int pipelines_only)
{
    VkPushConstantRange matrices = { VK_SHADER_STAGE_VERTEX_BIT, 0, 32 * sizeof(float) };
    VkPipelineLayoutCreateInfo layout_info = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
    VkShaderModule vertex_shader = VK_NULL_HANDLE, fragment_shader = VK_NULL_HANDLE;
    VkPipelineShaderStageCreateInfo stages[2] = {
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO },
    };
    VkVertexInputBindingDescription binding = { 0, NGL_VK_CORNER_FLOATS * sizeof(float), VK_VERTEX_INPUT_RATE_VERTEX };
    VkVertexInputAttributeDescription attributes[5] = {
        { 0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0 },                   /* position */
        { 1, 0, VK_FORMAT_R32G32_SFLOAT, 3 * sizeof(float) },      /* texture coordinates */
        { 2, 0, VK_FORMAT_R32G32_SFLOAT, 5 * sizeof(float) },      /* lightmap coordinates */
        { 3, 0, VK_FORMAT_B8G8R8A8_UNORM, 7 * sizeof(float) },     /* color: a D3DCOLOR's bytes */
        { 4, 0, VK_FORMAT_R32G32B32_SFLOAT, 8 * sizeof(float) },   /* normal (0, 0, 0: none) */
    };
    /* [rexglue-native] 2026-11-09: sets 4 and 5 hold the uniforms' fabric mask and swatch (mesh.frag); rn34: set 6 the
     * gun metal's cube (the same one-sampler layout: the view is a cube) */
    const VkDescriptorSetLayout picture = renderer.picture_set_layout.handle();
    VkDescriptorSetLayout set_layouts[MESH_SETS_FABRIC] = { picture, picture, picture, vk.shadow_set_layout,
                                                            picture, picture, picture };
    VkPhysicalDeviceProperties properties;
    VkPipelineVertexInputStateCreateInfo vertex_input = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
    VkPipelineInputAssemblyStateCreateInfo assembly = {
        VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO };
    VkPipelineViewportStateCreateInfo viewport = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO };
    VkPipelineRasterizationStateCreateInfo raster = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
    VkPipelineMultisampleStateCreateInfo multisample = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO };
    VkPipelineColorBlendAttachmentState blend_attachment = { 0 };
    VkPipelineColorBlendStateCreateInfo blend = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO };
    VkPipelineDepthStencilStateCreateInfo depth = { VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO };
    VkDynamicState dynamic_states[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    VkPipelineDynamicStateCreateInfo dynamic = { VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO };
    VkGraphicsPipelineCreateInfo info = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };
    VkResult result;

    /* [rexglue-native] 2026-11-09: the fabric's two sets (rn34: and the gun metal's cube) only where the device binds
     * seven (Vulkan promises four; every desktop driver has eight or more); else the shader built without them */
    if (!pipelines_only) {  /* [rexglue-native thread2] 2026-11-24 rz: (the layout and its sets kept) */
        vkGetPhysicalDeviceProperties(renderer.gpu.physical_device(), &properties);
        renderer.material_kinds.set_fabric_sets(properties.limits.maxBoundDescriptorSets >= MESH_SETS_FABRIC);
        if (!renderer.material_kinds.fabric_sets())
            fprintf(stderr, "[ngl_vk] the device binds %u descriptor sets: the uniforms' fabric is drawn without its "
                    "mask and swatch, and the gun metal without its cube\n", properties.limits.maxBoundDescriptorSets);
        layout_info.setLayoutCount = renderer.material_kinds.fabric_sets() ? MESH_SETS_FABRIC : 4u;
        layout_info.pSetLayouts = set_layouts;
        layout_info.pushConstantRangeCount = 1;
        layout_info.pPushConstantRanges = &matrices;
        CHECK(vkCreatePipelineLayout(renderer.gpu.device(), &layout_info, NULL, &vk.mesh_layout));
        renderer.camo_paint.make(layout_info, renderer.device_loss_probe.sets_taken());
    }

    if (make_mesh_vertex(&vertex_shader) ||     /* [rexglue-native thread2] 2026-12-01 weapon-p1: the builds */
        make_mesh_fragment(renderer.material_kinds.fabric_sets() ? MESH_FABRIC : MESH_FOUR_SETS, &fragment_shader))
        return -1;
    /* [acct2-bro] 2026-11-22 rn113b: the mesh twins' fragment shader, mesh.frag with the cut-outs' coverage (made
     * only with MSAA and the fabric's sets; without it the twins share the one-sample shader) */
    if (vk.msaa_samples > 1u && renderer.material_kinds.fabric_sets() &&
        make_mesh_fragment(MESH_COVERAGE, &vk.msaa_mesh_fragment))
        vk.msaa_mesh_fragment = VK_NULL_HANDLE;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vertex_shader;
    stages[0].pName = "main";
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fragment_shader;
    stages[1].pName = "main";
    /* [rexglue-native thread2] 2026-11-24 rz: mesh.vert's and mesh.frag's REVERSED_DEPTH (NULL in standard Z) */
    stages[0].pSpecializationInfo = renderer.depth_direction.shader_constants();
    stages[1].pSpecializationInfo = renderer.depth_direction.shader_constants();
    vertex_input.vertexBindingDescriptionCount = 1;
    vertex_input.pVertexBindingDescriptions = &binding;
    vertex_input.vertexAttributeDescriptionCount = (uint32_t)(sizeof attributes / sizeof attributes[0]);
    vertex_input.pVertexAttributeDescriptions = attributes;
    assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    viewport.viewportCount = 1;
    viewport.scissorCount = 1;
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.cullMode = VK_CULL_MODE_NONE;
    raster.frontFace = VK_FRONT_FACE_CLOCKWISE;
    raster.lineWidth = 1.0f;
    multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    blend_attachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                                      VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    blend.attachmentCount = 1;
    blend.pAttachments = &blend_attachment;
    depth.depthTestEnable = VK_TRUE;
    depth.depthWriteEnable = VK_TRUE;
    /* [rexglue-native thread2] 2026-11-24 rz: LESS_OR_EQUAL, or GREATER_OR_EQUAL reversed; every pipeline below and
     * the MSAA twins (msaa_keep_recipe) inherit it, all but the shadow casters' */
    depth.depthCompareOp = renderer.depth_direction.nearer_or_level();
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
    info.pDepthStencilState = &depth;
    info.pDynamicState = &dynamic;
    info.layout = vk.mesh_layout;
    info.renderPass = vk.render_pass;
    info.subpass = 0;
    result = renderer.pipeline_cache.make_pipelines(1, &info, NULL, &vk.mesh_pipeline);
    msaa_keep_recipe(&info);    /* [rexglue-native thread2] 2026-11-24: for the twins made again (msaa_make_twins) */
    if (result == VK_SUCCESS)   /* [acct2-bro] 2026-11-22 rn113: its MSAA twin */
        msaa_twin(&info, &multisample, MSAA_MESH, vk.mesh_pipeline);
    /* [acct2-bro] 2026-11-13 rn69a: the two culling ones (front faces wind clockwise here, so CW is FRONT); without
     * them a draw that asks for culling is drawn from both sides, as before */
    if (result == VK_SUCCESS) {
        raster.cullMode = VK_CULL_MODE_FRONT_BIT;
        if (renderer.pipeline_cache.make_pipelines(1, &info, NULL, &vk.mesh_cull_pipeline[0]) !=
            VK_SUCCESS)
            vk.mesh_cull_pipeline[0] = VK_NULL_HANDLE;
        msaa_twin(&info, &multisample, MSAA_CULL_CW, vk.mesh_cull_pipeline[0]);  /* [acct2-bro] rn113 */
        raster.cullMode = VK_CULL_MODE_BACK_BIT;
        if (renderer.pipeline_cache.make_pipelines(1, &info, NULL, &vk.mesh_cull_pipeline[1]) !=
            VK_SUCCESS)
            vk.mesh_cull_pipeline[1] = VK_NULL_HANDLE;
        msaa_twin(&info, &multisample, MSAA_CULL_CCW, vk.mesh_cull_pipeline[1]);  /* [acct2-bro] rn113 */
        raster.cullMode = VK_CULL_MODE_NONE;    /* as before, for the pipelines that follow */
    }
    if (result == VK_SUCCESS) {
        blend_attachment.blendEnable = VK_TRUE;
        blend_attachment.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
        blend_attachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        blend_attachment.colorBlendOp = VK_BLEND_OP_ADD;
        blend_attachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        blend_attachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        blend_attachment.alphaBlendOp = VK_BLEND_OP_ADD;
        depth.depthWriteEnable = VK_FALSE;
        result = renderer.pipeline_cache.make_pipelines(1, &info, NULL, &vk.mesh_blend_pipeline);
    }
    /* [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 8: NGL_VK_BLEND_ALPHA_DEPTH: blended by alpha as
     * the blended one, Direct3D's SRC_ALPHA / INV_SRC_ALPHA on the alpha too, every channel, writing depth with the
     * meshes' own test (nearer or level), no bias, both faces (blended_cull drops faces in mesh.frag): cdWater
     * in an opaque list whose depth write is on (0x8214F770 sets ZWRITEENABLE from the scene's +0x3D4 before the
     * list, 0x8214F2A0 its ZFUNC; the water's Render changes neither). Not made: such draws are not drawn. */
    if (result == VK_SUCCESS) {
        VkPipelineColorBlendAttachmentState kept_blend = blend_attachment;

        blend_attachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
        blend_attachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        depth.depthWriteEnable = VK_TRUE;
        if (renderer.pipeline_cache.make_pipelines(1, &info, NULL, &vk.mesh_blend_depth_pipeline) != VK_SUCCESS)
            vk.mesh_blend_depth_pipeline = VK_NULL_HANDLE;
        depth.depthWriteEnable = VK_FALSE;  /* as before, for what follows */
        blend_attachment = kept_blend;
    }
    /* [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 9: cdSimpleAlpha's passes (ngl_vk.h
     * NGL_VK_BLEND_DEPTH_ONLY and the rest; its Render 0x820D5CB8). The pre-pass: no color, depth written with the
     * meshes' test. The main pass after it: blended as the blended, added or taken-away one, red, green and blue only
     * (COLORWRITEENABLE 7), no depth written, tested farther-or-level: ZFUNC 3 (LESSEQUAL) set raw at 0x820D6138 on
     * the console's reversed depth (1 near, 0 far), i.e. the opposite of the meshes' nearer-or-level, in whichever
     * convention ngl_vk is (made again by apply_reversed_depth). Mode 3 in the blended list: not blended, every
     * channel, depth written with the meshes' test. Each not made: its draws are not drawn. */
    if (result == VK_SUCCESS) {
        const VkPipelineColorBlendAttachmentState kept_blend = blend_attachment;
        const VkCompareOp meshes_test = depth.depthCompareOp;
        const VkColorComponentFlags rgb = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                                          VK_COLOR_COMPONENT_B_BIT;

        blend_attachment.blendEnable = VK_FALSE;
        blend_attachment.colorWriteMask = 0;
        depth.depthWriteEnable = VK_TRUE;
        if (renderer.pipeline_cache.make_pipelines(1, &info, NULL, &vk.mesh_depth_only_pipeline) != VK_SUCCESS)
            vk.mesh_depth_only_pipeline = VK_NULL_HANDLE;
        blend_attachment.colorWriteMask = rgb | VK_COLOR_COMPONENT_A_BIT;
        if (renderer.pipeline_cache.make_pipelines(1, &info, NULL, &vk.mesh_opaque_depth_pipeline) != VK_SUCCESS)
            vk.mesh_opaque_depth_pipeline = VK_NULL_HANDLE;
        depth.depthWriteEnable = VK_FALSE;
        depth.depthCompareOp = renderer.depth_direction.farther_or_level();
        blend_attachment = kept_blend;  /* the blended one's: SRC_ALPHA / INV_SRC_ALPHA, ADD */
        blend_attachment.colorWriteMask = rgb;
        if (renderer.pipeline_cache.make_pipelines(1, &info, NULL, &vk.mesh_alpha_behind_pipeline) != VK_SUCCESS)
            vk.mesh_alpha_behind_pipeline = VK_NULL_HANDLE;
        blend_attachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE;     /* added: behind + color x alpha */
        blend_attachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
        blend_attachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        if (renderer.pipeline_cache.make_pipelines(1, &info, NULL, &vk.mesh_add_behind_pipeline) != VK_SUCCESS)
            vk.mesh_add_behind_pipeline = VK_NULL_HANDLE;
        blend_attachment.colorBlendOp = VK_BLEND_OP_REVERSE_SUBTRACT;  /* taken away: behind - color x alpha */
        if (renderer.pipeline_cache.make_pipelines(1, &info, NULL, &vk.mesh_subtract_behind_pipeline) != VK_SUCCESS)
            vk.mesh_subtract_behind_pipeline = VK_NULL_HANDLE;
        depth.depthCompareOp = meshes_test;  /* as before, for what follows */
        blend_attachment = kept_blend;
    }
    /* [acct2-bro] 2026-11-22 SP lane, defect E: premultiplied (NGL_VK_BLEND_PREMULTIPLIED): color + behind x
     * (1 - alpha), the game's ONE / INV_SRC_ALPHA (the scopes' glass); not made: drawn by the blended one instead */
    if (result == VK_SUCCESS) {
        blend_attachment.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
        if (renderer.pipeline_cache.make_pipelines(1, &info, NULL, &vk.mesh_premultiplied_pipeline) !=
            VK_SUCCESS)
            vk.mesh_premultiplied_pipeline = VK_NULL_HANDLE;
        blend_attachment.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;    /* as the blended one left it */
    }
    if (result == VK_SUCCESS) {         /* added: behind + color x alpha */
        blend_attachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
        blend_attachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
        blend_attachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        result = renderer.pipeline_cache.make_pipelines(1, &info, NULL, &vk.mesh_add_pipeline);
    }
    if (result == VK_SUCCESS) {         /* taken away: behind - color x alpha */
        blend_attachment.colorBlendOp = VK_BLEND_OP_REVERSE_SUBTRACT;
        result = renderer.pipeline_cache.make_pipelines(1, &info, NULL, &vk.mesh_subtract_pipeline);
    }
    if (result == VK_SUCCESS) {         /* [waw-decomp] 2026-11-10: multiplied: behind x color (decals) */
        /* behind x color + behind x (1 - alpha): with the color already times its alpha, behind x lerp(1, color,
         * alpha), as CoD2's decals (mul_pfog) are drawn */
        blend_attachment.srcColorBlendFactor = VK_BLEND_FACTOR_DST_COLOR;
        blend_attachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        blend_attachment.colorBlendOp = VK_BLEND_OP_ADD;
        /* toward the eye, so it isn't lost in the surface it lies on; no slope part: at a grazing view that would
         * lift it through what covers it (CoD2's decals under the snow on the ground, cod2side15) */
        raster.depthBiasEnable = VK_TRUE;
        /* [rexglue-native thread2] 2026-11-24 rz: -1, or +1 */
        raster.depthBiasConstantFactor = renderer.depth_direction.bias_toward_the_eye();
        raster.depthBiasSlopeFactor = 0.0f;
        result = renderer.pipeline_cache.make_pipelines(1, &info, NULL, &vk.mesh_multiply_pipeline);
        raster.depthBiasEnable = VK_FALSE;  /* as the subtracting pipeline left them, for what follows */
        raster.depthBiasConstantFactor = 0.0f;
        raster.depthBiasSlopeFactor = 0.0f;
        blend_attachment.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
        blend_attachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
        blend_attachment.colorBlendOp = VK_BLEND_OP_REVERSE_SUBTRACT;
    }
    /* [rexglue-native stlo 2026-11-16] the scene decal list's surfaces (NGL_VK_BLEND_DECAL): not blended, no depth
     * written (as the blended pipelines), pulled toward the eye as the multiplied one, red, green and blue only; not made:
     * drawn by the blended pipeline instead */
    if (result == VK_SUCCESS) {
        VkPipelineColorBlendAttachmentState kept_decal = blend_attachment;

        blend_attachment.blendEnable = VK_FALSE;
        blend_attachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT;
        raster.depthBiasEnable = VK_TRUE;
        /* [rexglue-native thread2] 2026-11-24 rz: -1, +1 reversed (dynamic below: what is drawn takes the caller's) */
        raster.depthBiasConstantFactor = renderer.depth_direction.bias_toward_the_eye();
        raster.depthBiasSlopeFactor = 0.0f;
        /* [rexglue-native stlo 2026-11-17] their depth bias set as they are bound (ngl_vk_set_decal_depth_bias) */
        VkDynamicState decal_states[3] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR,
                                           VK_DYNAMIC_STATE_DEPTH_BIAS };
        VkPipelineDynamicStateCreateInfo decal_dynamic = dynamic;

        decal_dynamic.dynamicStateCount = 3;
        decal_dynamic.pDynamicStates = decal_states;
        info.pDynamicState = &decal_dynamic;
        if (renderer.pipeline_cache.make_pipelines(1, &info, NULL, &vk.mesh_decal_pipeline) != VK_SUCCESS)
            vk.mesh_decal_pipeline = VK_NULL_HANDLE;
        /* [rexglue-native stlo 2026-11-17] NGL_VK_BLEND_DECAL_DEPTH: as NGL_VK_BLEND_DECAL, writing depth */
        depth.depthWriteEnable = VK_TRUE;
        if (renderer.pipeline_cache.make_pipelines(1, &info, NULL, &vk.mesh_decal_depth_pipeline) !=
            VK_SUCCESS)
            vk.mesh_decal_depth_pipeline = VK_NULL_HANDLE;
        depth.depthWriteEnable = VK_FALSE;  /* [rexglue-native stlo 2026-11-17] as before, for what follows */
        /* [rexglue-native stlo 2026-11-16] NGL_VK_BLEND_DECAL_ALPHA: blended as the plain blended pipeline, the rest as above */
        blend_attachment.blendEnable = VK_TRUE;
        blend_attachment.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
        blend_attachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        blend_attachment.colorBlendOp = VK_BLEND_OP_ADD;
        blend_attachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        blend_attachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        blend_attachment.alphaBlendOp = VK_BLEND_OP_ADD;
        if (renderer.pipeline_cache.make_pipelines(1, &info, NULL, &vk.mesh_decal_alpha_pipeline) !=
            VK_SUCCESS)
            vk.mesh_decal_alpha_pipeline = VK_NULL_HANDLE;
        /* [rexglue-native thread2 helper impactmark] 2026-12-07: NGL_VK_BLEND_MARK: blended by alpha, red,
         * green and blue only, no depth written, both faces, as that one, but with no depth bias (the game's
         * DEPTHBIAS and SLOPESCALEDEPTHBIAS are -0.0 at the marks: no offset) and the plain dynamic states */
        raster.depthBiasEnable = VK_FALSE;
        raster.depthBiasConstantFactor = 0.0f;
        raster.depthBiasSlopeFactor = 0.0f;
        info.pDynamicState = &dynamic;
        if (renderer.pipeline_cache.make_pipelines(1, &info, NULL, &vk.mesh_mark_pipeline) != VK_SUCCESS)
            vk.mesh_mark_pipeline = VK_NULL_HANDLE;
        /* [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 5: NGL_VK_BLEND_PRODUCT: behind x color, the
         * game's ZERO / SRC_COLOR / ADD (cdWheelMark 0x820D4F70: 0x822E6E98 0, 0x822E6F28 4, 0x822E7238 0); Direct3D
         * applies the same factors to the alpha (SRC_COLOR's alpha part is the source alpha). Every channel written
         * (the Render leaves COLORWRITEENABLE as it is; its alpha is 1, so behind's alpha stays the same either
         * way), no depth written and no depth bias, as the mark's; not made: such draws are not drawn */
        {
            VkPipelineColorBlendAttachmentState kept_mark = blend_attachment;

            blend_attachment.blendEnable = VK_TRUE;
            blend_attachment.srcColorBlendFactor = VK_BLEND_FACTOR_ZERO;
            blend_attachment.dstColorBlendFactor = VK_BLEND_FACTOR_SRC_COLOR;
            blend_attachment.colorBlendOp = VK_BLEND_OP_ADD;
            blend_attachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
            blend_attachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
            blend_attachment.alphaBlendOp = VK_BLEND_OP_ADD;
            blend_attachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                                              VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
            if (renderer.pipeline_cache.make_pipelines(1, &info, NULL, &vk.mesh_product_pipeline) != VK_SUCCESS)
                vk.mesh_product_pipeline = VK_NULL_HANDLE;
            blend_attachment = kept_mark;
        }
        info.pDynamicState = &dynamic;    /* [rexglue-native stlo 2026-11-17] as before, for what follows */
        raster.depthBiasEnable = VK_FALSE;  /* as before, for what follows */
        raster.depthBiasConstantFactor = 0.0f;
        blend_attachment = kept_decal;
    }
    /* [rexglue-native-fx] 2026-11-11 fx1: the heat haze's mask (NGL_VK_BLEND_HEAT_MASK): what is there x (1 - alpha),
     * every channel; without it no heat haze */
    if (result == VK_SUCCESS) {         /* [rexglue-native-fx] */
        VkPipelineColorBlendAttachmentState kept = blend_attachment;                /* [rexglue-native-fx] */

        blend_attachment.srcColorBlendFactor = VK_BLEND_FACTOR_ZERO;               /* [rexglue-native-fx] */
        blend_attachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA; /* [rexglue-native-fx] */
        blend_attachment.colorBlendOp = VK_BLEND_OP_ADD;                            /* [rexglue-native-fx] */
        blend_attachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;               /* [rexglue-native-fx] */
        blend_attachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA; /* [rexglue-native-fx] */
        blend_attachment.alphaBlendOp = VK_BLEND_OP_ADD;                            /* [rexglue-native-fx] */
        if (renderer.pipeline_cache.make_pipelines(1, &info, NULL, &vk.mesh_heat_pipeline) !=
            VK_SUCCESS)                                                             /* [rexglue-native-fx] */
            vk.mesh_heat_pipeline = VK_NULL_HANDLE;                                 /* [rexglue-native-fx] */
        /* [clock-effects-audit] 2026-12-22: and the draws that add to that mask (NGL_VK_BLEND_HEAT_MASK_ADD): the
         * mask grows by alpha x alpha, so what is there, 1 - the mask, loses as much. The alpha channel alone: the
         * others would lose the draw's color instead, and the warp reads the alpha (heat_warp.frag) */
        blend_attachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
        blend_attachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        blend_attachment.alphaBlendOp = VK_BLEND_OP_REVERSE_SUBTRACT;
        blend_attachment.colorWriteMask = VK_COLOR_COMPONENT_A_BIT;
        if (renderer.pipeline_cache.make_pipelines(1, &info, NULL, &vk.mesh_heat_add_pipeline) !=
            VK_SUCCESS)
            vk.mesh_heat_add_pipeline = VK_NULL_HANDLE;
        blend_attachment = kept;    /* as the subtracting pipeline left it, for what follows [rexglue-native-fx] */
    }
    if (result == VK_SUCCESS) {         /* the sun's and the lamps' shadow casters: depth only, into a shadow map */
        VkShaderModule shadow_shader = VK_NULL_HANDLE;
        /* the two are pulled away from their light by different amounts, set as they are drawn */
        const VkDynamicState caster_states[3] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR,
                                                  VK_DYNAMIC_STATE_DEPTH_BIAS };
        VkPipelineDynamicStateCreateInfo caster_dynamic = dynamic;

        caster_dynamic.dynamicStateCount = 3;
        caster_dynamic.pDynamicStates = caster_states;

        if (renderer.gpu.make_shader(shadow_frag_spirv, sizeof shadow_frag_spirv, &shadow_shader)) {
            result = VK_ERROR_INITIALIZATION_FAILED;
        } else {
            stages[1].module = shadow_shader;
            /* [rexglue-native thread2] 2026-11-24 rz: the shadow map is the light's own space, standard Z whatever
             * the scene's convention (cleared to 1, sampled with LESS_OR_EQUAL, biased away from the sun): its
             * test and shaders as before, not the scene's */
            stages[0].pSpecializationInfo = NULL;
            stages[1].pSpecializationInfo = NULL;
            depth.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
            blend.attachmentCount = 0;
            blend.pAttachments = NULL;
            depth.depthWriteEnable = VK_TRUE;
            raster.depthBiasEnable = VK_TRUE;
            info.pDynamicState = &caster_dynamic;
            info.renderPass = vk.shadow_pass;
            result = renderer.pipeline_cache.make_pipelines(1, &info, NULL, &vk.mesh_shadow_pipeline);
            vkDestroyShaderModule(renderer.gpu.device(), shadow_shader, NULL);
        }
    }
    vkDestroyShaderModule(renderer.gpu.device(), vertex_shader, NULL);
    vkDestroyShaderModule(renderer.gpu.device(), fragment_shader, NULL);
    vkDestroyShaderModule(renderer.gpu.device(), vk.msaa_mesh_fragment, NULL);   /* [acct2-bro] rn113b */
    vk.msaa_mesh_fragment = VK_NULL_HANDLE;
    if (result != VK_SUCCESS) {
        fprintf(stderr, "[ngl_vk] vkCreateGraphicsPipelines (meshes) failed (%d)\n", (int)result);
        return -1;
    }
    if (pipelines_only)     /* [rexglue-native thread2] 2026-11-24 rz: the draws and buffers kept */
        return 0;
    vk.draws = (struct ngl_vk_mesh_draw *)calloc(MESH_DRAWS_FIRST, sizeof *vk.draws);
    vk.draw_capacity = vk.draws ? MESH_DRAWS_FIRST : 0;    /* drawcut: grows in ngl_vk_set_meshes */
    if (!vk.draws)
        return -1;
    return renderer.geometry.make();
}

static int make_mesh_pipeline(void)
{
    return make_mesh_pipeline_parts(0);
}
