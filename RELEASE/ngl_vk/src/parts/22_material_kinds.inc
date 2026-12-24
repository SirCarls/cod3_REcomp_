/* Part of ngl_vk.c (included there, in order; lines 5208-5382 of the one-file version): questions about one draw: is it skin, metal, water, glass and so on. */

/* [clock-effects-audit] 2026-12-22: whether a draw goes into the heat haze's mask instead of the picture (ngl_vk.h
 * NGL_VK_BLEND_HEAT_MASK and NGL_VK_BLEND_HEAT_MASK_ADD) */
static int heat_mask_draw(const struct ngl_vk_mesh_draw *d)
{
    return d->blend == NGL_VK_BLEND_HEAT_MASK || d->blend == NGL_VK_BLEND_HEAT_MASK_ADD;
}

/* rn32: whether a draw is drawn as the soldiers' skin (ngl_vk.h noise_swatch): no fabric mask, a noise swatch that is
 * a texture */
static int skin_draw(const struct ngl_vk_mesh_draw *d)
{
    return !d->fabric_mask && d->noise_swatch && d->noise_swatch <= vk.texture_count && !vk.textures[d->noise_swatch].cube;
}

/* [rexglue-native] 2026-11-10 rn40x: whether a skin draw also folds a woven swatch into its normal (ngl_vk.h
 * skin_swatch: ADC02DCE4FDC9253's helmets and bodies), a texture that isn't a cube, with a repeat */
static int skin_woven(const struct ngl_vk_mesh_draw *d)
{
    return skin_draw(d) && d->skin_swatch && d->skin_swatch <= vk.texture_count &&
           !vk.textures[d->skin_swatch].cube && d->skin_swatch_repeat > 0.0f;
}

/* [rexglue-native] 2026-11-09 rn34: whether a draw is drawn as the gun metal (ngl_vk.h metal_cube): no fabric mask or
 * noise swatch, a cube that is one */
static int metal_draw(const struct ngl_vk_mesh_draw *d)
{
    return !d->fabric_mask && !d->noise_swatch && d->metal_cube && d->metal_cube <= vk.texture_count &&
           vk.textures[d->metal_cube].cube;
}

/* [rexglue-native] 2026-11-09 rn36: whether a draw is drawn as the vehicles' detail-mapped metal (ngl_vk.h detail_map):
 * no fabric mask, noise swatch or cube, a detail map that is a 2D texture */
static int detail_draw(const struct ngl_vk_mesh_draw *d)
{
    return !d->fabric_mask && !d->noise_swatch && !d->metal_cube && d->detail_map &&
           d->detail_map <= vk.texture_count && !vk.textures[d->detail_map].cube;
}

/* [rexglue-native] 2026-11-10 rn39: whether a draw is drawn as the bumped vehicle parts (ngl_vk.h vehicle_bumped): no
 * fabric mask, noise swatch, cube or detail map */
static int vehicle_draw(const struct ngl_vk_mesh_draw *d)
{
    return !d->fabric_mask && !d->noise_swatch && !d->metal_cube && !d->detail_map && d->vehicle_bumped;
}

/* [rexglue-native] 2026-11-10 rn46m: whether a bumped vehicle part's draw has the props' overlay (ngl_vk.h
 * overlay_map): the map in set 4, its numbers at METAL_FLOATS_AT + 1, + 2 and the next vec4 */
static int overlay_draw(const struct ngl_vk_mesh_draw *d)
{
    return vehicle_draw(d) && d->overlay_map && d->overlay_map <= vk.texture_count &&
           !vk.textures[d->overlay_map].cube && d->overlay_scale > 0.0f;
}

/* [rexglue-native] 2026-11-10 rn40: whether a draw is drawn as glass with an environment cube (ngl_vk.h lens_cube): a
 * color map and a cube that is one, lit by the scene's lights, no normal map, environment map or second texture, on a
 * device that binds the fabric's sets (set 6 holds the cube) */
static int lens_draw(const struct ngl_vk_mesh_draw *d)
{
    return vk.fabric_sets && d->lens_cube && d->lens_cube <= vk.texture_count && vk.textures[d->lens_cube].cube &&
           d->texture && d->texture <= vk.texture_count && !d->blend_texture && !d->env_texture && !d->normal_map &&
           d->lit && d->shading == NGL_VK_SHADE_LIGHT;
}

