/* Part of ngl_vk.cpp (included there, in order; lines 7331-7793 of the one-file version): drawing the frame's meshes. */

static uint32_t address_code(const struct ngl_vk_mesh_draw *d, int at)
{
    return (d->address & 0xFFFF0000u) == NGL_VK_ADDRESS_TAG ? (d->address >> at) & 3u : NGL_VK_ADDRESS_AS_BEFORE;
}

/* [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 11 (ngl_vk.h tail_draw): a water draw the tail takes,
 * and its pipeline there (the MSAA twin while the twins are in the pipelines' places) */
static int tail_water_kind(const struct ngl_vk_mesh_draw *d)
{
    return d->tail_draw == NGL_VK_TAIL_WATER && d->alpha == NGL_VK_ALPHA_BLEND &&
           (d->blend == NGL_VK_BLEND_ALPHA || d->blend == NGL_VK_BLEND_ALPHA_DEPTH) && !d->effect_layer &&
           !d->soft_depth;
}

static VkPipeline tail_water_pipeline(const struct ngl_vk_mesh_draw *d)
{
    const int depth = d->blend == NGL_VK_BLEND_ALPHA_DEPTH;

    if (vk.msaa_swapped)
        return vk.water_msaa_pipeline[depth];
    return depth ? vk.mesh_blend_depth_pipeline : vk.mesh_blend_pipeline;
}

/* the tail can be drawn in the first half now: both of its water pipelines for the samples the first half has */
static int tail_pipelines_now(void)
{
    return vk.msaa_swapped ? vk.water_msaa_pipeline[0] && vk.water_msaa_pipeline[1]
                           : vk.mesh_blend_pipeline && vk.mesh_blend_depth_pipeline;
}

/* Sets 4 to 6 of a draw, where the layout has them (mesh.frag declares them, so every draw binds something there). */

/* Set 4: a mask, a scratch map, an overlay, a swatch, a tint map, a table for the highlights or a normal map */
static VkDescriptorSet special_set_4(const struct ngl_vk_mesh_draw &draw, const Material &material,
                                     VkDescriptorSet untextured)
{
    const TextureStore &textures = renderer.textures;

    if (material.bumped_world)      /* [waw-decomp] 2026-11-11: in the highlights' table's place */
        return textures.set(draw.world_normal_map);
    if (material.highlight_table || material.world_highlight_table)     /* [waw-decomp] */
        return textures.set(draw.specular_lookup);
    if (material.scratched_metal)   /* rn34 */
        return textures.set(draw.metal_scratch);
    if (material.part_overlay)      /* [rexglue-native] rn46m */
        return textures.set(draw.overlay_map);
    if (material.woven_skin)        /* rn40x */
        return textures.set(draw.skin_swatch);
    if (material.fabric && draw.fabric_mask)
        return textures.set(draw.fabric_mask);
    /* [acct2-bro] 2026-11-22 defect E: the scopes' glass's tint map (ngl_vk.h lens_tint_map) */
    if (material.glass && draw.lens_opaque == 2 && textures.has(draw.lens_tint_map))
        return textures.set(draw.lens_tint_map);
    return untextured;
}

/* Set 5: a swatch or a detail map */
static VkDescriptorSet special_set_5(const struct ngl_vk_mesh_draw &draw, const Material &material,
                                     VkDescriptorSet untextured)
{
    const TextureStore &textures = renderer.textures;

    if (material.skin)              /* rn32 */
        return textures.set(draw.noise_swatch);
    if (material.detail_metal)      /* rn36 */
        return textures.set(draw.detail_map);
    if (material.fabric && draw.fabric_mask)
        return textures.set(draw.normal_swatch);
    if (material.added_detail)      /* [waw-decomp] */
        return textures.set(draw.detail_add_map);
    if (material.world_detail)      /* [acct2-bro] 2026-11-12: Call of Duty 3's world's detail normal map */
        return textures.set(draw.world_detail_normal_map);
    return untextured;
}

