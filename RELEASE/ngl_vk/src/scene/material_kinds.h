// What a mesh draw is made of. The game doesn't say it in a word: it names maps (struct ngl_vk_mesh_draw,
// ngl_vk/mesh_draw.h), and which of them are there decides what the draw is.
#pragma once

#include <stdint.h>

#include "../textures/texture_store.h"
#include "ngl_vk.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

// What one mesh draw is made of (skin, gun metal, glass, water, ...) and which of its maps count; MaterialKinds
// fills it in.
struct Material {
    // ----- The maps in descriptor sets 0 to 2 and the shading, as mesh.frag's mode tells them apart

    uint32_t shading = 0;           // NGL_VK_SHADE_*; lit, when it asks for a lightmap and has none
    bool textured = false;          // set 0: a color map
    bool lightmapped = false;       // it has a lightmap (set 1, unless one of the next three takes that place)
    bool mixed = false;             // set 1: a second color map (blend_texture)
    bool shiny = false;             // set 1: an environment map
    bool bumped = false;            // set 1: a per-pixel lit model's normal map
    bool shiny_masked = false;      // set 2: the environment map's mask
    bool has_blend_light = false;   // set 2: a third map, the color is multiplied by it
    bool specular = false;          // set 2: the bumped model's specular map
    bool own_shine = false;         // the shine has a strength and tint of its own (env_strength)

    // ----- The special materials, with maps of their own in sets 4 to 6. At most one of fabric, glass and water; the
    // others only when it is none of those three.

    bool fabric = false;            // the uniforms' fabric, or one of the four kinds drawn as it is:
    bool skin = false;              //   the soldiers' skin (noise_swatch)
    bool gun_metal = false;         //   (metal_cube)
    bool detail_metal = false;      //   the vehicles' detail-mapped metal (detail_map)
    bool vehicle_part = false;      //   the bumped vehicle parts (vehicle_bumped)
    bool woven_skin = false;        // the skin also folds in a woven swatch (skin_swatch)
    bool scratched_metal = false;   // the gun metal has a scratch map (metal_scratch)
    bool part_overlay = false;      // the vehicle part has the props' overlay (overlay_map)

    bool glass = false;             // with an environment cube (lens_cube)
    bool water = false;             // (water_cube)

    bool added_detail = false;      // a detail map added to the color map (detail_add_map)
    bool light_grid = false;        // lit by Call of Duty 2's light grid (grid_cube)
    bool highlight_table = false;   // Call of Duty 2's models: a table for the highlights (specular_lookup)
    bool world_highlight_table = false;     // the same for a world surface
    bool bumped_world = false;      // a world surface with a normal map (world_normal_map)
    bool cod3_bumped_world = false; // which is read Call of Duty 3's way (world_bump_scale)
    bool world_detail = false;      // with a detail normal map mixed in (world_detail_normal_map)

    bool is_special() const
    {
        return fabric || glass || water || added_detail || light_grid || highlight_table || world_highlight_table ||
               bumped_world;
    }
};

// Whether a draw goes into the heat haze's mask instead of the picture.
inline bool heat_mask_draw(const ngl_vk_mesh_draw *draw)
{
    return draw->blend == NGL_VK_BLEND_HEAT_MASK || draw->blend == NGL_VK_BLEND_HEAT_MASK_ADD;
}

// Tells the material of a draw. A map the game names counts only when it is a texture of the right kind.
class MaterialKinds {
public:
    explicit constexpr MaterialKinds(const TextureStore &textures) : textures_(textures) {}

    // Whether the meshes' pipelines have sets 4 to 6, "the fabric's sets"; without them no draw is special.
    void set_fabric_sets(bool there) { fabric_sets_ = there; }
    bool fabric_sets() const { return fabric_sets_; }

    Material material_of(const ngl_vk_mesh_draw &draw) const;

private:
    void find_base_maps(const ngl_vk_mesh_draw &draw, Material *material) const;
    void find_fabric(const ngl_vk_mesh_draw &draw, Material *material) const;
    void find_glass_or_water(const ngl_vk_mesh_draw &draw, Material *material) const;
    void find_model_or_world(const ngl_vk_mesh_draw &draw, Material *material) const;

    const TextureStore &textures_;
    bool fabric_sets_ = false;
};

}  // namespace