/* [waw-decomp] 2026-11-10: whether a draw is drawn as Call of Duty 2's water (ngl_vk.h water_cube): a height map and a
 * cube that is one, no second texture, environment map, normal map or other cube, on a device that binds the fabric's
 * sets (set 6 holds the cube) */
static int water_draw(const struct ngl_vk_mesh_draw *d)
{
    return vk.fabric_sets && d->water_cube && d->water_cube <= vk.texture_count && vk.textures[d->water_cube].cube &&
           d->texture && d->texture <= vk.texture_count && !d->blend_texture && !d->env_texture && !d->normal_map &&
           !d->metal_cube && !d->lens_cube;
}

/* [waw-decomp] 2026-11-10: whether a draw adds a detail map to its color map (ngl_vk.h detail_add_map): a 2D texture,
 * on a device that binds the fabric's sets (set 5 holds the map) */
static int detail_add_draw(const struct ngl_vk_mesh_draw *d)
{
    return vk.fabric_sets && d->detail_add_map && d->detail_add_map <= vk.texture_count &&
           !vk.textures[d->detail_add_map].cube;
}

/* [waw-decomp] 2026-11-10: whether a draw's light is Call of Duty 2's light grid (ngl_vk.h grid_cube): a cube that
 * is one, no other cube, on a device that binds the fabric's sets (set 6 holds the cube) */
static int grid_draw(const struct ngl_vk_mesh_draw *d)
{
    return vk.fabric_sets && d->grid_cube && d->grid_cube <= vk.texture_count && vk.textures[d->grid_cube].cube &&
           !d->metal_cube && !d->lens_cube && !d->water_cube;
}

/* rn34: whether a draw's metal_scratch is a 2D texture it can sample */
static int metal_scratched(const struct ngl_vk_mesh_draw *d)
{
    return d->metal_scratch && d->metal_scratch <= vk.texture_count && !vk.textures[d->metal_scratch].cube;
}

/* [rexglue-native] 2026-11-09: whether a draw is drawn as the uniforms' fabric (ngl_vk.h fabric_mask): a bumped draw
 * with a specular map (draw_meshes' bumped and specular, the same tests) whose mask and swatch are textures, on a
 * device with the fabric's sets. rn32: or as the soldiers' skin (skin_draw), which takes the same sets and slot; rn34:
 * or as the gun metal (metal_draw), the same and set 6; rn36: or as the vehicles' detail-mapped metal (detail_draw);
 * rn39: or as the bumped vehicle parts (vehicle_draw), the slot alone. */
static int fabric_draw(const struct ngl_vk_mesh_draw *d)
{
    int textured = d->texture && d->texture <= vk.texture_count;
    int lightmapped = d->lightmap && d->lightmap <= vk.texture_count;
    int mixed = textured && d->blend_texture && d->blend_texture <= vk.texture_count;
    uint32_t shading = d->shading == NGL_VK_SHADE_LIGHTMAP && !lightmapped ? NGL_VK_SHADE_LIGHT : d->shading & 3u;
    int env = textured && !mixed && shading != NGL_VK_SHADE_LIGHTMAP && d->env_texture &&
              d->env_texture <= vk.texture_count;
    int third = !env && d->blend_light && d->blend_light <= vk.texture_count;
    int bumped = textured && !mixed && !env && shading == NGL_VK_SHADE_LIGHT && d->lit && d->normal_map &&
                 d->normal_map <= vk.texture_count;
    int specular = bumped && !third && d->specular_map && d->specular_map <= vk.texture_count;

    return vk.fabric_sets && specular &&
           ((d->fabric_mask && d->fabric_mask <= vk.texture_count && d->normal_swatch &&
             d->normal_swatch <= vk.texture_count) || skin_draw(d) || metal_draw(d) || detail_draw(d) ||
            vehicle_draw(d));
}

/* [waw-decomp] 2026-11-10: whether a draw is drawn as one of Call of Duty 2's models with a highlights' lookup
 * (ngl_vk.h specular_lookup): bumped and specular as draw_meshes tests them, its lookup a texture, and none of the
 * fabric's kinds, on a device that binds the fabric's sets (set 4 holds the lookup) */