/* Set 6: a cube */
static VkDescriptorSet special_set_6(const struct ngl_vk_mesh_draw &draw, const Material &material)
{
    const TextureStore &textures = renderer.textures;

    if (material.gun_metal)         /* rn34 */
        return textures.set(draw.metal_cube);
    if (material.glass)             /* rn40 */
        return textures.set(draw.lens_cube);
    if (material.water)             /* [waw-decomp] */
        return textures.set(draw.water_cube);
    if (material.light_grid)        /* [waw-decomp] */
        return textures.set(draw.grid_cube);
    if (material.bumped_world && material.world_highlight_table)        /* [waw-decomp] 2026-11-11: its tables */
        return textures.set(draw.world_tables);
    return vk.empty_cube_set;
}

/* The draw's MESH_MODE_* bits (mesh.frag) */
static uint32_t mesh_mode_of(const struct ngl_vk_mesh_draw &draw, const Material &material)
{
    return (material.mixed ? MESH_MODE_MIX : 0u) | (material.has_blend_light ? MESH_MODE_THIRD : 0u) |
           (material.shiny ? MESH_MODE_SHINY : 0u) | (material.shiny_masked ? MESH_MODE_MASKED : 0u) |
           (material.mixed && draw.blend_by_alpha ? MESH_MODE_BY_ALPHA : 0u) |
           /* [acct2-bro] 2026-11-22 rn111: a shiny draw with its own strength and tint carries the mix's by-alpha bit
            * too: shiny is never mixed, so no draw had the pair, and mesh.frag reads the slot's last vec4 on that pair
            * alone */
           (material.shiny && material.own_shine ? MESH_MODE_BY_ALPHA : 0u) |
           (material.bumped ? MESH_MODE_BUMPED : 0u) | (material.specular ? MESH_MODE_SPECULAR : 0u) |
           (material.shading == NGL_VK_SHADE_LIGHTMAP && !material.mixed && draw.lit && draw.lightmap_scale > 0.0f
                ? MESH_MODE_LIGHTMAP_SUN : 0u);
}

