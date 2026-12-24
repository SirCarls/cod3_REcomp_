/* Part of ngl_vk.cpp (included there, in order; lines 4585-5028 of the one-file version): grass: pipelines, patches and drawing. */

/* The grass (Call of Duty 3's GrassRenderNode): the game's own vertex and pixel shaders translated (shaders/grass.vert,
 * grass.frag), one indexed strip of blades (16-bit indices, 0xFFFF between blades) drawn once per patch. Sets 0 and 1
 * the patch's color and cell textures (read by the vertex shader), 2 the blade texture, 3 the constants; the patch's
 * two vectors are pushed. Made when ngl_vk_init runs; when it can't be, the grass is left out (and said so). */
/* [rexglue-native thread2] 2026-11-24 split: one grass view's constants block, as ngl_vk_set_grass writes it: c0..c95,
 * then the flags (x: bend) */
#define GRASS_CONSTANT_BYTES ((VkDeviceSize)((NGL_VK_GRASS_CONSTANTS + 1) * 4 * sizeof(float)))

/* [rexglue-native thread2] 2026-11-24 split: the extra views' sets and constants (ngl_vk_add_grass): one host buffer of
 * NGL_VK_GRASS_VIEWS - 1 blocks, each at a multiple of the GPU's uniform offset alignment, a set each from the grass
 * pool. View 0's set and buffer are made as before and not touched. When these can't be made, ngl_vk_add_grass does
 * nothing (split screen's views past the first get no grass) and the grass is otherwise as before. */
static void make_grass_views(void)
{
    VkDescriptorSetLayout layouts[NGL_VK_GRASS_VIEWS - 1];
    VkDescriptorSetAllocateInfo set_info = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
    VkPhysicalDeviceProperties properties;
    VkDeviceSize alignment;

    vkGetPhysicalDeviceProperties(renderer.gpu.physical_device(), &properties);
    alignment = properties.limits.minUniformBufferOffsetAlignment ? properties.limits.minUniformBufferOffsetAlignment
                                                                  : 1u;
    vk.grass_extra_stride = (GRASS_CONSTANT_BYTES + alignment - 1u) / alignment * alignment;
    for (uint32_t view = 0; view < NGL_VK_GRASS_VIEWS - 1; view++)
        layouts[view] = vk.grass_set_layout;
    set_info.descriptorPool = vk.grass_pool;
    set_info.descriptorSetCount = NGL_VK_GRASS_VIEWS - 1;
    set_info.pSetLayouts = layouts;
    if (vkAllocateDescriptorSets(renderer.gpu.device(), &set_info, vk.grass_extra_sets) != VK_SUCCESS ||
        renderer.gpu.make_host_buffer(vk.grass_extra_stride * (NGL_VK_GRASS_VIEWS - 1),
                                      VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, &vk.grass_extra_constants,
                                      &vk.grass_extra_constant_memory, &vk.grass_extra_constant_data)) {
        fprintf(stderr, "[ngl_vk] no grass for split screen's other views\n");
        vk.grass_extra_constant_data = NULL;
        return;
    }
    memset(vk.grass_extra_constant_data, 0, (size_t)(vk.grass_extra_stride * (NGL_VK_GRASS_VIEWS - 1)));
    for (uint32_t view = 0; view < NGL_VK_GRASS_VIEWS - 1; view++) {
        VkDescriptorBufferInfo buffer_info = { VK_NULL_HANDLE, 0, GRASS_CONSTANT_BYTES };
        VkWriteDescriptorSet write = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };

        buffer_info.buffer = vk.grass_extra_constants;
        buffer_info.offset = vk.grass_extra_stride * view;
        write.dstSet = vk.grass_extra_sets[view];
        write.dstBinding = 0;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        write.pBufferInfo = &buffer_info;
        vkUpdateDescriptorSets(renderer.gpu.device(), 1, &write, 0, NULL);
    }
}

/* [rexglue-native thread2] 2026-11-24 rz: pipeline_only 1: only the pipeline, into the layout made already
 * (apply_reversed_depth makes it again for the other depth convention); 0: all of it, as before */
