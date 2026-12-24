#include "material_kinds.h"

namespace {

Material MaterialKinds::material_of(const ngl_vk_mesh_draw &draw) const
{
    Material material;

    find_base_maps(draw, &material);
    if (fabric_sets_)
        find_fabric(draw, &material);
    if (fabric_sets_ && !material.fabric)
        find_glass_or_water(draw, &material);
    if (fabric_sets_ && !material.fabric && !material.glass && !material.water)
        find_model_or_world(draw, &material);
    // [acct2-bro] 2026-11-22 rn111: the special materials write their numbers where the shine's own would go
    material.own_shine = draw.env_strength > 0.0f && textures_.has(draw.env_texture) && !draw.normal_map &&
                         !draw.blend_texture && !draw.lightmap && !material.is_special();
    return material;
}

void MaterialKinds::find_base_maps(const ngl_vk_mesh_draw &draw, Material *material) const
{
    material->textured = textures_.has(draw.texture);
    material->lightmapped = textures_.has(draw.lightmap);
    material->shading = draw.shading & 3u;
    if (draw.shading == NGL_VK_SHADE_LIGHTMAP && !material->lightmapped)
        material->shading = NGL_VK_SHADE_LIGHT;
    // set 1 holds one map: the second color map, else the environment map, else the normal map, else the lightmap
    material->mixed = material->textured && textures_.has(draw.blend_texture);
    material->shiny = material->textured && !material->mixed && material->shading != NGL_VK_SHADE_LIGHTMAP &&
                      textures_.has(draw.env_texture);
    material->bumped = material->textured && !material->mixed && !material->shiny &&
                       material->shading == NGL_VK_SHADE_LIGHT && draw.lit && textures_.has(draw.normal_map);
    material->shiny_masked = material->shiny && textures_.has(draw.env_mask);
    material->has_blend_light = !material->shiny && textures_.has(draw.blend_light);
    material->specular = material->bumped && !material->has_blend_light && textures_.has(draw.specular_map);
}

// [rexglue-native] 2026-11-09: a bumped model with a specular map and a mask and swatch of the fabric. Without a mask
// the first of the other four that the game names decides (rn32 the skin, rn34 the gun metal, rn36 and rn39 the
// vehicles).
void MaterialKinds::find_fabric(const ngl_vk_mesh_draw &draw, Material *material) const
{
    if (!material->specular)
        return;
    if (draw.fabric_mask) {
        material->fabric = textures_.has(draw.fabric_mask) && textures_.has(draw.normal_swatch);
        return;
    }
    if (draw.noise_swatch)
        material->skin = textures_.has_flat(draw.noise_swatch);
    else if (draw.metal_cube)
        material->gun_metal = textures_.has_cube(draw.metal_cube);
    else if (draw.detail_map)
        material->detail_metal = textures_.has_flat(draw.detail_map);
    else
        material->vehicle_part = draw.vehicle_bumped != 0;
    material->fabric = material->skin || material->gun_metal || material->detail_metal || material->vehicle_part;
    material->woven_skin = material->skin && textures_.has_flat(draw.skin_swatch) && draw.skin_swatch_repeat > 0.0f;
    material->scratched_metal = material->gun_metal && textures_.has_flat(draw.metal_scratch);
    material->part_overlay = material->vehicle_part && textures_.has_flat(draw.overlay_map) &&
                             draw.overlay_scale > 0.0f;
}

// A color map and the cube it reflects, and no other map in the way.
void MaterialKinds::find_glass_or_water(const ngl_vk_mesh_draw &draw, Material *material) const
{
    if (!material->textured || draw.blend_texture || draw.env_texture || draw.normal_map)
        return;
    material->glass = textures_.has_cube(draw.lens_cube) && draw.lit && draw.shading == NGL_VK_SHADE_LIGHT;
    material->water = !material->glass && textures_.has_cube(draw.water_cube) && !draw.metal_cube && !draw.lens_cube;
}

void MaterialKinds::find_model_or_world(const ngl_vk_mesh_draw &draw, Material *material) const
{
    const bool plain = material->textured && !draw.blend_texture && !draw.blend_light && draw.lit;
    const bool lit_model = plain && !draw.env_texture && draw.shading == NGL_VK_SHADE_LIGHT;
    const bool world_with_sun = plain && material->lightmapped && (draw.shading & 3u) == NGL_VK_SHADE_LIGHTMAP &&
                                draw.lightmap_scale > 0.0f;
    const bool table_and_map = textures_.has_flat(draw.specular_lookup) && textures_.has(draw.specular_map);

    material->added_detail = textures_.has_flat(draw.detail_add_map);
    material->light_grid = textures_.has_cube(draw.grid_cube) && !draw.metal_cube && !draw.lens_cube &&
                           !draw.water_cube;
    material->highlight_table = lit_model && table_and_map && textures_.has(draw.normal_map);
    material->world_highlight_table = world_with_sun && table_and_map;
    // (the normal map goes to set 4, the highlights' table's place, so a draw with both reads the table from a cube)
    material->bumped_world = world_with_sun && textures_.has_flat(draw.world_normal_map) &&
                             (!material->world_highlight_table || textures_.has_cube(draw.world_tables));
    // [acct2-bro] 2026-11-12
    material->cod3_bumped_world = material->bumped_world && !material->world_highlight_table &&
                                  draw.world_bump_scale != 0.0f;
    material->world_detail = material->cod3_bumped_world && textures_.has_flat(draw.world_detail_normal_map) &&
                             draw.world_detail_repeat > 0.0f;
}

}  // namespace
