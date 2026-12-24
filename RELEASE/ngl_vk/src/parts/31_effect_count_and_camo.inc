/* Part of ngl_vk.cpp (included there, in order; lines 8783-9053 of the one-file version): the empty cube map, the effect pixel count and the camos' pipelines. */

/* [rexglue-native] 2026-11-09 rn34: the empty cube (set 6 for every mesh draw without a cube of its own): 1 x 1, black,
 * cleared once and left ready to sample, with its own set of the textures' one-sampler layout */
static int make_empty_cube(void)
{
    const VkClearColorValue black = { { 0.0f, 0.0f, 0.0f, 1.0f } };

    if (!renderer.empty_cube.make(SolidPicture::Shape::cube, black, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT)) {
        fprintf(stderr, "[ngl_vk] the empty cube couldn't be made\n");
        return -1;
    }
    CHECK(renderer.picture_sets.allocate(&vk.empty_cube_set));
    renderer.picture_sets.point(vk.empty_cube_set, renderer.samplers.plain(), renderer.empty_cube.view());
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
 * LastFrame has waited for that frame. Nothing is made unless the count is asked for. */
static void effect_count_free(void)
{
    if (renderer.gpu.device() && vk.effect_queries)
        vkDestroyQueryPool(renderer.gpu.device(), vk.effect_queries, NULL);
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
    if (vkCreateQueryPool(renderer.gpu.device(), &info, NULL, &vk.effect_queries) != VK_SUCCESS) {
        vk.effect_queries = VK_NULL_HANDLE;
        fprintf(stderr, "[ngl_vk] rn114: no query pool: the effect layer's samples aren't counted\n");
        return;
    }
    fprintf(stderr, "[ngl_vk] rn114: the effect layer's samples are counted (%s)\n",
            renderer.gpu.features().exact_counts ? "exact"
                                                 : "not exact: the device has no precise occlusion queries on");
}

/* At a draw, with the last frame finished: its count, when it counted (none counted: no effect drawn, 0) */
static void effect_count_read(void)
{
    uint64_t samples = 0;

    if (!vk.effect_queries)
        return;
    if (vk.effect_query_last >= 0 &&
        vkGetQueryPoolResults(renderer.gpu.device(), vk.effect_queries, (uint32_t)vk.effect_query_last, 1,
                              sizeof samples, &samples, sizeof samples, VK_QUERY_RESULT_64_BIT) != VK_SUCCESS)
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
    vkCmdResetQueryPool(renderer.commands.buffer(), vk.effect_queries, (uint32_t)vk.effect_query_frame, 1);
}

/* Around the layer's draws: the count, and the layer's pixels over the game's screen (view, at the layer's half size) */
static void effect_count_begin(const VkViewport *view)
{
    if (!vk.effect_queries || vk.effect_query_frame < 0)
        return;
    vk.effect_screen_frame = (uint64_t)(view->width * 0.5f + 0.5f) * (uint64_t)(view->height * 0.5f + 0.5f);
    vkCmdBeginQuery(renderer.commands.buffer(), vk.effect_queries, (uint32_t)vk.effect_query_frame,
                    renderer.gpu.features().exact_counts ? VK_QUERY_CONTROL_PRECISE_BIT : 0);
}

static void effect_count_end(void)
{
    if (!vk.effect_queries || vk.effect_query_frame < 0)
        return;
    vkCmdEndQuery(renderer.commands.buffer(), vk.effect_queries, (uint32_t)vk.effect_query_frame);
    vk.effect_query_last = vk.effect_query_frame;
    vk.effect_screen_last = vk.effect_screen_frame;
    vk.effect_query_frame = -1;
}

/* [camoconv-1221] 2026-12-22: the pipelines of the guns painted with a camo (../scene/camo_paint.h), from the opaque
 * mesh pipeline's state as it is kept for the twins (msaa_recipe): for the one-sample picture and, with MSAA, for the
 * multisampled first half. msaa_only 1: only the latter (ngl_vk_set_target_size, after MSAA stepped down to fewer
 * samples and a new multisampled pass). What can't be made is left out: guns drawn that way have no camo. */
static void make_camo_paint(int msaa_only)
{
    VkShaderModule vertex_shader = VK_NULL_HANDLE;
    VkPipelineShaderStageCreateInfo stages[2] = {
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO },
    };
    VkGraphicsPipelineCreateInfo info = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };
    CamoPaint::Pipelines before;

    static_assert(CamoPaint::FLOATS_AT == WIND_FLOATS_AT, "a camo's numbers take the wind's place in a draw's slot");
    if (!renderer.gpu.device() || !msaa_recipe.kept || make_mesh_vertex(&vertex_shader))
        return;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vertex_shader;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;     /* (its module is CamoPaint's own) */
    for (VkPipelineShaderStageCreateInfo &stage : stages) {
        stage.pName = "main";
        stage.pSpecializationInfo = renderer.depth_direction.shader_constants();
    }
    info.stageCount = 2;
    info.pStages = stages;
    info.pVertexInputState = &msaa_recipe.vertex_input;
    info.pInputAssemblyState = &msaa_recipe.assembly;
    info.pViewportState = &msaa_recipe.viewport;
    info.pRasterizationState = &msaa_recipe.raster;
    info.pMultisampleState = &msaa_recipe.multisample;
    info.pColorBlendState = &msaa_recipe.blend;
    info.pDepthStencilState = &msaa_recipe.depth;
    info.pDynamicState = &msaa_recipe.dynamic;
    if (!msaa_only) {
        before = renderer.camo_paint.exchange_one_sample(
            renderer.camo_paint.make_pipelines(info, { vk.render_pass, 1u }));
        renderer.camo_paint.destroy(&before);
    }
    if (vk.msaa_samples >= 2u && vk.msaa_opaque_pass) {
        before = renderer.camo_paint.exchange_multisampled(
            renderer.camo_paint.make_pipelines(info, { vk.msaa_opaque_pass, vk.msaa_samples }));
        renderer.camo_paint.destroy(&before);
    }
    vkDestroyShaderModule(renderer.gpu.device(), vertex_shader, NULL);
}

uint32_t ngl_vk_camo_count(void)    /* [acct2-bro] 2026-11-22 Camo lane (ngl_vk.h) */
{
    return renderer.camo_paint.painted_draws();
}