static int make_grass_pipeline_parts(int pipeline_only)
{
    VkPushConstantRange place = { VK_SHADER_STAGE_VERTEX_BIT, 0, 8 * sizeof(float) };
    VkDescriptorSetLayoutBinding binding = { 0 };
    VkDescriptorSetLayoutCreateInfo set_layout_info = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
    /* [rexglue-native thread2] 2026-11-24 split: room for the extra views' sets too (ngl_vk_add_grass) */
    VkDescriptorPoolSize pool_size = { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, NGL_VK_GRASS_VIEWS };
    VkDescriptorPoolCreateInfo pool_info = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
    VkDescriptorSetAllocateInfo set_info = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
    VkDescriptorBufferInfo buffer_info = { VK_NULL_HANDLE, 0, VK_WHOLE_SIZE };
    VkWriteDescriptorSet write = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
    VkDescriptorSetLayout set_layouts[4];
    VkPipelineLayoutCreateInfo layout_info = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
    VkShaderModule vertex_shader = VK_NULL_HANDLE, fragment_shader = VK_NULL_HANDLE;
    VkPipelineShaderStageCreateInfo stages[2] = {
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO },
    };
    VkVertexInputBindingDescription vertex_binding = { 0, NGL_VK_GRASS_VERTEX_BYTES, VK_VERTEX_INPUT_RATE_VERTEX };
    VkVertexInputAttributeDescription attributes[3] = {
        { 0, 0, VK_FORMAT_R16G16_SNORM, 0 },        /* the root */
        { 1, 0, VK_FORMAT_R8G8B8A8_SNORM, 4 },      /* the shape */
        { 2, 0, VK_FORMAT_R8G8B8A8_SNORM, 8 },      /* the variety */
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
    VkDynamicState dynamic_states[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    VkPipelineDynamicStateCreateInfo dynamic = { VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO };
    VkGraphicsPipelineCreateInfo info = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };
    VkResult result;

    if (!pipeline_only) {   /* [rexglue-native thread2] 2026-11-24 rz: (the sets, constants and layout kept) */
        binding.binding = 0;
        binding.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        binding.descriptorCount = 1;
        binding.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
        set_layout_info.bindingCount = 1;
        set_layout_info.pBindings = &binding;
        CHECK(vkCreateDescriptorSetLayout(renderer.gpu.device(), &set_layout_info, NULL, &vk.grass_set_layout));
        pool_info.maxSets = NGL_VK_GRASS_VIEWS;
        pool_info.poolSizeCount = 1;
        pool_info.pPoolSizes = &pool_size;
        CHECK(vkCreateDescriptorPool(renderer.gpu.device(), &pool_info, NULL, &vk.grass_pool));
        set_info.descriptorPool = vk.grass_pool;
        set_info.descriptorSetCount = 1;
        set_info.pSetLayouts = &vk.grass_set_layout;
        CHECK(vkAllocateDescriptorSets(renderer.gpu.device(), &set_info, &vk.grass_set));
        if (renderer.gpu.make_host_buffer((NGL_VK_GRASS_CONSTANTS + 1) * 4 * sizeof(float),
                                          VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, &vk.grass_constants,
                                          &vk.grass_constant_memory, &vk.grass_constant_data))
            return -1;
        memset(vk.grass_constant_data, 0, (NGL_VK_GRASS_CONSTANTS + 1) * 4 * sizeof(float));
        buffer_info.buffer = vk.grass_constants;
        write.dstSet = vk.grass_set;
        write.dstBinding = 0;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        write.pBufferInfo = &buffer_info;
        vkUpdateDescriptorSets(renderer.gpu.device(), 1, &write, 0, NULL);
        /* [rexglue-native thread2] 2026-11-24 split: the extra views' (without them: view 0 only) */
        make_grass_views();

        set_layouts[0] = set_layouts[1] = set_layouts[2] = renderer.picture_set_layout.handle();
        set_layouts[3] = vk.grass_set_layout;
        layout_info.setLayoutCount = 4;
        layout_info.pSetLayouts = set_layouts;
        layout_info.pushConstantRangeCount = 1;
        layout_info.pPushConstantRanges = &place;
        CHECK(vkCreatePipelineLayout(renderer.gpu.device(), &layout_info, NULL, &vk.grass_layout));
    }

    if ((loose_positions_built
             ? renderer.gpu.make_shader(grass_loose_vert_spirv, sizeof grass_loose_vert_spirv, &vertex_shader)
             : renderer.gpu.make_shader(grass_vert_spirv, sizeof grass_vert_spirv, &vertex_shader)) ||
        renderer.gpu.make_shader(grass_frag_spirv, sizeof grass_frag_spirv, &fragment_shader))
        return -1;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vertex_shader;
    stages[0].pName = "main";
    /* [rexglue-native thread2] 2026-12-01 tr8 proof: NULL (the default, the Xenos multiply) unless plain is asked */
    stages[0].pSpecializationInfo = grass_plain_built ? &grass_plain_special : NULL;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fragment_shader;
    stages[1].pName = "main";
    vertex_input.vertexBindingDescriptionCount = 1;
    vertex_input.pVertexBindingDescriptions = &vertex_binding;
    vertex_input.vertexAttributeDescriptionCount = 3;
    vertex_input.pVertexAttributeDescriptions = attributes;
    assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
    assembly.primitiveRestartEnable = VK_TRUE;      /* 0xFFFF between blades */
    viewport.viewportCount = 1;
    viewport.scissorCount = 1;
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.cullMode = VK_CULL_MODE_NONE;            /* a blade is seen from both sides */
    raster.frontFace = VK_FRONT_FACE_CLOCKWISE;
    raster.lineWidth = 1.0f;
    multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    blend_attachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                                      VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    blend.attachmentCount = 1;
    blend.pAttachments = &blend_attachment;
    depth.depthTestEnable = VK_TRUE;
    depth.depthWriteEnable = VK_TRUE;
    depth.depthCompareOp = renderer.depth_direction.nearer_or_level();     /* (rz: the meshes' test) */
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
    info.layout = vk.grass_layout;
    info.renderPass = vk.render_pass;
    info.subpass = 0;
    result = renderer.pipeline_cache.make_pipelines(1, &info, NULL, &vk.grass_pipeline);
    if (result == VK_SUCCESS)
        renderer.grass_twin.make(info, { vk.msaa_opaque_pass, vk.msaa_samples }, grass_plain_built != 0);
    vkDestroyShaderModule(renderer.gpu.device(), vertex_shader, NULL);
    vkDestroyShaderModule(renderer.gpu.device(), fragment_shader, NULL);
    if (result != VK_SUCCESS) {
        fprintf(stderr, "[ngl_vk] vkCreateGraphicsPipelines (grass) failed (%d)\n", (int)result);
        vk.grass_pipeline = VK_NULL_HANDLE;
        return -1;
    }
    return 0;
}

