/* Part of ngl_vk.cpp (included there, in order; lines 6096-6463 of the one-file version): the sun's shadow maps per view, the far fade and related settings. */

/* [rexglue-native thread2] 2026-11-24 split: why one screen draws bit for bit as before (ngl_vk_set_sun_shadow, the
 * draws' shadow_caster and sun_shadowed 0 or 1, or the port's 0xFFFFFFFF, which sun_map_of takes as 1):
 *  - the numbers: map 0's block is at offset 0 and holds what the one buffer held, computed by the same code in the
 *    same order (set_sun_map); shadow_on is 1 exactly when it was;
 *  - the objects: with never more than one map asked for, nothing grows (grow_sun_shadows): the image, its view, the
 *    framebuffer, shadow_set and the 128-byte uniform buffer are made by make_shadow as before the split work (only
 *    the pool has room for three more sets, which records nothing); binding 1 is SHADOW_UNIFORM_BYTES at offset 0,
 *    the buffer's whole size, as VK_WHOLE_SIZE was;
 *  - the commands: shadow_layers is 1, so draw_shadow records map 0's pass alone, as the one pass was (its first
 *    clearing pass included);
 *    draw_meshes binds a map's set only when a shadowed draw's differs from the one bound, and every shadowed draw's
 *    is shadow_set, already bound. Push constants are as before: PUSH_SHADOWED for exactly the draws it was set for.
 * The only change one screen can see: a draw marked 2, 3 or 4 (never sent so far) is no longer drawn or shadowed
 * through map 0. */
/* [rexglue-native thread2] 2026-12-08 drawdist part 2: mesh.frag's `model_far_quarters` and `middle` (floats 24-31,
 * inside SHADOW_UNIFORM_BYTES, 0 until ngl_vk_set_far_fade_models_quarters asks: then every pixel is as before) */
static void write_far_fade_quarters(float *block)
{
    for (int q = 0; q < NGL_VK_FAR_FADE_QUARTERS; q++)
        block[24 + q] = vk.far_fade_quarters[q];
    block[28] = vk.far_fade_middle[0];
    block[29] = vk.far_fade_middle[1];
    block[30] = 0.0f;
    block[31] = 0.0f;
}

/* [rexglue-native thread2] 2026-11-24 split: map `map`'s uniform block and light (the one map's code before, writing
 * into that map's block); 0 when the camera can't be inverted (the map is then not set) */
static int set_sun_map(uint32_t map, const float light_view_projection[16], const float camera_view_projection[16])
{
    float *block = (float *)((char *)vk.shadow_uniform_data + vk.shadow_uniform_stride * map);
    double inverse[16];

    if (!light_view_projection || !camera_view_projection || !inverted(camera_view_projection, inverse))
        return 0;
    /* row vectors: the light's clip position = the camera's clip position x inverse(camera) x light; the shader's
     * mat4 reads it row by row as its transpose, as it does the world-view-projection */
    for (int row = 0; row < 4; row++) {
        for (int column = 0; column < 4; column++) {
            double sum = 0.0;

            for (int k = 0; k < 4; k++)
                sum += inverse[row * 4 + k] * light_view_projection[k * 4 + column];
            block[row * 4 + column] = (float)sum;
        }
    }
    block[16] = SHADOW_BIAS;
    block[17] = 1.0f / (float)SHADOW_SIZE;
    block[18] = 0.0f;
    block[19] = 0.0f;
    /* [acct2-bro] 2026-11-28 proven1128: mesh.frag's `fades` (floats 20-23, inside SHADOW_UNIFORM_BYTES): the share
     * faded at the map's edge, the far plane's depth and 1 / the far fade's band (ngl_vk_set_sun_shadow_fade,
     * ngl_vk_set_far_fade); 0, 0, 0 until a port asks, as the block was */
    block[20] = vk.shadow_fade_share;
    block[21] = vk.far_fade_far;
    block[22] = vk.far_fade_per_unit;
    block[23] = vk.far_fade_models;  /* [rexglue-native thread2] 2026-12-08 drawdist (0 until a port asks) */
    write_far_fade_quarters(block);  /* [rexglue-native thread2] 2026-12-08 drawdist part 2 (floats 24-31) */
    memcpy(vk.shadow_light[map], light_view_projection, sizeof vk.shadow_light[map]);
    return 1;
}

