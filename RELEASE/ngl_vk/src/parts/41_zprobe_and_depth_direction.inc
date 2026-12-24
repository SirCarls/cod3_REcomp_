/* Part of ngl_vk.cpp (included there, in order): what a game calls for the one-pixel debug probe (the class PixelProbe,
 * ../probes/pixel_probe.h, since step 4), and switching the depth direction. */

void ngl_vk_debug_zprobe(int on, uint32_t x, uint32_t y, int device_stores)
{
    renderer.pixel_probe.ask(on != 0, x, y, device_stores != 0);
}

uint32_t ngl_vk_zprobe_results(struct ngl_vk_zprobe_record *records, uint32_t max, uint32_t *total,
                               uint64_t *frame)
{
    return renderer.pixel_probe.results(records, max, total, frame);
}

/* The probe's buffer, made at the first turn on, and every shadow set made so far pointed at it (later sets are as they
 * are written); 0 when there is one. With the GPU idle (apply_reversed_depth), so no set in use is written. */
static int make_pixel_probe_buffer(void)
{
    if (renderer.pixel_probe.has_buffer())
        return 0;
    if (renderer.pixel_probe.make_buffer())
        return -1;
    for (uint32_t map = 0; map < NGL_VK_SUN_SHADOWS; map++)
        renderer.pixel_probe.point(vk.shadow_sets[map]);
    renderer.pixel_probe.point(vk.effect_shadow_set);
    return 0;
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

/* [rexglue-native thread2] 2026-11-24 rz: ngl_vk_set_reversed_depth's change, at the start of the next draw (nothing
 * is recorded yet, and the GPU is idle first, so no pipeline in use is destroyed). Every pipeline whose state or
 * shaders depend on the scene's depth convention is made again from its own make_ code, which asks
 * DepthDirection: the mesh pipelines (their MSAA twins and, unchanged, the shadow casters' with them), the
 * grass, those of guns with a camo and their twins, and the five full-screen passes that read the scene's depth. All or
 * nothing: when one that was made before can't be made again, every new one is dropped, the old ones stay, and the convention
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
        /* [acct2-bro] 2026-11-28 rz-on-popv: proven1128 (3)'s second layers' pipeline (its depth test is
         * msaa_recipe's), made again by make_layer_msaa() below, from the recipe the new meshes keep */
        &vk.layer_msaa_pipeline,
        &vk.water_msaa_pipeline[0], &vk.water_msaa_pipeline[1],    /* oldclasses batch 11: made with it */
    };
    using Blend = FullscreenPipelines::Blend;
    const struct {
        VkPipeline *pipeline;
        const ShaderCode &fragment_shader;
        VkPipelineLayout layout;
        VkRenderPass pass;
        Blend blend;
    } screen[5] = {     /* as make_dof, make_tint, make_effect_layer, make_glow and make_bloom make them */
        { &vk.dof_mix_pipeline, shaders::dof_mix_frag, vk.dof_mix_layout, vk.render_pass, Blend::by_alpha },
        { &vk.tint_pipeline, shaders::tint_frag, vk.tint_layout, vk.render_pass, Blend::none },
        { &vk.effect_back_pipeline, shaders::effect_back_frag, vk.dof_mix_layout, vk.render_pass,
          Blend::premultiplied },
        { &vk.glow_first_pipeline, shaders::glow_first_frag, vk.glow_layout, vk.dof_blur_pass, Blend::none },
        { &vk.bloom_first_pipeline, shaders::bloom_first_frag, vk.bloom_layout, vk.dof_blur_pass, Blend::none },
    };
    VkPipeline old[sizeof remade / sizeof remade[0]];
    CamoPaint::Pipelines old_camo, old_camo_msaa;
    VkPipeline made_screen[5] = { VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE };
    unsigned char kept_recipe[sizeof msaa_recipe];  /* (its pointers point into itself: a byte copy restores it) */
    const bool was_reversed = renderer.depth_direction.is_reversed();
    const int kept_coverage = vk.msaa_coverage;
    /* [rexglue-native thread2] 2026-12-01 weapon-p1: and the shader builds (loose positions, the probe), changed the
     * same way, all or nothing with the convention */
    const int was_loose = loose_positions_built;
    const bool probe_was_in_use = renderer.pixel_probe.in_use();
    const int was_grass_plain = grass_plain_built;     /* [thread2] tr8 proof */
    bool probe_now = renderer.pixel_probe.should_be_in_use();
    const int had_grass = vk.grass_pipeline != VK_NULL_HANDLE;
    const size_t count = sizeof remade / sizeof remade[0];
    int failed;

    if (!renderer.gpu.device() ||
        (!renderer.depth_direction.change_is_waiting() && loose_positions_wanted == loose_positions_built &&
         probe_now == probe_was_in_use && grass_plain_wanted == grass_plain_built))
        return;
    renderer.gpu.wait_until_idle();
    if (probe_now && make_pixel_probe_buffer()) {      /* [thread2 weapon-p1] (the GPU idle: no set in use is written) */
        probe_now = false;
        renderer.pixel_probe.stay_off();
    }
    if (vk.msaa_swapped)    /* (a draw cut short with the twins in the one-sample places: put them back first) */
        msaa_swap_pipelines();
    memcpy(kept_recipe, &msaa_recipe, sizeof msaa_recipe);
    for (size_t i = 0; i < count; i++) {
        old[i] = *remade[i];
        *remade[i] = VK_NULL_HANDLE;
    }
    old_camo = renderer.camo_paint.exchange_one_sample(CamoPaint::Pipelines());
    old_camo_msaa = renderer.camo_paint.exchange_multisampled(CamoPaint::Pipelines());
    renderer.depth_direction.use_the_choice();
    loose_positions_built = loose_positions_wanted;     /* [rexglue-native thread2] 2026-12-01 weapon-p1 */
    grass_plain_built = grass_plain_wanted;     /* [thread2] tr8 proof */
    renderer.pixel_probe.set_in_use(probe_now);
    failed = make_mesh_pipeline_parts(1) != 0;
    for (int slot = 0; slot < MSAA_TWINS && !failed && vk.msaa_samples > 1u; slot++)
        failed = *msaa_slot(slot) && !vk.msaa_twin[slot];      /* (as msaa_finish asks of the first ones) */
    if (!failed && had_grass)
        failed = make_grass_pipeline_parts(1) != 0;
    if (!failed) {
        make_camo_paint(0);     /* (one not made: that culling's camo is left out, as at init) */
        make_layer_msaa();
    }
    for (int k = 0; k < 5 && !failed; k++) {
        if (*screen[k].pipeline)
            failed = renderer.fullscreen_pipelines.make(screen[k].fragment_shader, screen[k].layout, screen[k].pass,
                                                        screen[k].blend, &made_screen[k]) != 0;
    }
    if (failed) {
        for (size_t i = 0; i < count; i++) {
            vkDestroyPipeline(renderer.gpu.device(), *remade[i], NULL);
            *remade[i] = old[i];
        }
        old_camo = renderer.camo_paint.exchange_one_sample(old_camo);
        old_camo_msaa = renderer.camo_paint.exchange_multisampled(old_camo_msaa);
        renderer.camo_paint.destroy(&old_camo);     /* (the new ones, given back for the old) */
        renderer.camo_paint.destroy(&old_camo_msaa);
        for (int k = 0; k < 5; k++)
            vkDestroyPipeline(renderer.gpu.device(), made_screen[k], NULL);
        memcpy(&msaa_recipe, kept_recipe, sizeof msaa_recipe);
        vk.msaa_coverage = kept_coverage;
        renderer.depth_direction.stay(was_reversed);
        loose_positions_built = loose_positions_wanted = was_loose;     /* [thread2 weapon-p1] */
        grass_plain_built = grass_plain_wanted = was_grass_plain;       /* [thread2] tr8 proof */
        renderer.pixel_probe.go_on_as_before(probe_was_in_use);
        fprintf(stderr, "[ngl_vk] rz: the pipelines for %s depth couldn't all be made: the depth stays %s\n",
                was_reversed ? "standard" : "reversed", was_reversed ? "reversed" : "standard");
        return;
    }
    for (size_t i = 0; i < count; i++)
        vkDestroyPipeline(renderer.gpu.device(), old[i], NULL);
    renderer.camo_paint.destroy(&old_camo);
    renderer.camo_paint.destroy(&old_camo_msaa);
    for (int k = 0; k < 5; k++) {
        if (made_screen[k]) {
            vkDestroyPipeline(renderer.gpu.device(), *screen[k].pipeline, NULL);
            *screen[k].pipeline = made_screen[k];
        }
    }
    fprintf(stderr, "[ngl_vk] rz: %s depth (the scene cleared to %g, nearer passing %s)\n",
            renderer.depth_direction.is_reversed() ? "reversed" : "standard",
            (double)renderer.depth_direction.far_end(),
            renderer.depth_direction.is_reversed() ? "GREATER_OR_EQUAL" : "LESS_OR_EQUAL");
    /* [rexglue-native thread2] 2026-12-01 weapon-p1 */
    fprintf(stderr, "[ngl_vk] weapon-p1: positions %s, depth probe %s; tr8: grass multiply %s\n",
            loose_positions_built ? "loose (proof: as before)" : "invariant",
            renderer.pixel_probe.in_use() ? "on" : "off",
            grass_plain_built ? "plain IEEE (proof: as before)" : "Xenos (P13b F1-F3)");
}

/* [rexglue-native thread2] 2026-11-24 rz: see ngl_vk.h */
void ngl_vk_set_reversed_depth(int on) { renderer.depth_direction.choose(on != 0); }
int ngl_vk_reversed_depth(void) { return renderer.depth_direction.chosen_reversed(); }

/* [acct2-bro] 2026-11-28 tents1128 eb: see ngl_vk.h */
void ngl_vk_set_effect_depth_share(float share)
{
    effect_depth_share = share > 0.0f && share <= 1.0f ? share : 1.0f;
}