static int lookup_draw(const struct ngl_vk_mesh_draw *d)
{
    return vk.fabric_sets && d->specular_lookup && d->specular_lookup <= vk.texture_count &&
           !vk.textures[d->specular_lookup].cube && d->texture && d->texture <= vk.texture_count &&
           !d->blend_texture && !d->env_texture && !d->blend_light && d->lit && d->shading == NGL_VK_SHADE_LIGHT &&
           d->normal_map && d->normal_map <= vk.texture_count && d->specular_map &&
           d->specular_map <= vk.texture_count && !fabric_draw(d);
}

/* [waw-decomp] 2026-11-10: whether a draw is one of Call of Duty 2's world surfaces with a highlights' lookup (ngl_vk.h
 * specular_lookup, its second half): lightmapped with a sun (lightmap_scale), its specular map and its lookup both
 * textures, no second texture, and none of the fabric's or the water's kinds, on a device that binds the fabric's
 * sets (set 4 holds the lookup; the specular map goes to set 2) */
static int world_lookup_draw(const struct ngl_vk_mesh_draw *d)
{
    return vk.fabric_sets && d->specular_lookup && d->specular_lookup <= vk.texture_count &&
           !vk.textures[d->specular_lookup].cube && d->texture && d->texture <= vk.texture_count &&
           d->lightmap && d->lightmap <= vk.texture_count && !d->blend_texture && !d->blend_light && d->lit &&
           (d->shading & 3u) == NGL_VK_SHADE_LIGHTMAP && d->lightmap_scale > 0.0f && d->specular_map &&
           d->specular_map <= vk.texture_count && !fabric_draw(d) && !water_draw(d);
}

/* [waw-decomp] 2026-11-11: whether a draw is one of Call of Duty 2's world surfaces drawn by its normal map (ngl_vk.h
 * world_normal_map): lightmapped with a sun as a world surface with a lookup is, its normal map a 2D texture (set 4),
 * and, when it has a highlights' lookup too, its tables a cube (set 6: the lookup can't stay in set 4) */
static int world_normal_draw(const struct ngl_vk_mesh_draw *d)
{
    int tables = d->world_tables && d->world_tables <= vk.texture_count && vk.textures[d->world_tables].cube;

    return vk.fabric_sets && d->world_normal_map && d->world_normal_map <= vk.texture_count &&
           !vk.textures[d->world_normal_map].cube && d->texture && d->texture <= vk.texture_count &&
           d->lightmap && d->lightmap <= vk.texture_count && !d->blend_texture && !d->blend_light && d->lit &&
           (d->shading & 3u) == NGL_VK_SHADE_LIGHTMAP && d->lightmap_scale > 0.0f && !fabric_draw(d) &&
           !lens_draw(d) && !water_draw(d) && (tables || !world_lookup_draw(d));
}

/* [acct2-bro] 2026-11-12: whether a world surface drawn by its normal map reads it Call of Duty 3's way (ngl_vk.h
 * world_bump_scale): a scale, and no highlights' lookup (that is Call of Duty 2's) */
static int world_bump_draw(const struct ngl_vk_mesh_draw *d)
{
    return world_normal_draw(d) && !world_lookup_draw(d) && d->world_bump_scale != 0.0f;
}

/* [acct2-bro] 2026-11-12: and whether such a draw has a detail normal map to mix in (a 2D texture and a repeat);
 * the map rides in set 5 */
static int world_bump_detail_draw(const struct ngl_vk_mesh_draw *d)
{
    return world_bump_draw(d) && d->world_detail_normal_map && d->world_detail_normal_map <= vk.texture_count &&
           !vk.textures[d->world_detail_normal_map].cube && d->world_detail_repeat > 0.0f;
}

/* [acct2-bro] 2026-11-22 rn111: a shiny draw with a strength and tint of its own (ngl_vk.h env_strength): an
 * environment map, no normal map, and none of the kinds that write the slot's later vec4s */
static int env_scaled_draw(const struct ngl_vk_mesh_draw *d)
{
    return d->env_strength > 0.0f && d->env_texture && d->env_texture <= vk.texture_count && !d->normal_map &&
           !d->blend_texture && !d->lightmap && !fabric_draw(d) && !lens_draw(d) && !water_draw(d) &&
           !lookup_draw(d) && !grid_draw(d) && !detail_add_draw(d) && !world_lookup_draw(d) && !world_normal_draw(d);
}