static void draw_meshes(int part)
{
    float floor_now = 0.0f;     /* [acct2-bro] 2026-11-28 proven1128 (5): the depth floor the viewport has now */
    VkDescriptorSet bound[3] = { VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE };
    /* [rexglue-native] 2026-11-09: sets 4 and 5, the fabric's mask and swatch (any texture for the other draws); rn34:
     * set 6, the gun metal's cube (the empty cube for the other draws) */
    VkDescriptorSet fabric_bound[3] = { VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE };
    const VkDescriptorSet untextured = untextured_set();
    /* [rexglue-native] 2026-11-09: the scissor last set here (split screen); the pass starts with the whole target */
    VkRect2D whole = { { 0, 0 }, { vk.width, vk.height } }, scissor = whole;
    /* [rexglue-native thread2] 2026-11-24 split: the set bound in set 3 (a map's set in parts 0 to 2, where each
     * shadowed draw binds its own map's set when it isn't the one bound; the effect layer's own in parts 3 and 4) */
    VkDescriptorSet shadow_bound = part == 3 || part == 4 ? vk.effect_shadow_set : vk.shadow_set;

    /* [rexglue-native] 2026-11-10: part 3 is the effect layer's draws (ngl_vk.h effect_layer), into its half-size
     * target: the blended draws marked for it, with the layer's depth in set 3's binding 2; parts 1 leaves those out
     * while the layer is in use (effect_live says a part 3 follows this frame) */
    if (part == 3) {
        whole.extent.width = vk.effect_width;
        whole.extent.height = vk.effect_height;
        scissor = whole;
    }
    renderer.geometry.bind();
    vkCmdBindDescriptorSets(renderer.commands.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, vk.mesh_layout, 3, 1,
                            part == 3 ? &vk.effect_shadow_set : &vk.shadow_set, 0, NULL);
    /* [rexglue-native-fx] 2026-11-11 fx1: part 4 is the heat haze's mask draws (NGL_VK_BLEND_HEAT_MASK), into
     * heat_mask: the layer's size and depth, as part 3 */
    if (part == 4) {                                                                /* [rexglue-native-fx] */
        whole.extent.width = vk.effect_width;                                       /* [rexglue-native-fx] */
        whole.extent.height = vk.effect_height;                                     /* [rexglue-native-fx] */
        scissor = whole;                                                            /* [rexglue-native-fx] */
        vkCmdBindDescriptorSets(renderer.commands.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, vk.mesh_layout, 3, 1,
                                &vk.effect_shadow_set, 0, NULL);                    /* [rexglue-native-fx] */
    }
    /* [acct2-bro] 2026-11-28 proven1128 (3): this frame's second layers into the multisampled first half (read by the
     * blended half after it, which then leaves them out) */
    if (part == 0)
        vk.msaa_layers_drawn = vk.msaa_swapped && vk.msaa_layers && vk.layer_msaa_pipeline != VK_NULL_HANDLE;
    /* oldclasses batch 11 (ngl_vk.h tail_draw): the draws marked for the tail after the first half's others; when
     * its pipelines aren't there, every draw in its usual place (as before) */
    if (part == 0 || part == 2)
        vk.tail_drawn = tail_pipelines_now();
    for (int blended = part == 1 || part == 3; blended < (part == 0 ? 1 : 2); blended++) {
        VkPipeline pipeline = blended ? vk.mesh_blend_pipeline : vk.mesh_pipeline;
        float decal_slope_now = vk.decal_depth_slope;   /* [acct2-bro] 2026-11-28 bro1128 F4: as last recorded */

        if (blended && part == 2 && memcmp(&scissor, &whole, sizeof whole)) {
            vkCmdSetScissor(renderer.commands.buffer(), 0, 1,
                            &whole);  /* [rexglue-native] the grass on the whole target */
            scissor = whole;
        }
        /* the grass after the opaque meshes, own buffers and sets ([acct2-bro] 2026-11-28 proven1128 (5): with the
         * world's depth floor) */
        if (blended && part == 2 && draw_grass_floored(&floor_now)) {
            renderer.geometry.bind();
            vkCmdBindDescriptorSets(renderer.commands.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, vk.mesh_layout, 3, 1,
                                    &vk.shadow_set, 0, NULL);
            shadow_bound = vk.shadow_set;   /* [rexglue-native thread2] 2026-11-24 split */
            bound[0] = bound[1] = bound[2] = VK_NULL_HANDLE;
            fabric_bound[0] = fabric_bound[1] = fabric_bound[2] = VK_NULL_HANDLE;
        }
        vkCmdBindPipeline(renderer.commands.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
        /* oldclasses batch 11: the opaque part twice when the tail is drawn: its other draws, then the tail's */
        for (int tail_pass = 0; tail_pass < (!blended && vk.tail_drawn ? 2 : 1); tail_pass++)
        for (uint32_t i = 0; i < vk.draw_count; i++) {
            const struct ngl_vk_mesh_draw *d = &vk.draws[i];
            const Material material = renderer.material_kinds.material_of(*d);
            const uint32_t mode = mesh_mode_of(*d, material);
            VkDescriptorSet sets[3] = {
                material.textured ? renderer.textures.set(d->texture) : untextured,
                material.mixed         ? renderer.textures.set(d->blend_texture)
                : material.shiny       ? renderer.textures.set(d->env_texture)
                : material.bumped      ? renderer.textures.set(d->normal_map)
                : material.lightmapped ? renderer.textures.set(d->lightmap)
                                       : untextured,
                material.has_blend_light                              ? renderer.textures.set(d->blend_light)
                : material.shiny_masked                               ? renderer.textures.set(d->env_mask)
                : material.specular || material.world_highlight_table ? renderer.textures.set(d->specular_map)
                                                                      : untextured,
            };
            /* [acct2-bro] 2026-11-28 bro1128 F5: the draw's own filter (ngl_vk.h filter) on its base texture, its
             * lightmap or second texture and its third; any other value leaves the sets as above */
            if (d->sampling_tag == NGL_VK_SAMPLING_TAG) {
                /* [rexglue-native thread2] 2026-12-01 weapon-p1: the draw's own sampling (ngl_vk.h sampling_tag),
                 * with its own addressing, for the field that fills each of sets 0 to 2 as chosen above */
                const auto sampled = [d](uint32_t texture, int field, int address_field, bool may_have_border,
                                         VkDescriptorSet own_set) {
                    return renderer.draw_sampling.set_for(texture, d->sampling[field], address_code(d, address_field),
                                                          may_have_border, own_set);
                };

                if (material.textured)
                    sets[0] = sampled(d->texture, NGL_VK_SAMPLING_AT_TEXTURE, NGL_VK_ADDRESS_AT_TEXTURE, true, sets[0]);
                if (material.mixed)
                    sets[1] = sampled(d->blend_texture, NGL_VK_SAMPLING_AT_BLEND_TEXTURE,
                                      NGL_VK_ADDRESS_AT_BLEND_TEXTURE, false, sets[1]);
                else if (material.shiny)
                    sets[1] = sampled(d->env_texture, NGL_VK_SAMPLING_AT_ENV_TEXTURE, NGL_VK_ADDRESS_AT_ENV_TEXTURE,
                                      false, sets[1]);
                else if (material.bumped)
                    sets[1] = sampled(d->normal_map, NGL_VK_SAMPLING_AT_NORMAL_MAP, NGL_VK_ADDRESS_AT_NORMAL_MAP,
                                      false, sets[1]);
                else if (material.lightmapped)
                    sets[1] = sampled(d->lightmap, NGL_VK_SAMPLING_AT_LIGHTMAP, NGL_VK_ADDRESS_AT_LIGHTMAP, false,
                                      sets[1]);
                if (material.has_blend_light)
                    sets[2] = sampled(d->blend_light, NGL_VK_SAMPLING_AT_BLEND_LIGHT, NGL_VK_ADDRESS_AT_BLEND_LIGHT,
                                      false, sets[2]);
                else if (material.shiny_masked)
                    sets[2] = sampled(d->env_mask, NGL_VK_SAMPLING_AT_ENV_MASK, NGL_VK_ADDRESS_AT_ENV_MASK, false,
                                      sets[2]);
                else if (material.specular || material.world_highlight_table)
                    sets[2] = sampled(d->specular_map, NGL_VK_SAMPLING_AT_SPECULAR_MAP, NGL_VK_ADDRESS_AT_SPECULAR_MAP,
                                      false, sets[2]);
            } else if (d->filter == NGL_VK_FILTER_POINT || d->filter == NGL_VK_FILTER_BILINEAR) {
                if (material.textured)
                    sets[0] = renderer.draw_filters.set_for(d->texture, d->filter);
                if (material.mixed)
                    sets[1] = renderer.draw_filters.set_for(d->blend_texture, d->filter);
                else if (!material.shiny && !material.bumped && material.lightmapped)
                    sets[1] = renderer.draw_filters.set_for(d->lightmap, d->filter);
                if (material.has_blend_light)
                    sets[2] = renderer.draw_filters.set_for(d->blend_light, d->filter);
            } else if ((d->address & 0xFFFF0000u) == NGL_VK_ADDRESS_TAG) {
                /* [acct2-bro] 2026-11-29 audit C11: the draw's own addressing (ngl_vk.h address), for the field
                 * that fills each of sets 0 to 2 as chosen above */
                const auto addressed = [d](uint32_t texture, int field, bool may_have_border, VkDescriptorSet own_set) {
                    return renderer.draw_addressing.set_for(texture, address_code(d, field), may_have_border, own_set);
                };

                if (material.textured)
                    sets[0] = addressed(d->texture, NGL_VK_ADDRESS_AT_TEXTURE, true, sets[0]);
                if (material.mixed)
                    sets[1] = addressed(d->blend_texture, NGL_VK_ADDRESS_AT_BLEND_TEXTURE, false, sets[1]);
                else if (material.shiny)
                    sets[1] = addressed(d->env_texture, NGL_VK_ADDRESS_AT_ENV_TEXTURE, false, sets[1]);
                else if (material.bumped)
                    sets[1] = addressed(d->normal_map, NGL_VK_ADDRESS_AT_NORMAL_MAP, false, sets[1]);
                else if (material.lightmapped)
                    sets[1] = addressed(d->lightmap, NGL_VK_ADDRESS_AT_LIGHTMAP, false, sets[1]);
                if (material.has_blend_light)
                    sets[2] = addressed(d->blend_light, NGL_VK_ADDRESS_AT_BLEND_LIGHT, false, sets[2]);
                else if (material.shiny_masked)
                    sets[2] = addressed(d->env_mask, NGL_VK_ADDRESS_AT_ENV_MASK, false, sets[2]);
                else if (material.specular || material.world_highlight_table)
                    sets[2] = addressed(d->specular_map, NGL_VK_ADDRESS_AT_SPECULAR_MAP, false, sets[2]);
            }
            const VkDescriptorSet special_sets[3] = { special_set_4(*d, material, untextured),
                                                      special_set_5(*d, material, untextured),
                                                      special_set_6(*d, material) };

            /* [acct2-bro] 2026-11-28 proven1128 (3): a second layer drawn in the multisampled first half, and left
             * out of the blended half that follows */
            int layer = part == 0 && !blended && vk.msaa_layers_drawn && msaa_layer_kind(d);
            /* oldclasses batch 11 (ngl_vk.h tail_draw): in the opaque part's tail pass only (with its opaque and
             * second-layer draws), and never in the blended half after it */
            const int tail_water = !blended && tail_pass && tail_water_kind(d);
            CamoPaint::Paint paint;     /* [camoconv-1221] */

            if (!blended && vk.tail_drawn && (d->tail_draw != 0) != (tail_pass != 0))
                continue;
            if (blended && vk.tail_drawn && tail_water_kind(d))
                continue;
            if (!renderer.meshes.has(d->mesh) ||
                ((d->alpha == NGL_VK_ALPHA_BLEND) != blended && !layer && !tail_water))
                continue;
            if (blended && vk.msaa_layers_drawn && msaa_layer_kind(d))
                continue;
            /* [rexglue-native] 2026-11-10: the effect layer's draws in part 3 only, the others never in it */
            if (vk.effect_live && blended && (part == 3) != (d->effect_layer != 0))
                continue;
            /* [rexglue-native-fx] 2026-11-11 fx1: the heat haze's mask draws in part 4 only, and nothing else there */
            if (heat_mask_draw(d) != (part == 4))                                      /* [rexglue-native-fx] */
                continue;                                                           /* [rexglue-native-fx] */
            /* [clock-effects-audit] 2026-12-22: one that adds to the mask without its pipeline isn't drawn */
            if (blended && d->blend == NGL_VK_BLEND_HEAT_MASK_ADD && !vk.mesh_heat_add_pipeline)
                continue;
            /* oldclasses batch 5: a product draw without its pipeline is not drawn (never as another blend) */
            if (blended && d->blend == NGL_VK_BLEND_PRODUCT && !vk.mesh_product_pipeline)
                continue;
            /* oldclasses batch 8: nor a depth-writing blended draw without its pipeline */
            if (blended && d->blend == NGL_VK_BLEND_ALPHA_DEPTH && !vk.mesh_blend_depth_pipeline)
                continue;
            /* oldclasses batch 9: nor one of cdSimpleAlpha's passes without its pipeline */
            if (blended && ((d->blend == NGL_VK_BLEND_DEPTH_ONLY && !vk.mesh_depth_only_pipeline) ||
                            (d->blend == NGL_VK_BLEND_ALPHA_BEHIND && !vk.mesh_alpha_behind_pipeline) ||
                            (d->blend == NGL_VK_BLEND_ADD_BEHIND && !vk.mesh_add_behind_pipeline) ||
                            (d->blend == NGL_VK_BLEND_SUBTRACT_BEHIND && !vk.mesh_subtract_behind_pipeline) ||
                            (d->blend == NGL_VK_BLEND_OPAQUE_DEPTH && !vk.mesh_opaque_depth_pipeline)))
                continue;
            if (blended) {      /* in the order given: an effect's blending can change from one draw to the next */
                VkPipeline wanted = d->blend == NGL_VK_BLEND_ADD ? vk.mesh_add_pipeline
                                  : d->blend == NGL_VK_BLEND_SUBTRACT ? vk.mesh_subtract_pipeline
                                  : d->blend == NGL_VK_BLEND_MULTIPLY ? vk.mesh_multiply_pipeline  /* [waw-decomp] */
                                  /* [rexglue-native stlo 2026-11-16] */
                                  : d->blend == NGL_VK_BLEND_DECAL && vk.mesh_decal_pipeline ? vk.mesh_decal_pipeline
                                  /* [rexglue-native stlo 2026-11-17] */
                                  : d->blend == NGL_VK_BLEND_DECAL_DEPTH && vk.mesh_decal_depth_pipeline
                                      ? vk.mesh_decal_depth_pipeline
                                  : d->blend == NGL_VK_BLEND_DECAL_DEPTH && vk.mesh_decal_pipeline  /* [rexglue-native stlo 2026-11-17] */
                                      ? vk.mesh_decal_pipeline
                                  /* [rexglue-native stlo 2026-11-16] */
                                  : d->blend == NGL_VK_BLEND_DECAL_ALPHA && vk.mesh_decal_alpha_pipeline
                                      ? vk.mesh_decal_alpha_pipeline
                                  : d->blend == NGL_VK_BLEND_MARK && vk.mesh_mark_pipeline  /* impactmark */
                                      ? vk.mesh_mark_pipeline
                                  /* oldclasses batch 5 (made: checked above) */
                                  : d->blend == NGL_VK_BLEND_PRODUCT ? vk.mesh_product_pipeline
                                  /* oldclasses batch 8 (made: checked above) */
                                  : d->blend == NGL_VK_BLEND_ALPHA_DEPTH ? vk.mesh_blend_depth_pipeline
                                  /* oldclasses batch 9 (made: checked above) */
                                  : d->blend == NGL_VK_BLEND_DEPTH_ONLY ? vk.mesh_depth_only_pipeline
                                  : d->blend == NGL_VK_BLEND_ALPHA_BEHIND ? vk.mesh_alpha_behind_pipeline
                                  : d->blend == NGL_VK_BLEND_ADD_BEHIND ? vk.mesh_add_behind_pipeline
                                  : d->blend == NGL_VK_BLEND_SUBTRACT_BEHIND ? vk.mesh_subtract_behind_pipeline
                                  : d->blend == NGL_VK_BLEND_OPAQUE_DEPTH ? vk.mesh_opaque_depth_pipeline
                                  /* [acct2-bro] 2026-11-22 defect E */
                                  : d->blend == NGL_VK_BLEND_PREMULTIPLIED && vk.mesh_premultiplied_pipeline
                                      ? vk.mesh_premultiplied_pipeline
                                                                      : vk.mesh_blend_pipeline;
                if (d->blend == NGL_VK_BLEND_HEAT_MASK)     /* [rexglue-native-fx] 2026-11-11 fx1 */
                    wanted = vk.mesh_heat_pipeline;                                 /* [rexglue-native-fx] */
                if (d->blend == NGL_VK_BLEND_HEAT_MASK_ADD)     /* [clock-effects-audit] 2026-12-22 */
                    wanted = vk.mesh_heat_add_pipeline;

                if (wanted != pipeline) {
                    pipeline = wanted;
                    vkCmdBindPipeline(renderer.commands.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
                    if (pipeline == vk.mesh_decal_pipeline || pipeline == vk.mesh_decal_alpha_pipeline ||  /* [rexglue-native stlo 2026-11-17] */
                        (pipeline == vk.mesh_decal_depth_pipeline && pipeline))  /* [rexglue-native stlo 2026-11-17] */
                        vkCmdSetDepthBias(renderer.commands.buffer(), vk.decal_depth_constant, 0.0f,
                                          vk.decal_depth_slope);
                    decal_slope_now = vk.decal_depth_slope;     /* [acct2-bro] 2026-11-28 bro1128 F4: as just set */
                    bound[0] = bound[1] = bound[2] = VK_NULL_HANDLE;
                    fabric_bound[0] = fabric_bound[1] = fabric_bound[2] = VK_NULL_HANDLE;
                }
                /* [acct2-bro] 2026-11-28 bro1128 F4: a decal draw's own slope (ngl_vk.h decal_slope); a draw
                 * without one asks for the slope just set, so nothing more is recorded for it */
                if (pipeline && (pipeline == vk.mesh_decal_pipeline || pipeline == vk.mesh_decal_alpha_pipeline ||
                                 pipeline == vk.mesh_decal_depth_pipeline)) {
                    const float slope = d->decal_slope_set == NGL_VK_DECAL_SLOPE_SET ? d->decal_slope
                                                                                      : vk.decal_depth_slope;

                    if (slope != decal_slope_now) {
                        vkCmdSetDepthBias(renderer.commands.buffer(), vk.decal_depth_constant, 0.0f, slope);
                        decal_slope_now = slope;
                    }
                }
            } else {    /* [acct2-bro] 2026-11-13 rn69a: an opaque draw drops the faces its game state drops */
                VkPipeline wanted = layer ? vk.layer_msaa_pipeline      /* [acct2-bro] 2026-11-28 proven1128 (3) */
                                  : tail_water ? tail_water_pipeline(d)  /* oldclasses batch 11 (made: checked) */
                                  : d->cull == NGL_VK_CULL_CW && vk.mesh_cull_pipeline[0] ? vk.mesh_cull_pipeline[0]
                                  : d->cull == NGL_VK_CULL_CCW && vk.mesh_cull_pipeline[1] ? vk.mesh_cull_pipeline[1]
                                                                                          : vk.mesh_pipeline;

                if (part != 3 && part != 4 && !layer && !tail_water)    /* [camoconv-1221]: a gun with a camo */
                    paint = renderer.camo_paint.paint_for(*d, vk.msaa_swapped != 0, vk.draw_light_data +
                                                          (size_t)i * DRAW_LIGHT_FLOATS + CamoPaint::FLOATS_AT);
                if (paint.pipeline)
                    wanted = paint.pipeline;
                if (wanted != pipeline) {
                    pipeline = wanted;
                    vkCmdBindPipeline(renderer.commands.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
                    bound[0] = bound[1] = bound[2] = VK_NULL_HANDLE;
                    fabric_bound[0] = fabric_bound[1] = fabric_bound[2] = VK_NULL_HANDLE;
                }
            }
            if (sets[0] != bound[0] || sets[1] != bound[1] || sets[2] != bound[2]) {
                vkCmdBindDescriptorSets(renderer.commands.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, vk.mesh_layout, 0,
                                        3, sets, 0, NULL);
                memcpy(bound, sets, sizeof bound);
            }
            /* [rexglue-native] 2026-11-09: sets 4 and 5 are always bound where the layout has them (mesh.frag declares
             * them); they change only around the uniforms' draws */
            if (renderer.material_kinds.fabric_sets() && memcmp(special_sets, fabric_bound, sizeof fabric_bound)) {
                vkCmdBindDescriptorSets(renderer.commands.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, vk.mesh_layout, 4,
                                        3, special_sets, 0, NULL);
                memcpy(fabric_bound, special_sets, sizeof fabric_bound);
            }
            /* [rexglue-native thread2] 2026-11-24 split: a shadowed draw reads its own view's map (its set: the map's
             * layer and uniform block; bindings 2 and 3 are the same in every map's set). A draw not shadowed keeps
             * the set bound (its shader reads none of the map). With map 0 alone, every shadowed draw's set is
             * shadow_set, the one bound above, so nothing is bound here and the commands are as before. The effect
             * layer's parts keep their own set (effect_shadow_set: map 0's, with the layer's depth). */
            if (part != 3 && part != 4 && sun_shadowed_now(d)) {
                VkDescriptorSet wanted = vk.shadow_sets[sun_map_of(d->sun_shadowed)];

                if (wanted != shadow_bound) {
                    vkCmdBindDescriptorSets(renderer.commands.buffer(), VK_PIPELINE_BIND_POINT_GRAPHICS, vk.mesh_layout,
                                            3, 1, &wanted, 0, NULL);
                    shadow_bound = wanted;
                }
            }
            {   /* [rexglue-native] 2026-11-09: split screen: this draw's part of the screen */
                VkRect2D wanted = draw_scissor(d);

                if (part == 3) {    /* [rexglue-native] 2026-11-10: the same part of the half-size layer */
                    uint32_t right = (uint32_t)wanted.offset.x + wanted.extent.width;
                    uint32_t bottom = (uint32_t)wanted.offset.y + wanted.extent.height;

                    wanted.offset.x /= 2;
                    wanted.offset.y /= 2;
                    wanted.extent.width = (right + 1u) / 2u - (uint32_t)wanted.offset.x;
                    wanted.extent.height = (bottom + 1u) / 2u - (uint32_t)wanted.offset.y;
                }
                if (part == 4) {    /* [rexglue-native-fx] 2026-11-11 fx1: the same for the heat mask */
                    uint32_t right = (uint32_t)wanted.offset.x + wanted.extent.width;      /* [rexglue-native-fx] */
                    uint32_t bottom = (uint32_t)wanted.offset.y + wanted.extent.height;    /* [rexglue-native-fx] */

                    wanted.offset.x /= 2;                                                   /* [rexglue-native-fx] */
                    wanted.offset.y /= 2;                                                   /* [rexglue-native-fx] */
                    wanted.extent.width = (right + 1u) / 2u - (uint32_t)wanted.offset.x;    /* [rexglue-native-fx] */
                    wanted.extent.height = (bottom + 1u) / 2u - (uint32_t)wanted.offset.y;  /* [rexglue-native-fx] */
                }
                if (memcmp(&wanted, &scissor, sizeof wanted)) {
                    vkCmdSetScissor(renderer.commands.buffer(), 0, 1, &wanted);
                    scissor = wanted;
                }
            }
            {   /* [acct2-bro] 2026-11-28 proven1128 (5): the world's depth floor (ngl_vk_set_world_depth_floor) */
                float wanted = d->world_band && vk.world_floor > 0.0f ? vk.world_floor : 0.0f;

                if (wanted != floor_now) {
                    VkViewport banded = vk.mesh_view;

                    banded.minDepth = wanted;
                    vkCmdSetViewport(renderer.commands.buffer(), 0, 1, &banded);
                    floor_now = wanted;
                }
            }
            if (paint.pipeline)     /* (after the mesh sets, whose binding could let go of a set above them) */
                renderer.camo_paint.bind_maps(paint);
            push_mesh_draw(d, mode);
            /* [rexglue-native thread2] 2026-12-01 drawcut v4: the draw's slot number (i + 1) rides in as the instance
             * number, a whole word; the tint, the shading, whether to sample the texture and the alpha test (which
             * rode in here before) are in the slot (put_tint, the same word), which mesh.vert reads */
            renderer.meshes.draw(*d, i + 1u);
            if (layer)          /* [acct2-bro] 2026-11-28 proven1128 (3) */
                vk.msaa_layers_now++;
            if (tail_pass)      /* oldclasses batch 11 */
                vk.tail_now++;
        }
    }
    if (memcmp(&scissor, &whole, sizeof whole))
        vkCmdSetScissor(renderer.commands.buffer(), 0, 1,
                        &whole);  /* [rexglue-native] what comes after: the whole target */
    if (floor_now != 0.0f)      /* [acct2-bro] 2026-11-28 proven1128 (5): what comes after: the meshes' viewport */
        vkCmdSetViewport(renderer.commands.buffer(), 0, 1, &vk.mesh_view);
    if (part == 0) {
        if (vk.msaa_swapped) {  /* [acct2-bro] 2026-11-22 rn113c: with MSAA, after the resolve (msaa_resolve_depth) */
            if (grass_twin_draws())     /* [thread2] tr7 F1: x246's stage 4, the twin here */
                draw_grass_floored(NULL);
            return;
        }
        draw_grass_floored(NULL);   /* the pass ends after it: nothing to bind again (proven1128 (5): the floor) */
        return;
    }
    /* [rexglue-native] 2026-11-10: with the effect layer in use, part 3 follows part 1 and needs the frame's draws
     * still (the first build let them go here: the layer stayed empty and the smoke, dust and fire were gone) */
    if (part == 1 && vk.effect_live)
        return;
    if (part == 3 && vk.heat_live)  /* [rexglue-native-fx] 2026-11-11 fx1: part 4 follows and needs them too */
        return;
    vk.draw_count = 0;      /* a frame's meshes are drawn once, with that frame's shadow */
    renderer.frame_corners.meshes_drawn();
    vk.shadow_on = 0;
    vk.msaa_layer_count = vk.msaa_layers_now;  /* [acct2-bro] 2026-11-28 proven1128 (3): the frame's, for the log */
    vk.msaa_layers_now = 0;
    vk.msaa_layers_drawn = 0;
    vk.tail_count = vk.tail_now;    /* oldclasses batch 11: the frame's, for the log */
    vk.tail_now = 0;
    vk.tail_drawn = 0;
}