static int make_grass_pipeline(void)
{
    return make_grass_pipeline_parts(0);
}

int ngl_vk_grass_mesh(const void *vertices, uint32_t vertex_count, const uint16_t *indices, uint32_t index_count)
{
    void *vertex_data = NULL, *index_data = NULL;

    if (!vk.grass_pipeline || !vertices || !indices || !vertex_count || !index_count || vk.grass_index_count)
        return -1;
    if (renderer.gpu.make_host_buffer((VkDeviceSize)vertex_count * NGL_VK_GRASS_VERTEX_BYTES,
                                      VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, &vk.grass_vertices, &vk.grass_vertex_memory,
                                      &vertex_data) ||
        renderer.gpu.make_host_buffer((VkDeviceSize)index_count * sizeof(uint16_t), VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
                                      &vk.grass_indices, &vk.grass_index_memory, &index_data))
        return -1;
    memcpy(vertex_data, vertices, (size_t)vertex_count * NGL_VK_GRASS_VERTEX_BYTES);
    memcpy(index_data, indices, (size_t)index_count * sizeof(uint16_t));
    vk.grass_index_count = index_count;
    renderer.grass_twin.make_list(indices, index_count);
    return 0;
}

void ngl_vk_set_grass(const float *constants, uint32_t bend, uint32_t blade_texture,
                      const struct ngl_vk_grass_patch *patches, uint32_t count)
{
    uint32_t *flags;

    vk.grass_extra_count = 0;   /* [rexglue-native thread2] 2026-11-24 split: views added after this call only */
    if (!vk.grass_constant_data || !constants)
        return;
    renderer.last_frame.finish();
    if (count > GRASS_PATCHES_MOST)
        count = GRASS_PATCHES_MOST;
    memcpy(vk.grass_constant_data, constants, NGL_VK_GRASS_CONSTANTS * 4 * sizeof(float));
    flags = (uint32_t *)((float *)vk.grass_constant_data + NGL_VK_GRASS_CONSTANTS * 4);
    flags[0] = bend ? 1u : 0u;
    vk.grass_blade = blade_texture;
    if (count)
        memcpy(vk.grass_patches, patches, (size_t)count * sizeof *patches);
    vk.grass_patch_count = count;
}