/* [rexglue-native thread2] 2026-11-24 split: the other maps made, the first time a frame asks for more than one
 * (ngl_vk_set_sun_shadows): the one-layer map and its 128-byte uniform buffer (made at init as before the split work,
 * so one screen and the other games keep their memory and objects) are replaced by an image of NGL_VK_SUN_SHADOWS
 * layers (a 2D view and a framebuffer each) and a buffer of a block per map; map 0's set (shadow_set, the same handle,
 * so the passes that bind it are unchanged) and the effect layer's set (binding 0 layer 0's view, binding 1 map 0's
 * block) are pointed at them, and the other maps' sets allocated and written. Every layer is then marked not cleared,
 * so each gets its clearing pass before a set reads it. Grown once, it stays grown.
 * Between frames only, as ngl_vk_set_target_size: refused inside a frame (draw or the low layer's open frame: what is
 * freed here may be in its commands); the frame in flight and the last output are waited for first (one frame in
 * flight; nothing else of ngl_vk's reads the map). Everything new is made before anything old is freed, so a failure
 * leaves the one map as it was (said once, and not tried again). Returns 0 when the maps are all made. */
static int grow_sun_shadows(void)
{
    VkFramebufferCreateInfo framebuffer_info = { VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO };
    VkDescriptorSetAllocateInfo set_info = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
    VkDescriptorSetLayout layouts[NGL_VK_SUN_SHADOWS - 1];
    VkPhysicalDeviceProperties properties;
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE, uniform_memory = VK_NULL_HANDLE;
    VkImageView views[NGL_VK_SUN_SHADOWS];
    VkFramebuffer framebuffers[NGL_VK_SUN_SHADOWS] = { VK_NULL_HANDLE };
    VkBuffer uniform = VK_NULL_HANDLE;
    void *uniform_data = NULL;
    VkDeviceSize alignment, stride;
    uint32_t map;

    if (vk.shadow_layers >= NGL_VK_SUN_SHADOWS)
        return 0;
    if (vk.shadow_grow_failed || !renderer.gpu.device() || !vk.shadow_pass || !vk.shadow_uniform_data)
        return -1;
    if (renderer.commands.recording_frame() || renderer.commands.game_frame_open()) {
        fprintf(stderr, "[ngl_vk] warning: ngl_vk_set_sun_shadows asked for more than one map inside a frame: one map "
                "this frame (call it between frames)\n");
        return -1;
    }
    renderer.last_frame.finish();
    if (renderer.picture_output.wait_for_last() != VK_SUCCESS) {
        fprintf(stderr, "[ngl_vk] the last output didn't finish: one sun's shadow map this frame\n");
        return -1;
    }

    /* the new parts, all of them before anything old goes */
    vkGetPhysicalDeviceProperties(renderer.gpu.physical_device(), &properties);
    alignment = properties.limits.minUniformBufferOffsetAlignment ? properties.limits.minUniformBufferOffsetAlignment
                                                                  : 1u;
    stride = (SHADOW_UNIFORM_BYTES + alignment - 1u) / alignment * alignment;
    if (stride < 256u)      /* the most that alignment may be, so any GPU's is met */
        stride = 256u;
    if (make_layered_depth(SHADOW_SIZE, NGL_VK_SUN_SHADOWS,
                           VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, &image, &memory,
                           views))
        goto failed;
    framebuffer_info.renderPass = vk.shadow_pass;
    framebuffer_info.attachmentCount = 1;
    framebuffer_info.width = SHADOW_SIZE;
    framebuffer_info.height = SHADOW_SIZE;
    framebuffer_info.layers = 1;
    for (map = 0; map < NGL_VK_SUN_SHADOWS; map++) {
        framebuffer_info.pAttachments = &views[map];
        if (vkCreateFramebuffer(renderer.gpu.device(), &framebuffer_info, NULL, &framebuffers[map]) != VK_SUCCESS) {
            framebuffers[map] = VK_NULL_HANDLE;
            goto failed;
        }
    }
    if (renderer.gpu.make_host_buffer(stride * NGL_VK_SUN_SHADOWS, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, &uniform,
                                      &uniform_memory, &uniform_data)) {
        uniform_data = NULL;
        goto failed;
    }
    memset(uniform_data, 0, (size_t)(stride * NGL_VK_SUN_SHADOWS));
    memcpy(uniform_data, vk.shadow_uniform_data, (size_t)SHADOW_UNIFORM_BYTES);     /* map 0's block, kept */
    /* last: the other maps' sets (the pool has room for them; they can't be given back, so nothing may fail after) */
    for (map = 0; map < NGL_VK_SUN_SHADOWS - 1; map++)
        layouts[map] = vk.shadow_set_layout;
    set_info.descriptorPool = vk.shadow_pool;
    set_info.descriptorSetCount = NGL_VK_SUN_SHADOWS - 1;
    set_info.pSetLayouts = layouts;
    if (vkAllocateDescriptorSets(renderer.gpu.device(), &set_info, &vk.shadow_sets[1]) != VK_SUCCESS) {
        for (map = 1; map < NGL_VK_SUN_SHADOWS; map++)
            vk.shadow_sets[map] = VK_NULL_HANDLE;
        goto failed;
    }

    /* the old one map's parts freed, the new ones in their places */
    vkDestroyFramebuffer(renderer.gpu.device(), vk.shadow_framebuffers[0], NULL);
    vkDestroyImageView(renderer.gpu.device(), vk.shadow_views[0], NULL);
    vkDestroyImage(renderer.gpu.device(), vk.shadow_image, NULL);
    vkFreeMemory(renderer.gpu.device(), vk.shadow_memory, NULL);
    if (vk.shadow_uniform_memory)
        vkUnmapMemory(renderer.gpu.device(), vk.shadow_uniform_memory);
    vkDestroyBuffer(renderer.gpu.device(), vk.shadow_uniform, NULL);
    vkFreeMemory(renderer.gpu.device(), vk.shadow_uniform_memory, NULL);
    vk.shadow_image = image;
    vk.shadow_memory = memory;
    for (map = 0; map < NGL_VK_SUN_SHADOWS; map++) {
        vk.shadow_views[map] = views[map];
        vk.shadow_framebuffers[map] = framebuffers[map];
    }
    vk.shadow_view = vk.shadow_views[0];
    vk.shadow_uniform = uniform;
    vk.shadow_uniform_memory = uniform_memory;
    vk.shadow_uniform_data = (float *)uniform_data;
    vk.shadow_uniform_stride = stride;
    vk.shadow_layers = NGL_VK_SUN_SHADOWS;
    /* every set pointed at them: each map's bindings 0, 1 and 3, binding 2 (the soft depth) in the new sets too, and
     * the effect layer's set (made from map 0's: its binding 0 and 1 here, its 2 and 3 as they are) */
    for (map = 0; map < NGL_VK_SUN_SHADOWS; map++)
        write_shadow_set(map);
    soft_depth_point();
    if (vk.effect_shadow_set) {
        VkDescriptorImageInfo image_info = { VK_NULL_HANDLE, VK_NULL_HANDLE,
                                             VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
        VkDescriptorBufferInfo buffer_info = { VK_NULL_HANDLE, 0, SHADOW_UNIFORM_BYTES };
        VkWriteDescriptorSet writes[2] = {
            { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET },
            { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET },
        };

        image_info.sampler = vk.shadow_sampler;
        image_info.imageView = vk.shadow_view;
        buffer_info.buffer = vk.shadow_uniform;
        writes[0].dstSet = vk.effect_shadow_set;
        writes[0].dstBinding = 0;
        writes[0].descriptorCount = 1;
        writes[0].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        writes[0].pImageInfo = &image_info;
        writes[1].dstSet = vk.effect_shadow_set;
        writes[1].dstBinding = 1;
        writes[1].descriptorCount = 1;
        writes[1].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        writes[1].pBufferInfo = &buffer_info;
        vkUpdateDescriptorSets(renderer.gpu.device(), 2, writes, 0, NULL);
        point_lamp_lights(vk.effect_shadow_set);
    }
    vk.shadow_cleared = 0;  /* every layer through its clearing pass before a set reads it (layer 0 too: a new image) */
    fprintf(stderr, "[ngl_vk] the sun's shadow: %u maps for split screen (%u MiB)\n", NGL_VK_SUN_SHADOWS,
            (unsigned)((uint64_t)NGL_VK_SUN_SHADOWS * SHADOW_SIZE * SHADOW_SIZE * 4u >> 20));
    return 0;

failed:
    for (map = 0; map < NGL_VK_SUN_SHADOWS; map++)
        vkDestroyFramebuffer(renderer.gpu.device(), framebuffers[map], NULL);
    if (image) {
        for (map = 0; map < NGL_VK_SUN_SHADOWS; map++)
            vkDestroyImageView(renderer.gpu.device(), views[map], NULL);
        vkDestroyImage(renderer.gpu.device(), image, NULL);
        vkFreeMemory(renderer.gpu.device(), memory, NULL);
    }
    if (uniform_data)
        vkUnmapMemory(renderer.gpu.device(), uniform_memory);
    vkDestroyBuffer(renderer.gpu.device(), uniform, NULL);
    vkFreeMemory(renderer.gpu.device(), uniform_memory, NULL);
    vk.shadow_grow_failed = 1;
    fprintf(stderr, "[ngl_vk] the sun's shadow maps for split screen couldn't be made: one map (the first view's) "
            "from now on\n");
    return -1;
}

void ngl_vk_set_sun_shadows(uint32_t count, const float light_view_projection[][16],
                            const float camera_view_projection[][16])
{
    renderer.last_frame.finish();
    vk.shadow_on = 0;
    if (!vk.shadow_uniform_data || !light_view_projection || !camera_view_projection)
        return;
    if (count > NGL_VK_SUN_SHADOWS)
        count = NGL_VK_SUN_SHADOWS;
    /* [rexglue-native thread2] 2026-11-24 split: more than one map the first time: grown here, before any of them is
     * set (so a map past the ones made is never set, and its set never bound); when they can't be, map 0 alone */
    if (count > vk.shadow_layers && grow_sun_shadows())
        count = vk.shadow_layers;
    for (uint32_t map = 0; map < count; map++)
        if (set_sun_map(map, light_view_projection[map], camera_view_projection[map]))
            vk.shadow_on |= 1u << map;
}

/* map 0 alone, as it always was */
void ngl_vk_set_sun_shadow(const float light_view_projection[16], const float camera_view_projection[16])
{
    renderer.last_frame.finish();
    vk.shadow_on = 0;
    if (vk.shadow_uniform_data && set_sun_map(0, light_view_projection, camera_view_projection))
        vk.shadow_on = 1u;
}

/* [acct2-bro] 2026-11-28 proven1128 (1): ngl_vk.h. Taken into each map's block when the maps are set (set_sun_map),
 * so a frame's shadows and its fade come together; not a number, or outside 0 to 0.5: 0 (none). */
void ngl_vk_set_sun_shadow_fade(float share)
{
    vk.shadow_fade_share = share > 0.0f && share <= 0.5f ? share : 0.0f;
}

/* [acct2-bro] 2026-11-28 proven1128 (2): ngl_vk.h. Written into every map's block at once (after the last frame's GPU
 * work, as the maps are), since a draw that isn't shadowed reads whichever map's block is bound; set_sun_map keeps
 * them. (Not near or far: Windows' headers define those away.) Not numbers, far_depth not above 0 or the band not
 * within it: none. */
void ngl_vk_set_add_color_on(int on)
{
    add_color_on = on != 0;
}

void ngl_vk_set_far_fade(float far_depth, float band)
{
    uint32_t blocks = vk.shadow_layers > 1u ? vk.shadow_layers : 1u;

    renderer.last_frame.finish();
    if (far_depth > 0.0f && far_depth < 1e30f && band > 0.0f && band <= far_depth) {
        vk.far_fade_far = far_depth;
        vk.far_fade_per_unit = 1.0f / band;
    } else {
        vk.far_fade_far = 0.0f;
        vk.far_fade_per_unit = 0.0f;
    }
    for (uint32_t map = 0; vk.shadow_uniform_data && map < blocks; map++) {
        float *block = (float *)((char *)vk.shadow_uniform_data + vk.shadow_uniform_stride * map);

        block[21] = vk.far_fade_far;
        block[22] = vk.far_fade_per_unit;
    }
}

/* [rexglue-native thread2] 2026-12-08 drawdist: ngl_vk.h. Written as ngl_vk_set_far_fade's numbers are (every map's
 * block, after the last frame's GPU work). Not a number, not above 0 or 1e30 and up: none. */
void ngl_vk_set_far_fade_models(float far_depth)
{
    uint32_t blocks = vk.shadow_layers > 1u ? vk.shadow_layers : 1u;

    renderer.last_frame.finish();
    vk.far_fade_models = far_depth > 0.0f && far_depth < 1e30f ? far_depth : 0.0f;
    for (uint32_t map = 0; vk.shadow_uniform_data && map < blocks; map++) {
        float *block = (float *)((char *)vk.shadow_uniform_data + vk.shadow_uniform_stride * map);

        block[23] = vk.far_fade_models;
    }
}

/* [rexglue-native thread2] 2026-12-08 drawdist part 2: ngl_vk.h. Written as ngl_vk_set_far_fade_models' number is
 * (every map's block, after the last frame's GPU work). A quarter's far not a number, not above 0 or 1e30 and up: 0
 * (that quarter by ngl_vk_set_far_fade_models'). No quarter set: the middle is 0 too, so mesh.frag reads none. */
void ngl_vk_set_far_fade_models_quarters(const float far_depth[NGL_VK_FAR_FADE_QUARTERS])
{
    uint32_t blocks = vk.shadow_layers > 1u ? vk.shadow_layers : 1u;
    int any = 0;

    renderer.last_frame.finish();
    for (int q = 0; q < NGL_VK_FAR_FADE_QUARTERS; q++) {
        float f = far_depth ? far_depth[q] : 0.0f;

        vk.far_fade_quarters[q] = f > 0.0f && f < 1e30f ? f : 0.0f;
        any |= vk.far_fade_quarters[q] > 0.0f;
    }
    vk.far_fade_middle[0] = any ? 0.5f * (float)vk.width : 0.0f;
    vk.far_fade_middle[1] = any ? 0.5f * (float)vk.height : 0.0f;
    for (uint32_t map = 0; vk.shadow_uniform_data && map < blocks; map++)
        write_far_fade_quarters((float *)((char *)vk.shadow_uniform_data + vk.shadow_uniform_stride * map));
}

/* [acct2-bro] 2026-11-28 proven1128 (3): ngl_vk.h; draw_meshes reads it as each frame's first half starts */
void ngl_vk_set_msaa_layers(int on)
{
    vk.msaa_layers = on != 0;
}

uint32_t ngl_vk_msaa_layer_count(void)
{
    return vk.msaa_layer_count;
}

/* [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 11: ngl_vk.h (the one-sample pair, and the MSAA twins
 * when MSAA is made: draw_meshes(0) then has one or the other in place) */
int ngl_vk_tail_ready(void)
{
    if (!vk.mesh_blend_pipeline || !vk.mesh_blend_depth_pipeline)
        return 0;
    if (vk.msaa_samples >= 2u && vk.msaa_opaque_pass)
        return vk.water_msaa_pipeline[0] && vk.water_msaa_pipeline[1];
    return 1;
}

uint32_t ngl_vk_tail_count(void)
{
    return vk.tail_count;
}

/* [acct2-bro] 2026-11-28 proven1128 (5): ngl_vk.h; outside 0 to 0.25 (or not a number): 0 (none) */
void ngl_vk_set_world_depth_floor(float depth_floor)
{
    vk.world_floor = depth_floor > 0.0f && depth_floor <= 0.25f ? depth_floor : 0.0f;
}

/* [rexglue-native thread2] 2026-11-24 split: the map a draw's nonzero shadow_caster or sun_shadowed names (ngl_vk.h):
 * n from 1 to NGL_VK_SUN_SHADOWS is map n - 1; any larger value map 0, as every nonzero value was before (the port
 * leaves its 0xFFFFFFFF "no rows" mark on some draws, which were shadowed by the one map and still are) */
static uint32_t sun_map_of(uint32_t value)
{
    return value >= 1u && value <= NGL_VK_SUN_SHADOWS ? value - 1u : 0u;
}

/* the draw is dimmed by its map this frame (its map is set) */
static int sun_shadowed_now(const struct ngl_vk_mesh_draw *d)
{
    return d->sun_shadowed && (vk.shadow_on >> sun_map_of(d->sun_shadowed) & 1u);
}
