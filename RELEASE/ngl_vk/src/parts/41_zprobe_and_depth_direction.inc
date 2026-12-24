/* Part of ngl_vk.c (included there, in order; lines 11995-12317 of the one-file version): the one-pixel debug probe and switching the depth direction. */

/* ---------------------------------------------------------------------------------------------------------------
 * [rexglue-native thread2] 2026-12-01 weapon-p1: the one-pixel depth probe (ngl_vk.h ngl_vk_debug_zprobe; debug).
 * One host-visible, coherent buffer: a header (the pixel, the count, the room) and two uvec4 a fragment. The host
 * writes the header as a frame starts recording (finish_frame has waited for the frame before, the buffer's only
 * other user), the probe builds note fragments into it, a barrier at the frame's end makes their writes visible to
 * the host, and finish_frame copies them out once that frame's fence has signalled. Made at the first turn on, kept
 * until shutdown (its 128 KiB); binding 4 of every shadow set points at it from then on. */
#define ZPROBE_HEADER_WORDS 4u
#define ZPROBE_WORDS_EACH 8u
static struct {
    VkBuffer buffer;
    VkDeviceMemory memory;
    uint32_t *mapped;
    int recorded;               /* the frame on the GPU notes fragments (its header written) */
    uint64_t recorded_frame;
    int said_no_stores;
    struct ngl_vk_zprobe_record results[NGL_VK_ZPROBE_RECORDS];
    uint32_t result_count, result_total;
    uint64_t result_frame;
} zprobe;

static void zprobe_point(VkDescriptorSet set)
{
    VkDescriptorBufferInfo buffer_info = { VK_NULL_HANDLE, 0, VK_WHOLE_SIZE };
    VkWriteDescriptorSet write = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };

    if (!vk.device || !zprobe.buffer || set == VK_NULL_HANDLE)
        return;
    buffer_info.buffer = zprobe.buffer;
    write.dstSet = set;
    write.dstBinding = 4;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    write.pBufferInfo = &buffer_info;
    vkUpdateDescriptorSets(vk.device, 1, &write, 0, NULL);
}

/* The buffer, made once and pointed at by every set made so far (later sets point at it as they are written);
 * 0 when there is one. With the GPU idle (apply_reversed_depth), so no set in use is written. */
static int zprobe_make(void)
{
    void *mapped = NULL;

    if (zprobe.buffer)
        return 0;
    if (make_host_buffer((VkDeviceSize)(ZPROBE_HEADER_WORDS + ZPROBE_WORDS_EACH * NGL_VK_ZPROBE_RECORDS) *
                             sizeof(uint32_t),
                         VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &zprobe.buffer, &zprobe.memory, &mapped)) {
        fprintf(stderr, "[ngl_vk] weapon-p1: no buffer for the depth probe: it stays off\n");
        zprobe.buffer = VK_NULL_HANDLE;
        zprobe.memory = VK_NULL_HANDLE;
        return -1;
    }
    zprobe.mapped = (uint32_t *)mapped;
    for (uint32_t map = 0; map < NGL_VK_SUN_SHADOWS; map++)
        zprobe_point(vk.shadow_sets[map]);
    zprobe_point(vk.effect_shadow_set);
    return 0;
}

static void zprobe_free(void)
{
    if (vk.device && zprobe.memory && zprobe.mapped)
        vkUnmapMemory(vk.device, zprobe.memory);
    if (vk.device && zprobe.buffer)
        vkDestroyBuffer(vk.device, zprobe.buffer, NULL);
    if (vk.device && zprobe.memory)
        vkFreeMemory(vk.device, zprobe.memory, NULL);
    memset(&zprobe, 0, sizeof zprobe);
}

/* As a frame starts recording: the header for its fragments (nothing while the probe builds aren't in use) */
static void zprobe_begin_frame(void)
{
    zprobe.recorded = 0;
    if (!zprobe_built || !zprobe.mapped)
        return;
    zprobe.mapped[0] = zprobe_pixel[0];
    zprobe.mapped[1] = zprobe_pixel[1];
    zprobe.mapped[2] = 0u;
    zprobe.mapped[3] = NGL_VK_ZPROBE_RECORDS;
    zprobe.recorded = 1;
    zprobe.recorded_frame = vk.frames_done + 1;
}