#if defined(NGL_VK_GRASS_SIZED)
/* [rexglue-native thread2] 2026-12-01 tr8: the grass patch arrays of the views in use, `patches` long each: view 0
 * and views - 1 extra views (at most NGL_VK_GRASS_VIEWS); the others have none, and ngl_vk_add_grass ignores them.
 * Called on the thread that calls ngl_vk_set_grass, at a level load or when the views in use change (a player joins
 * or leaves): it waits for the last frame, drops this frame's grass and frees the old arrays first. patches or views
 * 0 frees them all (no grass is drawn). Returns 1, or 0 when the memory isn't there (then none is kept: no grass);
 * the caller logs that. */
static void grass_arrays_free(void)
{
    uint32_t view;

    free(vk.grass_patches);
    vk.grass_patches = NULL;
    for (view = 0; view < NGL_VK_GRASS_VIEWS - 1; view++) {
        free(vk.grass_extra[view].patches);
        vk.grass_extra[view].patches = NULL;
        vk.grass_extra[view].patch_count = 0;
    }
    vk.grass_capacity = 0;
    vk.grass_views = 0;
}

int ngl_vk_set_grass_capacity(uint32_t patches, uint32_t views)
{
    uint32_t view;

    if (views > NGL_VK_GRASS_VIEWS)
        views = NGL_VK_GRASS_VIEWS;
    if (!patches || !views)
        patches = views = 0;
    if (patches == vk.grass_capacity && views == vk.grass_views)
        return 1;
    renderer.last_frame.finish();
    vk.grass_patch_count = 0;
    vk.grass_extra_count = 0;
    grass_arrays_free();
    if (!patches)
        return 1;
    vk.grass_patches = (struct ngl_vk_grass_patch *)calloc(patches, sizeof *vk.grass_patches);
    if (!vk.grass_patches)
        goto failed;
    for (view = 0; view + 1 < views; view++) {
        vk.grass_extra[view].patches = (struct ngl_vk_grass_patch *)calloc(patches, sizeof *vk.grass_patches);
        if (!vk.grass_extra[view].patches)
            goto failed;
    }
    vk.grass_capacity = patches;
    vk.grass_views = views;
    return 1;
failed:
    fprintf(stderr, "[ngl_vk] grass: no memory for %u patches in %u views; no grass is drawn\n", patches, views);
    grass_arrays_free();
    return 0;
}
#endif

