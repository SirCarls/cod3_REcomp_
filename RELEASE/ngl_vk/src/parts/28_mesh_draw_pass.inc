/* Part of ngl_vk.c (included there, in order; lines 7331-7793 of the one-file version): drawing the frame's meshes. */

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

static void draw_meshes(int part)
{
    VkDeviceSize no_offset = 0;
    float floor_now = 0.0f;     /* [acct2-bro] 2026-11-28 proven1128 (5): the depth floor the viewport has now */
    VkDescriptorSet bound[3] = { VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE };
    /* [rexglue-native] 2026-11-09: sets 4 and 5, the fabric's mask and swatch (any texture for the other draws); rn34:
     * set 6, the gun metal's cube (the empty cube for the other draws) */
    VkDescriptorSet fabric_bound[3] = { VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE };
    VkDescriptorSet untextured = vk.texture_count ? vk.textures[1].set : vk.set;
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
    vkCmdBindVertexBuffers(vk.commands, 0, 1, &vk.mesh_corners, &no_offset);
    vkCmdBindIndexBuffer(vk.commands, vk.mesh_indices, 0, VK_INDEX_TYPE_UINT16);
    vkCmdBindDescriptorSets(vk.commands, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.mesh_layout, 3, 1,
                            part == 3 ? &vk.effect_shadow_set : &vk.shadow_set, 0, NULL);
    /* [rexglue-native-fx] 2026-11-11 fx1: part 4 is the heat haze's mask draws (NGL_VK_BLEND_HEAT_MASK), into
     * heat_mask: the layer's size and depth, as part 3 */
    if (part == 4) {                                                                /* [rexglue-native-fx] */
        whole.extent.width = vk.effect_width;                                       /* [rexglue-native-fx] */
        whole.extent.height = vk.effect_height;                                     /* [rexglue-native-fx] */
        scissor = whole;                                                            /* [rexglue-native-fx] */
        vkCmdBindDescriptorSets(vk.commands, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.mesh_layout, 3, 1,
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
            vkCmdSetScissor(vk.commands, 0, 1, &whole);     /* [rexglue-native] the grass on the whole target */
            scissor = whole;
        }
        /* the grass after the opaque meshes, own buffers and sets ([acct2-bro] 2026-11-28 proven1128 (5): with the
         * world's depth floor) */
        if (blended && part == 2 && draw_grass_floored(&floor_now)) {
            vkCmdBindVertexBuffers(vk.commands, 0, 1, &vk.mesh_corners, &no_offset);
            vkCmdBindIndexBuffer(vk.commands, vk.mesh_indices, 0, VK_INDEX_TYPE_UINT16);
            vkCmdBindDescriptorSets(vk.commands, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.mesh_layout, 3, 1,
                                    &vk.shadow_set, 0, NULL);
            shadow_bound = vk.shadow_set;   /* [rexglue-native thread2] 2026-11-24 split */
            bound[0] = bound[1] = bound[2] = VK_NULL_HANDLE;
            fabric_bound[0] = fabric_bound[1] = fabric_bound[2] = VK_NULL_HANDLE;
        }
        vkCmdBindPipeline(vk.commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
        /* oldclasses batch 11: the opaque part twice when the tail is drawn: its other draws, then the tail's */
        for (int tail_pass = 0; tail_pass < (!blended && vk.tail_drawn ? 2 : 1); tail_pass++)
        for (uint32_t i = 0; i < vk.draw_count; i++) {
            const struct ngl_vk_mesh_draw *d = &vk.draws[i];
            int textured = d->texture && d->texture <= vk.texture_count;
            int lightmapped = d->lightmap && d->lightmap <= vk.texture_count;
            int mixed = textured && d->blend_texture && d->blend_texture <= vk.texture_count;
            uint32_t shading = d->shading == NGL_VK_SHADE_LIGHTMAP && !lightmapped ? NGL_VK_SHADE_LIGHT
                                                                                    : d->shading & 3u;
            /* a shiny surface: its environment map where the lightmap goes (set 1), its mask in set 2 */
            int env = textured && !mixed && shading != NGL_VK_SHADE_LIGHTMAP && d->env_texture &&
                      d->env_texture <= vk.texture_count;
            int env_masked = env && d->env_mask && d->env_mask <= vk.texture_count;
            int third = !env && d->blend_light && d->blend_light <= vk.texture_count;
            /* a per-pixel lit model: its normal map in set 1, its specular map in set 2 */
            int bumped = textured && !mixed && !env && shading == NGL_VK_SHADE_LIGHT && d->lit && d->normal_map &&
                         d->normal_map <= vk.texture_count;
            int specular = bumped && !third && d->specular_map && d->specular_map <= vk.texture_count;
            uint32_t mode = (mixed ? MESH_MODE_MIX : 0u) | (third ? MESH_MODE_THIRD : 0u) |
                            (env ? MESH_MODE_SHINY : 0u) | (env_masked ? MESH_MODE_MASKED : 0u) |
                            (mixed && d->blend_by_alpha ? MESH_MODE_BY_ALPHA : 0u) |
                            /* [acct2-bro] 2026-11-22 rn111: a shiny draw with its own strength and tint
                             * (env_scaled_draw) carries the mix's by-alpha bit too: shiny is never mixed, so no draw
                             * had the pair, and mesh.frag reads the slot's last vec4 on that pair alone */
                            (env && env_scaled_draw(d) ? MESH_MODE_BY_ALPHA : 0u) |
                            (bumped ? MESH_MODE_BUMPED : 0u) | (specular ? MESH_MODE_SPECULAR : 0u) |
                            (shading == NGL_VK_SHADE_LIGHTMAP && !mixed && d->lit && d->lightmap_scale > 0.0f
                                 ? MESH_MODE_LIGHTMAP_SUN : 0u);
            VkDescriptorSet sets[3] = {
                textured ? vk.textures[d->texture].set : untextured,
                mixed ? vk.textures[d->blend_texture].set
                      : env ? vk.textures[d->env_texture].set
                            : bumped ? vk.textures[d->normal_map].set
                                     : lightmapped ? vk.textures[d->lightmap].set : untextured,
                third ? vk.textures[d->blend_light].set
                      : env_masked ? vk.textures[d->env_mask].set
                                   : specular ? vk.textures[d->specular_map].set
                                   /* [waw-decomp] a world surface with a highlights' lookup: its specular map */
                                   : world_lookup_draw(d) ? vk.textures[d->specular_map].set : untextured,
            };
            /* [acct2-bro] 2026-11-28 bro1128 F5: the draw's own filter (ngl_vk.h filter) on its base texture, its
             * lightmap or second texture and its third; any other value leaves the sets as above */
            if (d->sampling_tag == NGL_VK_SAMPLING_TAG) {
                /* [rexglue-native thread2] 2026-12-01 weapon-p1: the draw's own sampling (ngl_vk.h sampling_tag),
                 * with its own addressing, for the field that fills each of sets 0 to 2 as chosen above */
                if (textured)
                    sets[0] = sampled_set(d->texture, d->sampling[NGL_VK_SAMPLING_AT_TEXTURE],
                                          address_code(d, NGL_VK_ADDRESS_AT_TEXTURE), 1, sets[0]);
                if (mixed)
                    sets[1] = sampled_set(d->blend_texture, d->sampling[NGL_VK_SAMPLING_AT_BLEND_TEXTURE],
                                          address_code(d, NGL_VK_ADDRESS_AT_BLEND_TEXTURE), 0, sets[1]);
                else if (env)
                    sets[1] = sampled_set(d->env_texture, d->sampling[NGL_VK_SAMPLING_AT_ENV_TEXTURE],
                                          address_code(d, NGL_VK_ADDRESS_AT_ENV_TEXTURE), 0, sets[1]);
                else if (bumped)
                    sets[1] = sampled_set(d->normal_map, d->sampling[NGL_VK_SAMPLING_AT_NORMAL_MAP],
                                          address_code(d, NGL_VK_ADDRESS_AT_NORMAL_MAP), 0, sets[1]);
                else if (lightmapped)
                    sets[1] = sampled_set(d->lightmap, d->sampling[NGL_VK_SAMPLING_AT_LIGHTMAP],
                                          address_code(d, NGL_VK_ADDRESS_AT_LIGHTMAP), 0, sets[1]);
                if (third)
                    sets[2] = sampled_set(d->blend_light, d->sampling[NGL_VK_SAMPLING_AT_BLEND_LIGHT],
                                          address_code(d, NGL_VK_ADDRESS_AT_BLEND_LIGHT), 0, sets[2]);
                else if (env_masked)
                    sets[2] = sampled_set(d->env_mask, d->sampling[NGL_VK_SAMPLING_AT_ENV_MASK],
                                          address_code(d, NGL_VK_ADDRESS_AT_ENV_MASK), 0, sets[2]);
                else if (specular || world_lookup_draw(d))
                    sets[2] = sampled_set(d->specular_map, d->sampling[NGL_VK_SAMPLING_AT_SPECULAR_MAP],
                                          address_code(d, NGL_VK_ADDRESS_AT_SPECULAR_MAP), 0, sets[2]);
            } else if (d->filter == NGL_VK_FILTER_POINT || d->filter == NGL_VK_FILTER_BILINEAR) {
                if (textured)
                    sets[0] = filtered_set(d->texture, d->filter);
                if (mixed)
                    sets[1] = filtered_set(d->blend_texture, d->filter);
                else if (!env && !bumped && lightmapped)
                    sets[1] = filtered_set(d->lightmap, d->filter);
                if (third)
                    sets[2] = filtered_set(d->blend_light, d->filter);
            } else if ((d->address & 0xFFFF0000u) == NGL_VK_ADDRESS_TAG) {
                /* [acct2-bro] 2026-11-29 audit C11: the draw's own addressing (ngl_vk.h address), for the field
                 * that fills each of sets 0 to 2 as chosen above */
                if (textured)
                    sets[0] = addressed_set(d->texture, address_code(d, NGL_VK_ADDRESS_AT_TEXTURE), 1, sets[0]);
                if (mixed)
                    sets[1] = addressed_set(d->blend_texture, address_code(d, NGL_VK_ADDRESS_AT_BLEND_TEXTURE), 0,
                                            sets[1]);
                else if (env)
                    sets[1] = addressed_set(d->env_texture, address_code(d, NGL_VK_ADDRESS_AT_ENV_TEXTURE), 0,
                                            sets[1]);
                else if (bumped)
                    sets[1] = addressed_set(d->normal_map, address_code(d, NGL_VK_ADDRESS_AT_NORMAL_MAP), 0, sets[1]);
                else if (lightmapped)
                    sets[1] = addressed_set(d->lightmap, address_code(d, NGL_VK_ADDRESS_AT_LIGHTMAP), 0, sets[1]);
                if (third)
                    sets[2] = addressed_set(d->blend_light, address_code(d, NGL_VK_ADDRESS_AT_BLEND_LIGHT), 0,
                                            sets[2]);
                else if (env_masked)
                    sets[2] = addressed_set(d->env_mask, address_code(d, NGL_VK_ADDRESS_AT_ENV_MASK), 0, sets[2]);
                else if (specular || world_lookup_draw(d))
                    sets[2] = addressed_set(d->specular_map, address_code(d, NGL_VK_ADDRESS_AT_SPECULAR_MAP), 0,
                                            sets[2]);
            }
            int fabric = fabric_draw(d);    /* [rexglue-native] the uniforms: the mask in set 4, the swatch in set 5 */
            int skin = fabric && skin_draw(d);  /* rn32: the soldiers' skin: nothing in set 4 (rn40x: or the woven
                                                 * swatch, skin_woven), the noise swatch in 5 */
            /* rn34: the gun metal: its scratch map (when it has one) in set 4, nothing in 5, its cube in 6 */
            int metal = fabric && !skin && metal_draw(d);
            /* rn36: the vehicles' detail-mapped metal: nothing in set 4, the detail map in set 5 */
            int detail = fabric && !skin && !metal && detail_draw(d);
            /* rn39: the bumped vehicle parts: nothing in sets 4 and 5 */
            int vehicle = fabric && !skin && !metal && !detail && vehicle_draw(d);
            /* rn40: the glass: nothing in sets 4 and 5, its cube in 6 */
            int lens = !fabric && lens_draw(d);
            int water = !fabric && !lens && water_draw(d);  /* [waw-decomp] the water: its cube in set 6 too */
            /* [waw-decomp] a model with a highlights' lookup: the lookup in set 4 */
            int lookup = !fabric && !lens && !water && lookup_draw(d);
            /* [waw-decomp] a model lit by Call of Duty 2's light grid: the weights' cube in set 6 */
            int grid = !fabric && !lens && !water && grid_draw(d);
            /* [waw-decomp] a draw that adds a detail map to its color map: the map in set 5 */
            int detail_add = !fabric && !lens && !water && detail_add_draw(d);
            /* [waw-decomp] a world surface with a highlights' lookup: the lookup in set 4 too */
            int world_lookup = !fabric && !lens && !water && world_lookup_draw(d);
            /* [waw-decomp] 2026-11-11: a world surface drawn by its normal map: the map in set 4 (in the lookup's
             * place), its tables' cube in set 6 when it has a highlight */
            int world_normal = !fabric && !lens && !water && world_normal_draw(d);
            /* [acct2-bro] 2026-11-12: Call of Duty 3's bumped world with a detail normal map: the map in set 5 */
            int world_bump_detail = world_normal && world_bump_detail_draw(d);
            VkDescriptorSet fabric_textures[3] = {
                world_normal ? vk.textures[d->world_normal_map].set              /* [waw-decomp] 2026-11-11 */
                : lookup || world_lookup ? vk.textures[d->specular_lookup].set   /* [waw-decomp] */
                : metal ? (metal_scratched(d) ? vk.textures[d->metal_scratch].set : untextured)
                      : vehicle && overlay_draw(d) ? vk.textures[d->overlay_map].set  /* [rexglue-native] rn46m */
                      : fabric && !skin && !detail && !vehicle ? vk.textures[d->fabric_mask].set
                      : skin && skin_woven(d)                  ? vk.textures[d->skin_swatch].set  /* rn40x */
                      /* [acct2-bro] 2026-11-22 defect E: the scopes' glass's tint map (ngl_vk.h lens_tint_map) */
                      : lens && d->lens_opaque == 2 && d->lens_tint_map && d->lens_tint_map <= vk.texture_count
                          ? vk.textures[d->lens_tint_map].set
                                                               : untextured,
                metal || vehicle ? untextured
                      : skin ? vk.textures[d->noise_swatch].set
                             : detail ? vk.textures[d->detail_map].set
                                      : fabric ? vk.textures[d->normal_swatch].set
                                      : detail_add ? vk.textures[d->detail_add_map].set     /* [waw-decomp] */
                                      /* [acct2-bro] 2026-11-12: or Call of Duty 3's world's detail normal map */
                                      : world_bump_detail ? vk.textures[d->world_detail_normal_map].set
                                                          : untextured,
                metal ? vk.textures[d->metal_cube].set : lens ? vk.textures[d->lens_cube].set
                      : water ? vk.textures[d->water_cube].set                       /* [waw-decomp] water */
                      : grid ? vk.textures[d->grid_cube].set                         /* [waw-decomp] the grid */
                      : world_normal && world_lookup ? vk.textures[d->world_tables].set /* [waw-decomp] 2026-11-11 */
                                                     : vk.empty_cube_set,
            };

            /* [acct2-bro] 2026-11-28 proven1128 (3): a second layer drawn in the multisampled first half, and left
             * out of the blended half that follows */
            int layer = part == 0 && !blended && vk.msaa_layers_drawn && msaa_layer_kind(d);
            /* oldclasses batch 11 (ngl_vk.h tail_draw): in the opaque part's tail pass only (with its opaque and
             * second-layer draws), and never in the blended half after it */
            const int tail_water = !blended && tail_pass && tail_water_kind(d);

            if (!blended && vk.tail_drawn && (d->tail_draw != 0) != (tail_pass != 0))
                continue;
            if (blended && vk.tail_drawn && tail_water_kind(d))
                continue;
            if (!d->mesh || d->mesh > vk.mesh_count ||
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
                    vkCmdBindPipeline(vk.commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
                    if (pipeline == vk.mesh_decal_pipeline || pipeline == vk.mesh_decal_alpha_pipeline ||  /* [rexglue-native stlo 2026-11-17] */
                        (pipeline == vk.mesh_decal_depth_pipeline && pipeline))  /* [rexglue-native stlo 2026-11-17] */
                        vkCmdSetDepthBias(vk.commands, vk.decal_depth_constant, 0.0f, vk.decal_depth_slope);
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
                        vkCmdSetDepthBias(vk.commands, vk.decal_depth_constant, 0.0f, slope);
                        decal_slope_now = slope;
                    }
                }
            } else {    /* [acct2-bro] 2026-11-13 rn69a: an opaque draw drops the faces its game state drops */
                VkPipeline wanted = layer ? vk.layer_msaa_pipeline      /* [acct2-bro] 2026-11-28 proven1128 (3) */
                                  : tail_water ? tail_water_pipeline(d)  /* oldclasses batch 11 (made: checked) */
                                  : d->cull == NGL_VK_CULL_CW && vk.mesh_cull_pipeline[0] ? vk.mesh_cull_pipeline[0]
                                  : d->cull == NGL_VK_CULL_CCW && vk.mesh_cull_pipeline[1] ? vk.mesh_cull_pipeline[1]
                                                                                          : vk.mesh_pipeline;

                if (wanted != pipeline) {
                    pipeline = wanted;
                    vkCmdBindPipeline(vk.commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
                    bound[0] = bound[1] = bound[2] = VK_NULL_HANDLE;
                    fabric_bound[0] = fabric_bound[1] = fabric_bound[2] = VK_NULL_HANDLE;
                }
            }
            if (sets[0] != bound[0] || sets[1] != bound[1] || sets[2] != bound[2]) {
                vkCmdBindDescriptorSets(vk.commands, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.mesh_layout, 0, 3, sets, 0,
                                        NULL);
                memcpy(bound, sets, sizeof bound);
            }
            /* [rexglue-native] 2026-11-09: sets 4 and 5 are always bound where the layout has them (mesh.frag declares
             * them); they change only around the uniforms' draws */
            if (vk.fabric_sets && (fabric_textures[0] != fabric_bound[0] || fabric_textures[1] != fabric_bound[1] ||
                                   fabric_textures[2] != fabric_bound[2])) {
                vkCmdBindDescriptorSets(vk.commands, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.mesh_layout, 4, 3,
                                        fabric_textures, 0, NULL);
                memcpy(fabric_bound, fabric_textures, sizeof fabric_bound);
            }
            /* [rexglue-native thread2] 2026-11-24 split: a shadowed draw reads its own view's map (its set: the map's
             * layer and uniform block; bindings 2 and 3 are the same in every map's set). A draw not shadowed keeps
             * the set bound (its shader reads none of the map). With map 0 alone, every shadowed draw's set is
             * shadow_set, the one bound above, so nothing is bound here and the commands are as before. The effect
             * layer's parts keep their own set (effect_shadow_set: map 0's, with the layer's depth). */
            if (part != 3 && part != 4 && sun_shadowed_now(d)) {
                VkDescriptorSet wanted = vk.shadow_sets[sun_map_of(d->sun_shadowed)];

                if (wanted != shadow_bound) {
                    vkCmdBindDescriptorSets(vk.commands, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.mesh_layout, 3, 1,
                                            &wanted, 0, NULL);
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
                    vkCmdSetScissor(vk.commands, 0, 1, &wanted);
                    scissor = wanted;
                }
            }
            {   /* [acct2-bro] 2026-11-28 proven1128 (5): the world's depth floor (ngl_vk_set_world_depth_floor) */
                float wanted = d->world_band && vk.world_floor > 0.0f ? vk.world_floor : 0.0f;

                if (wanted != floor_now) {
                    VkViewport banded = vk.mesh_view;

                    banded.minDepth = wanted;
                    vkCmdSetViewport(vk.commands, 0, 1, &banded);
                    floor_now = wanted;
                }
            }
            push_mesh_draw(d, mode);
            /* [rexglue-native thread2] 2026-12-01 drawcut v4: the draw's slot number (i + 1) rides in as the instance
             * number, a whole word; the tint, the shading, whether to sample the texture and the alpha test (which
             * rode in here before) are in the slot (put_tint, the same word), which mesh.vert reads */
            vkCmdDrawIndexed(vk.commands,
                             d->index_count && d->index_count < vk.meshes[d->mesh].index_count
                                 ? d->index_count : vk.meshes[d->mesh].index_count,
                             1, vk.meshes[d->mesh].first_index,
                             (int32_t)(d->corners ? d->corners - 1u : vk.meshes[d->mesh].first_corner), i + 1u);
            /* [acct2-bro] 2026-11-22 Camo lane: its camo over it (draw_camo); the picture's opaque draws only */
            if (!blended && part != 3 && part != 4 && d->camo_texture && !layer && !tail_water)
                draw_camo(d, &pipeline, bound);
            if (layer)          /* [acct2-bro] 2026-11-28 proven1128 (3) */
                vk.msaa_layers_now++;
            if (tail_pass)      /* oldclasses batch 11 */
                vk.tail_now++;
        }
    }
    if (memcmp(&scissor, &whole, sizeof whole))
        vkCmdSetScissor(vk.commands, 0, 1, &whole);    /* [rexglue-native] what comes after: the whole target */
    if (floor_now != 0.0f)      /* [acct2-bro] 2026-11-28 proven1128 (5): what comes after: the meshes' viewport */
        vkCmdSetViewport(vk.commands, 0, 1, &vk.mesh_view);
    if (part == 0) {
        if (vk.msaa_swapped) {  /* [acct2-bro] 2026-11-22 rn113c: with MSAA, after the resolve (msaa_resolve_depth) */
            if (f1_grass_in_samples())     /* [thread2] tr7 F1: x246's stage 4, the twin here */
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
    vk.frame_corners_used = 0;
    vk.shadow_on = 0;
    vk.msaa_layer_count = vk.msaa_layers_now;  /* [acct2-bro] 2026-11-28 proven1128 (3): the frame's, for the log */
    vk.msaa_layers_now = 0;
    vk.msaa_layers_drawn = 0;
    vk.tail_count = vk.tail_now;    /* oldclasses batch 11: the frame's, for the log */
    vk.tail_now = 0;
    vk.tail_drawn = 0;
}