/* Before the frame's commands end (outside any render pass): its fragments' writes made visible to the host */
static void zprobe_end_frame(void)
{
    VkMemoryBarrier to_host = { VK_STRUCTURE_TYPE_MEMORY_BARRIER };

    if (!zprobe.recorded)
        return;
    to_host.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
    to_host.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
    vkCmdPipelineBarrier(vk.commands, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1,
                         &to_host, 0, NULL, 0, NULL);
}

/* In finish_frame, the frame's fence signalled: its fragments become the newest results */
static void zprobe_publish(void)
{
    uint32_t total, count;

    if (!zprobe.recorded || !zprobe.mapped)
        return;
    total = zprobe.mapped[2];
    count = total < NGL_VK_ZPROBE_RECORDS ? total : NGL_VK_ZPROBE_RECORDS;
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t *w = zprobe.mapped + ZPROBE_HEADER_WORDS + ZPROBE_WORDS_EACH * i;
        struct ngl_vk_zprobe_record *r = &zprobe.results[i];

        r->kind = w[0] & 255u;
        r->samples = (w[0] >> 8) & 255u;
        r->flags = w[1];
        memcpy(&r->depth, &w[2], sizeof(float));
        memcpy(&r->inverse_w, &w[3], sizeof(float));
        r->tint = w[4];
        memcpy(r->where, &w[5], 3 * sizeof(float));
    }
    zprobe.result_count = count;
    zprobe.result_total = total;
    zprobe.result_frame = zprobe.recorded_frame;
    zprobe.recorded = 0;
}

void ngl_vk_debug_zprobe(int on, uint32_t x, uint32_t y, int device_stores)
{
    zprobe_wanted = on != 0;
    zprobe_pixel[0] = x;
    zprobe_pixel[1] = y;
    zprobe_borrowed_stores = device_stores != 0;
    if (on && !vk.device)
        zprobe_asked_before_init = 1;
}

uint32_t ngl_vk_zprobe_results(struct ngl_vk_zprobe_record *records, uint32_t max, uint32_t *total,
                               uint64_t *frame)
{
    const uint32_t count = zprobe.result_count < max ? zprobe.result_count : max;

    if (records && count)
        memcpy(records, zprobe.results, (size_t)count * sizeof records[0]);
    if (total)
        *total = zprobe.result_total;
    if (frame)
        *frame = zprobe.result_frame;
    return records ? count : 0;
}

/* [rexglue-native thread2] 2026-12-01 weapon-p1: proof switches (ngl_vk.h; removed at landing) */
void ngl_vk_debug_loose_positions(int on)
{
    loose_positions_wanted = on != 0;
}

/* [rexglue-native thread2] 2026-12-01 tr8 proof (ngl_vk.h; removed at landing) */
void ngl_vk_debug_grass_plain_multiply(int on)
{
    grass_plain_wanted = on != 0;
}

void ngl_vk_debug_camo_bias(int on)
{
    camo_bias_on = on != 0;
}

/* The probe builds as wanted, when this device can run them (said once when it can't); the buffer is made by
 * apply_reversed_depth once the GPU is idle */
static int zprobe_to_build(void)
{
    if (!zprobe_wanted)
        return 0;
    if (!zprobe_device_can()) {
        if (!zprobe.said_no_stores)
            fprintf(stderr, "[ngl_vk] weapon-p1: the depth probe needs fragmentStoresAndAtomics, which this device "
                    "doesn't have on: it stays off\n");
        zprobe.said_no_stores = 1;
        return 0;
    }
    return 1;
}

/* [rexglue-native thread2] 2026-11-24 rz: ngl_vk_set_reversed_depth's change, at the start of the next draw (nothing
 * is recorded yet, and the GPU is idle first, so no pipeline in use is destroyed). Every pipeline whose state or
 * shaders depend on the scene's depth convention is made again from its own make_ code, which reads
 * reversed_depth_built: the mesh pipelines (their MSAA twins and, unchanged, the shadow casters' with them), the
 * grass, the camo and its twins, and the five full-screen passes that read the scene's depth. All or nothing: when
 * one that was made before can't be made again, every new one is dropped, the old ones stay, and the convention
 * stays the old one (said on stderr; ngl_vk_reversed_depth then says so). A pipeline never made (its part off or
 * missing) stays unmade; one made later (make_bloom, the MSAA step-down's twins) reads the convention then. */