/* [rexglue-native thread2] 2026-11-24 split: as ngl_vk_set_grass, into the next extra view's block and numbers */
void ngl_vk_add_grass(const float *constants, uint32_t bend, uint32_t blade_texture,
                      const struct ngl_vk_grass_patch *patches, uint32_t count, int32_t scissor_x, int32_t scissor_y,
                      uint32_t scissor_width, uint32_t scissor_height)
{
    struct grass_view *view;
    float *block;
    uint32_t *flags;

    if (!vk.grass_extra_constant_data || !constants || vk.grass_extra_count >= NGL_VK_GRASS_VIEWS - 1)
        return;
    renderer.last_frame.finish();     /* the last frame's reads of the block are done */
    if (count > GRASS_PATCHES_MOST)
        count = GRASS_PATCHES_MOST;
    view = &vk.grass_extra[vk.grass_extra_count];
#if defined(NGL_VK_GRASS_SIZED)
    if (!view->patches)
        return;     /* [rexglue-native thread2] 2026-12-01 tr8: a view not in use has no array */
#endif
    block = (float *)((char *)vk.grass_extra_constant_data + vk.grass_extra_stride * vk.grass_extra_count);
    memcpy(block, constants, NGL_VK_GRASS_CONSTANTS * 4 * sizeof(float));
    flags = (uint32_t *)(block + NGL_VK_GRASS_CONSTANTS * 4);
    flags[0] = bend ? 1u : 0u;
    view->blade = blade_texture;
    if (count && patches)
        memcpy(view->patches, patches, (size_t)count * sizeof *patches);
    view->patch_count = patches ? count : 0u;
    view->scissor_x = scissor_x;
    view->scissor_y = scissor_y;
    view->scissor_width = scissor_width;
    view->scissor_height = scissor_height;
    vk.grass_extra_count++;
}

void ngl_vk_set_grass_scissor(int32_t x, int32_t y, uint32_t width, uint32_t height)
{
    vk.grass_scissor_x = x;
    vk.grass_scissor_y = y;
    vk.grass_scissor_width = width;
    vk.grass_scissor_height = height;
}

/* [rexglue-native] 2026-11-09: a scissor (split screen) within the target; the whole target when it has no size */
static VkRect2D scissor_within(int32_t x, int32_t y, uint32_t width, uint32_t height)
{
    VkRect2D area = { { 0, 0 }, { vk.width, vk.height } };
    int64_t x0, y0, x1, y1;

    if (!width || !height)
        return area;
    x0 = x < 0 ? 0 : x;
    y0 = y < 0 ? 0 : y;
    x1 = (int64_t)x + width;
    y1 = (int64_t)y + height;
    if (x1 > (int64_t)vk.width)
        x1 = vk.width;
    if (y1 > (int64_t)vk.height)
        y1 = vk.height;
    if (x1 <= x0 || y1 <= y0)       /* nothing of it on the target: a scissor of no size */
        x1 = x0, y1 = y0;
    area.offset.x = (int32_t)x0;
    area.offset.y = (int32_t)y0;
    area.extent.width = (uint32_t)(x1 - x0);
    area.extent.height = (uint32_t)(y1 - y0);
    return area;
}

/* [thread2] tr7 F1: whether grass drawn now goes into the multisampled half with its twin (../probes/grass_twin.h): inside
 * that half (the MSAA twins in their places), with a twin that fits it. Never without the probe. */
static bool grass_twin_draws(void)
{
    return vk.msaa_swapped && renderer.grass_twin.can_draw_in({ vk.msaa_opaque_pass, vk.msaa_samples });
}

/* [rexglue-native thread2] 2026-11-24 split: one view's grass (what draw_grass drew, its commands in the same order):
 * its set 3 (its constants), its blade texture, its patches, kept to its part (the whole target given back after);
 * returns 1 when it bound the grass's buffers. */