static void apply_reversed_depth(void)
{
    VkPipeline *const remade[] = {
        &vk.mesh_pipeline, &vk.mesh_cull_pipeline[0], &vk.mesh_cull_pipeline[1], &vk.mesh_blend_pipeline,
        &vk.mesh_premultiplied_pipeline, &vk.mesh_add_pipeline, &vk.mesh_subtract_pipeline,
        &vk.mesh_multiply_pipeline, &vk.mesh_decal_pipeline, &vk.mesh_decal_depth_pipeline,
        &vk.mesh_decal_alpha_pipeline, &vk.mesh_heat_pipeline, &vk.mesh_heat_add_pipeline, &vk.mesh_shadow_pipeline,
        &vk.mesh_mark_pipeline,     /* impactmark */
        &vk.mesh_product_pipeline,  /* oldclasses batch 5 */
        &vk.mesh_blend_depth_pipeline,  /* oldclasses batch 8 */
        &vk.mesh_depth_only_pipeline, &vk.mesh_alpha_behind_pipeline, &vk.mesh_add_behind_pipeline,  /* batch 9 */
        &vk.mesh_subtract_behind_pipeline, &vk.mesh_opaque_depth_pipeline,                            /* batch 9 */
        &vk.msaa_twin[MSAA_MESH], &vk.msaa_twin[MSAA_CULL_CW], &vk.msaa_twin[MSAA_CULL_CCW], &vk.grass_pipeline,
        &vk.camo_pipeline[0], &vk.camo_pipeline[1], &vk.camo_pipeline[2],
        &vk.camo_msaa_pipeline[0], &vk.camo_msaa_pipeline[1], &vk.camo_msaa_pipeline[2],
        /* [acct2-bro] 2026-11-28 rz-on-popv: proven1128 (3)'s second layers' pipeline (its depth test is
         * msaa_recipe's), made again by make_camo_pipelines(0) below, from the recipe the new meshes keep */
        &vk.layer_msaa_pipeline,
        &vk.water_msaa_pipeline[0], &vk.water_msaa_pipeline[1],    /* oldclasses batch 11: made with it */
    };
    const struct {
        VkPipeline *pipeline;
        const uint32_t *code;
        size_t bytes;
        VkPipelineLayout layout;
        VkRenderPass pass;
        int blended;
    } screen[5] = {     /* as make_dof, make_tint, make_effect_layer, make_glow and make_bloom make them */
        { &vk.dof_mix_pipeline, dof_mix_frag_spirv, sizeof dof_mix_frag_spirv, vk.dof_mix_layout, vk.render_pass, 1 },
        { &vk.tint_pipeline, tint_frag_spirv, sizeof tint_frag_spirv, vk.tint_layout, vk.render_pass, 0 },
        { &vk.effect_back_pipeline, effect_back_frag_spirv, sizeof effect_back_frag_spirv, vk.dof_mix_layout,
          vk.render_pass, 2 },
        { &vk.glow_first_pipeline, glow_first_frag_spirv, sizeof glow_first_frag_spirv, vk.glow_layout,
          vk.dof_blur_pass, 0 },
        { &vk.bloom_first_pipeline, bloom_first_frag_spirv, sizeof bloom_first_frag_spirv, vk.bloom_layout,
          vk.dof_blur_pass, 0 },
    };
    VkPipeline old[sizeof remade / sizeof remade[0]];
    VkPipeline made_screen[5] = { VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE };
    unsigned char kept_recipe[sizeof msaa_recipe];  /* (its pointers point into itself: a byte copy restores it) */
    const int was = reversed_depth_built, kept_coverage = vk.msaa_coverage;
    /* [rexglue-native thread2] 2026-12-01 weapon-p1: and the shader builds (loose positions, the probe), changed the
     * same way, all or nothing with the convention */
    const int was_loose = loose_positions_built, was_zprobe = zprobe_built;
    const int was_grass_plain = grass_plain_built;     /* [thread2] tr8 proof */
    int zprobe_now = zprobe_to_build();
    const int had_grass = vk.grass_pipeline != VK_NULL_HANDLE;
    const size_t count = sizeof remade / sizeof remade[0];
    int failed;

    if (!vk.device || (reversed_depth_wanted == reversed_depth_built &&
                       loose_positions_wanted == loose_positions_built && zprobe_now == zprobe_built &&
                       grass_plain_wanted == grass_plain_built))
        return;
    wait_until_idle();
    if (zprobe_now && zprobe_make()) {     /* [thread2 weapon-p1] (the GPU idle: no set in use is written) */
        zprobe_now = 0;
        zprobe_wanted = 0;
    }
    if (vk.msaa_swapped)    /* (a draw cut short with the twins in the one-sample places: put them back first) */
        msaa_swap_pipelines();
    memcpy(kept_recipe, &msaa_recipe, sizeof msaa_recipe);
    for (size_t i = 0; i < count; i++) {
        old[i] = *remade[i];
        *remade[i] = VK_NULL_HANDLE;
    }
    reversed_depth_built = reversed_depth_wanted;
    loose_positions_built = loose_positions_wanted;     /* [rexglue-native thread2] 2026-12-01 weapon-p1 */
    grass_plain_built = grass_plain_wanted;     /* [thread2] tr8 proof */
    zprobe_built = zprobe_now;
    failed = make_mesh_pipeline_parts(1) != 0;
    for (int slot = 0; slot < MSAA_TWINS && !failed && vk.msaa_samples > 1u; slot++)
        failed = *msaa_slot(slot) && !vk.msaa_twin[slot];      /* (as msaa_finish asks of the first ones) */
    if (!failed && had_grass)
        failed = make_grass_pipeline_parts(1) != 0;
    if (!failed)
        make_camo_pipelines(0);     /* (one not made: that culling's camo is left out, as at init) */
    for (int k = 0; k < 5 && !failed; k++) {
        if (*screen[k].pipeline)
            failed = make_fullscreen_pipeline(screen[k].code, screen[k].bytes, screen[k].layout, screen[k].pass,
                                              screen[k].blended, &made_screen[k]) != 0;
    }
    if (failed) {
        for (size_t i = 0; i < count; i++) {
            vkDestroyPipeline(vk.device, *remade[i], NULL);
            *remade[i] = old[i];
        }
        for (int k = 0; k < 5; k++)
            vkDestroyPipeline(vk.device, made_screen[k], NULL);
        memcpy(&msaa_recipe, kept_recipe, sizeof msaa_recipe);
        vk.msaa_coverage = kept_coverage;
        reversed_depth_built = reversed_depth_wanted = was;
        loose_positions_built = loose_positions_wanted = was_loose;     /* [thread2 weapon-p1] */
        grass_plain_built = grass_plain_wanted = was_grass_plain;       /* [thread2] tr8 proof */
        zprobe_built = zprobe_wanted = was_zprobe;
        fprintf(stderr, "[ngl_vk] rz: the pipelines for %s depth couldn't all be made: the depth stays %s\n",
                was ? "standard" : "reversed", was ? "reversed" : "standard");
        return;
    }
    for (size_t i = 0; i < count; i++)
        vkDestroyPipeline(vk.device, old[i], NULL);
    for (int k = 0; k < 5; k++) {
        if (made_screen[k]) {
            vkDestroyPipeline(vk.device, *screen[k].pipeline, NULL);
            *screen[k].pipeline = made_screen[k];
        }
    }
    fprintf(stderr, "[ngl_vk] rz: %s depth (the scene cleared to %g, nearer passing %s)\n",
            reversed_depth_built ? "reversed" : "standard", (double)scene_depth_far(),
            reversed_depth_built ? "GREATER_OR_EQUAL" : "LESS_OR_EQUAL");
    /* [rexglue-native thread2] 2026-12-01 weapon-p1 */
    fprintf(stderr, "[ngl_vk] weapon-p1: positions %s, depth probe %s; tr8: grass multiply %s\n",
            loose_positions_built ? "loose (proof: as before)" : "invariant", zprobe_built ? "on" : "off",
            grass_plain_built ? "plain IEEE (proof: as before)" : "Xenos (P13b F1-F3)");
}

/* [rexglue-native thread2] 2026-11-24 rz: see ngl_vk.h */
void ngl_vk_set_reversed_depth(int on)
{
    reversed_depth_wanted = on != 0;
}

int ngl_vk_reversed_depth(void)
{
    return reversed_depth_wanted;
}

/* [acct2-bro] 2026-11-28 tents1128 eb: see ngl_vk.h */
void ngl_vk_set_effect_depth_share(float share)
{
    effect_depth_share = share > 0.0f && share <= 1.0f ? share : 1.0f;
}