static int draw_grass_view(VkDescriptorSet constants, uint32_t blade_texture, const struct ngl_vk_grass_patch *patches,
                           uint32_t count, VkRect2D part)
{
    VkDeviceSize no_offset = 0;
    VkDescriptorSet blade;
    VkRect2D whole = { { 0, 0 }, { vk.width, vk.height } };
    int kept = memcmp(&part, &whole, sizeof whole) != 0;
    /* [thread2] tr7 F1: with the twin, its list and its draw limit; else the one-sample pipeline and the strips */
    GrassTwin &twin = renderer.grass_twin;
    const bool with_twin = grass_twin_draws();
    const bool as_list = with_twin && twin.list() != VK_NULL_HANDLE;

    if (!vk.grass_pipeline || !vk.grass_index_count || !count)
        return 0;
    if (with_twin)
        count = twin.patches_to_draw(count);
    if (kept)
        vkCmdSetScissor(renderer.commands.buffer(), 0, 1, &part);
    blade = renderer.textures.has(blade_texture) ? renderer.textures.set(blade_texture) : untextured_set();
    vkCmdBindPipeline(renderer.commands.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS,
                      with_twin ? twin.pipeline() : vk.grass_pipeline);
    vkCmdBindVertexBuffers(renderer.commands.buffer(), 0, 1, &vk.grass_vertices, &no_offset);
    vkCmdBindIndexBuffer(renderer.commands.buffer(), as_list ? twin.list() : vk.grass_indices, 0,
                         VK_INDEX_TYPE_UINT16);
    vkCmdBindDescriptorSets(renderer.commands.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, vk.grass_layout, 2, 1, &blade,
                            0, NULL);
    vkCmdBindDescriptorSets(renderer.commands.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, vk.grass_layout, 3, 1,
                            &constants, 0, NULL);
    for (uint32_t i = 0; i < count; i++) {
        const struct ngl_vk_grass_patch *p = &patches[i];
        VkDescriptorSet sets[2];

        if (!renderer.textures.has(p->color_texture) || !renderer.textures.has(p->cell_texture))
            continue;
        sets[0] = renderer.textures.set(p->color_texture);
        sets[1] = renderer.textures.set(p->cell_texture);
        vkCmdBindDescriptorSets(renderer.commands.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, vk.grass_layout, 0, 2,
                                sets, 0, NULL);
        vkCmdPushConstants(renderer.commands.buffer(), vk.grass_layout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof p->place,
                           p->place);
        {
            uint32_t strip = p->index_count && p->index_count < vk.grass_index_count ? p->index_count
                                                                                    : vk.grass_index_count;

            if (as_list)
                strip = twin.list_index_count(strip);
            if (with_twin)
                twin.mark_patch(renderer.commands.buffer(), i);
            vkCmdDrawIndexed(renderer.commands.buffer(), strip, 1, 0, 0, 0);
        }
    }
    if (with_twin)
        twin.mark_view_done(renderer.commands.buffer());
    if (kept)
        vkCmdSetScissor(renderer.commands.buffer(), 0, 1, &whole);
    return 1;
}

/* This frame's grass patches, after the opaque meshes; returns 1 when it bound its own buffers. The callers have the
 * whole target as the scissor, and get it back. */
/* [rexglue-native thread2] 2026-11-24 split: view 0 (ngl_vk_set_grass) first, exactly as before, then each view added
 * by ngl_vk_add_grass with its own set, patches and part. With none added, the commands are view 0's alone, the same
 * as before: draw_grass_view is the old body with view 0's set, blade, patches and part passed in. */
static int draw_grass(void)
{
    uint32_t count = vk.grass_patch_count;
    /* [rexglue-native] 2026-11-09: split screen: kept to its player's part (ngl_vk_set_grass_scissor), once */
    VkRect2D part = scissor_within(vk.grass_scissor_x, vk.grass_scissor_y, vk.grass_scissor_width,
                                   vk.grass_scissor_height);
    uint32_t extra = vk.grass_extra_count;
    int drew;

    vk.grass_patch_count = 0;   /* a frame's patches are drawn once */
    vk.grass_scissor_width = vk.grass_scissor_height = 0;
    vk.grass_extra_count = 0;   /* and the views added */
    renderer.grass_twin.begin_view(0);
    drew = draw_grass_view(vk.grass_set, vk.grass_blade, vk.grass_patches, count, part);
    for (uint32_t view = 0; view < extra; view++) {
        const struct grass_view *v = &vk.grass_extra[view];

        renderer.grass_twin.begin_view(view + 1u);
        drew |= draw_grass_view(vk.grass_extra_sets[view], v->blade, v->patches, v->patch_count,
                                scissor_within(v->scissor_x, v->scissor_y, v->scissor_width, v->scissor_height));
    }
    return drew;
}
