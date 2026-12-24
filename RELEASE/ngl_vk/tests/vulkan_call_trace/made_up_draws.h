// The 3D draws of a made-up game: each is one of the materials the renderer knows, with what that material needs, and
// a few of the extras any draw can have.
#pragma once

#include <cstdint>
#include <cstring>

#include "made_up_things.h"
#include "ngl_vk.h"
#include "random_numbers.h"

class DrawMaker {
public:
    DrawMaker(RandomNumbers &random, const TextureShelf &textures, const MeshShelf &meshes)
        : random_(random), textures_(textures), meshes_(meshes)
    {
    }

    struct ngl_vk_mesh_draw make()
    {
        static void (DrawMaker::*const MATERIALS[])(Draw &) = {
            &DrawMaker::plain, &DrawMaker::plain, &DrawMaker::light_mapped, &DrawMaker::world_with_highlights,
            &DrawMaker::world_with_normal_map, &DrawMaker::world_bumped, &DrawMaker::shiny, &DrawMaker::two_textures,
            &DrawMaker::bumped, &DrawMaker::fabric, &DrawMaker::skin, &DrawMaker::gun_metal, &DrawMaker::detail_mapped,
            &DrawMaker::vehicle_part, &DrawMaker::glass, &DrawMaker::cod2_water, &DrawMaker::cod3_water,
            &DrawMaker::in_light_grid, &DrawMaker::model_with_highlights, &DrawMaker::detail_added,
            &DrawMaker::effect, &DrawMaker::effect, &DrawMaker::decal, &DrawMaker::after_the_others,
        };
        Draw draw;

        memset(&draw, 0, sizeof draw);
        place(draw);
        (this->*random_.one_of(MATERIALS))(draw);
        add_lights(draw);
        add_cuts(draw);
        add_sampling(draw);
        add_oddities(draw);
        return draw;
    }

private:
    typedef struct ngl_vk_mesh_draw Draw;

    float share() { return random_.between(0.0f, 1.0f); }
    uint32_t switched(uint32_t percent) { return random_.chance(percent) ? 1u : 0u; }
    void color(float (&out)[3]) { random_.fill(out, 3, 0.0f, 1.5f); }
    void direction(float (&out)[3]) { random_.fill(out, 3, -1.0f, 1.0f); }

    void place(Draw &draw)
    {
        const MeshShelf::Mesh mesh = meshes_.any();

        draw.mesh = mesh.number;
        if (random_.chance(15))
            draw.corners = meshes_.moved_corners(mesh);
        if (random_.chance(15))
            draw.index_count = 3 * (1 + random_.below(mesh.index_count / 3));
        draw.tint = random_.chance(50) ? 0xFFFFFFFFu : random_.below(0xFFFFFFFFu);
        for (int i = 0; i < 4; i++)
            draw.world[i * 5] = draw.view_projection[i * 5] = 1.0f;
        random_.fill(draw.world + 12, 3, -2.0f, 2.0f);
        draw.view_projection[11] = 1.0f;        // clip w is the depth, the near plane at a quarter
        draw.view_projection[14] = -0.25f;
        draw.view_projection[15] = random_.chance(80) ? 3.0f : 0.0f;
    }

    // The materials.
    void plain(Draw &draw)
    {
        static const uint32_t SHADINGS[] = { NGL_VK_SHADE_LIGHT, NGL_VK_SHADE_VERTEX_COLOR, NGL_VK_SHADE_UNLIT };

        draw.texture = random_.chance(80) ? textures_.flat() : 0;
        draw.shading = random_.one_of(SHADINGS);
        draw.lit = switched(70);
        draw.float_color = switched(10);
        draw.simple_fog = draw.shading == NGL_VK_SHADE_UNLIT ? switched(30) : 0;
        color(draw.simple_fog_color);
        draw.alpha = random_.below(3);
    }
    void light_mapped(Draw &draw)
    {
        draw.texture = textures_.flat();
        draw.lightmap = textures_.flat();
        draw.shading = NGL_VK_SHADE_LIGHTMAP;
        draw.lit = switched(50);
        draw.light_once = switched(50);
        draw.lightmap_scale = random_.chance(60) ? random_.between(0.1f, 2.0f) : 0.0f;
        draw.lightmap_up = share();
        draw.alpha = random_.below(2);
        draw.blend_light = random_.chance(20) ? textures_.flat() : 0;
        draw.blend_texture = random_.chance(20) ? textures_.flat() : 0;
        draw.world_band = switched(20);
        draw.color_twice = switched(10);
    }
    void world_in_the_sun(Draw &draw)
    {
        light_mapped(draw);
        draw.lit = 1;
        draw.lightmap_scale = random_.between(0.1f, 2.0f);
        draw.blend_light = draw.blend_texture = 0;
        draw.sun_shadowed = 1;
    }
    void world_with_highlights(Draw &draw)
    {
        world_in_the_sun(draw);
        draw.specular_map = textures_.flat();
        draw.specular_lookup = textures_.flat();
        color(draw.specular_lookup_color);
        draw.specular_lookup_shadowed = share();
    }
    void world_with_normal_map(Draw &draw)
    {
        world_in_the_sun(draw);
        draw.world_normal_map = textures_.flat();
        if (random_.chance(50)) {
            draw.specular_map = textures_.flat();
            draw.specular_lookup = textures_.flat();
        }
        draw.world_tables = random_.chance(70) ? textures_.cube() : 0;
    }
    void world_bumped(Draw &draw)
    {
        world_in_the_sun(draw);
        draw.world_normal_map = textures_.flat();
        draw.world_bump_scale = random_.between(0.1f, 2.0f);
        draw.world_bump_frame = switched(50);
        if (random_.chance(60)) {
            draw.world_detail_normal_map = textures_.flat();
            draw.world_detail_scale = share();
            draw.world_detail_repeat = random_.between(1.0f, 8.0f);
        }
    }
    void shiny(Draw &draw)
    {
        plain(draw);
        draw.env_texture = textures_.flat();
        draw.env_mask = random_.chance(50) ? textures_.flat() : 0;
        draw.env_strength = random_.chance(50) ? random_.between(0.1f, 2.0f) : 0.0f;
        color(draw.env_tint);
    }
    void two_textures(Draw &draw)
    {
        plain(draw);
        draw.blend_texture = textures_.flat();
        draw.blend_by_alpha = switched(50);
        draw.blend_light = random_.chance(40) ? textures_.flat() : 0;
        draw.world_blend = switched(20);
        draw.pair_sum = switched(20);
    }
    // Lit by the scene's lights through a normal map and a specular map: what the next materials build on.
    void bumped(Draw &draw)
    {
        draw.texture = textures_.flat();
        draw.normal_map = textures_.flat();
        draw.specular_map = random_.chance(80) ? textures_.flat() : 0;
        draw.shading = NGL_VK_SHADE_LIGHT;
        draw.lit = 1;
        draw.alpha = random_.below(2);
        draw.game_bump_frame = switched(30);
        draw.shadow_caster = switched(50);
    }
    void fabric(Draw &draw)
    {
        bumped(draw);
        draw.fabric_mask = textures_.flat();
        draw.normal_swatch = textures_.flat();
        draw.fabric_swatch_repeat = random_.between(1.0f, 16.0f);
        draw.fabric_diffuse_scale = share();
        color(draw.fabric_sheen);
        draw.fabric_specular_power = random_.between(1.0f, 32.0f);
        draw.fabric_shadow_floor = share();
        draw.fabric_shadow_fade = share();
    }
    void skin(Draw &draw)
    {
        bumped(draw);
        draw.noise_swatch = textures_.flat();
        draw.skin_edge_lift = share();
        draw.skin_specular_scale = share();
        draw.skin_noise_mix = share();
        if (random_.chance(50)) {
            draw.skin_swatch = textures_.flat();
            draw.skin_swatch_repeat = random_.between(1.0f, 8.0f);
        }
        draw.skin_terminator_bias = share();
        draw.skin_terminator_scale = share();
        color(draw.skin_tint);
    }
    void gun_metal(Draw &draw)
    {
        bumped(draw);
        draw.metal_cube = textures_.cube();
        draw.metal_scratch = random_.chance(50) ? textures_.flat() : 0;
        color(draw.metal_hue);
        draw.metal_brightness = share();
        draw.metal_reflection = share();
        draw.metal_power = random_.between(1.0f, 32.0f);
        color(draw.metal_rim);
        draw.metal_rim_edge = share();
        draw.metal_rim_scale = share();
        draw.metal_cube_bias = share();
        draw.metal_cube_blur = share();
        draw.metal_mask_floor = share();
        draw.metal_normal_depth = share();
        draw.metal_cube_game_gradients = switched(30);
        draw.metal_sum = switched(30);
    }
    void detail_mapped(Draw &draw)
    {
        bumped(draw);
        draw.detail_map = textures_.flat();
        draw.detail_repeat = random_.between(1.0f, 8.0f);
        draw.detail_scale = share();
        draw.detail_normal_scale = share();
        draw.detail_specular_power = random_.between(1.0f, 32.0f);
    }
    void vehicle_part(Draw &draw)
    {
        bumped(draw);
        draw.vehicle_bumped = 1;
        draw.vehicle_normal_scale = share();
        draw.vehicle_specular_power = random_.between(1.0f, 32.0f);
        draw.k98 = switched(30);
        color(draw.k98_tint);
        color(draw.k98_specular);
        draw.k98_light_scale = share();
        if (random_.chance(60)) {
            draw.overlay_map = textures_.flat();
            draw.overlay_scale = random_.between(0.5f, 4.0f);
            draw.overlay_angle = random_.between(-3.0f, 3.0f);
            color(draw.overlay_key);
        }
    }
    void glass(Draw &draw)
    {
        draw.texture = textures_.flat();
        draw.lens_cube = textures_.cube();
        draw.shading = NGL_VK_SHADE_LIGHT;
        draw.lit = 1;
        draw.alpha = NGL_VK_ALPHA_BLEND;
        draw.lens_reflection = share();
        draw.lens_power = random_.between(1.0f, 32.0f);
        draw.lens_cube_bias = share();
        direction(draw.lens_sun_place);
        color(draw.lens_sun_color);
        draw.lens_opaque = random_.below(3);
        color(draw.lens_tint);
        draw.lens_shadow_floor = share();
        draw.lens_shadow_fade = share();
        draw.lens_show = random_.below(4);
        draw.lens_tint_map = random_.chance(30) ? textures_.flat() : 0;
        draw.lens_color_scale = share();
        color(draw.lens_out_scale);
    }
    void cod2_water(Draw &draw)
    {
        draw.texture = textures_.flat();
        draw.water_cube = textures_.cube();
        color(draw.water_color);
        direction(draw.water_sun_toward);
        color(draw.water_sun_color);
        draw.shading = NGL_VK_SHADE_UNLIT;
        draw.alpha = random_.chance(50) ? NGL_VK_ALPHA_BLEND : NGL_VK_ALPHA_OPAQUE;
    }
    void cod3_water(Draw &draw)
    {
        static const uint32_t BLENDS[] = { NGL_VK_BLEND_ALPHA, NGL_VK_BLEND_ALPHA_DEPTH };

        glass(draw);
        draw.cod3_water = 1;
        random_.fill(draw.cod3_water_ripple[0], 6, -1.0f, 1.0f);
        draw.cod3_water_bump = share();
        color(draw.cod3_water_color);
        color(draw.cod3_water_reflection);
        draw.cod3_water_opacity = share();
        color(draw.cod3_water_fresnel);
        draw.cod3_water_power = random_.between(1.0f, 8.0f);
        draw.cod3_water_cube_bias = share();
        draw.alpha = NGL_VK_ALPHA_BLEND;
        draw.blend = random_.one_of(BLENDS);
        draw.tail_draw = random_.chance(50) ? NGL_VK_TAIL_WATER : 0;
    }
    void in_light_grid(Draw &draw)
    {
        plain(draw);
        draw.grid_cube = textures_.cube();
        random_.fill(draw.grid_colors[0], 24, 0.0f, 1.0f);
        random_.fill(draw.grid_turn[0], 9, -1.0f, 1.0f);
    }
    void model_with_highlights(Draw &draw)
    {
        bumped(draw);
        draw.specular_map = textures_.flat();
        draw.specular_lookup = textures_.flat();
        color(draw.specular_lookup_color);
        draw.specular_lookup_shadowed = share();
    }
    void detail_added(Draw &draw)
    {
        light_mapped(draw);
        draw.detail_add_map = textures_.flat();
        random_.fill(draw.detail_add_repeat, 2, 1.0f, 8.0f);
        draw.detail_add_offset = share();
    }
    void effect(Draw &draw)
    {
        plain(draw);
        draw.alpha = NGL_VK_ALPHA_BLEND;
        draw.blend = random_.below(NGL_VK_BLEND_OPAQUE_DEPTH + 1);
        draw.effect_layer = switched(50);
        draw.soft_depth = switched(40);
        draw.corner_alpha = random_.below(3);
        draw.billboard = switched(30);
        draw.blended_cull = switched(20);
        if (draw.effect_layer && random_.chance(30))
            draw.tint = NGL_VK_TINT_EFFECT | NGL_VK_TINT_MAP_ALPHA;
    }
    void decal(Draw &draw)
    {
        light_mapped(draw);
        draw.alpha = NGL_VK_ALPHA_BLEND;
        draw.blend = NGL_VK_BLEND_DECAL + random_.below(3);
        draw.decal_alpha = switched(50);
        draw.wheel_mark = switched(20);
        if (random_.chance(40)) {
            draw.decal_slope_set = NGL_VK_DECAL_SLOPE_SET;
            draw.decal_slope = random_.between(-2.0f, 2.0f);
        }
    }
    void after_the_others(Draw &draw)
    {
        light_mapped(draw);
        draw.tail_draw = NGL_VK_TAIL_AFTER;
        if (random_.chance(40)) {
            draw.alpha = NGL_VK_ALPHA_BLEND;
            draw.corner_alpha = 1;
        }
    }

    // The extras.
    void add_lights(Draw &draw)
    {
        color(draw.ambient);
        direction(draw.light_direction);
        color(draw.light_color);
        draw.light_saturate = switched(30);
        draw.sun_shadowed |= switched(30);
        draw.shadow_caster |= switched(20);
        if (random_.chance(30)) {
            draw.fog[0] = random_.between(0.0f, 1.0f);
            draw.fog[1] = random_.between(1.0f, 5.0f);
            draw.fog[2] = share();
            draw.fog_color = random_.below(0xFFFFFFFFu);
        }
        if (random_.chance(20)) {
            draw.extra_light_count = 1 + random_.below(3);
            random_.fill(draw.extra_light_direction[0], 9, -1.0f, 1.0f);
            random_.fill(draw.extra_light_color[0], 9, 0.0f, 1.0f);
        }
        if (random_.chance(20)) {
            draw.point_light_count = 1 + random_.below(2);
            random_.fill(draw.point_light[0], 16, 0.1f, 2.0f);
        }
        if (random_.chance(20)) {
            draw.irradiance_rows = 9;
            random_.fill(draw.irradiance[0], 27, -0.5f, 1.0f);
            if (random_.chance(50)) {
                color(draw.irradiance_cubic);
                random_.fill(draw.irradiance_cubic_axes[0], 9, -1.0f, 1.0f);
            }
        }
    }
    void add_cuts(Draw &draw)
    {
        if (random_.chance(10))
            draw.alpha_cut = share();
        if (random_.chance(10))
            draw.final_cut = NGL_VK_FINAL_CUT | random_.below(256);
        if (random_.chance(15)) {
            draw.cut_func = (uint8_t)(1 + random_.below(NGL_VK_CUT_ALWAYS));
            draw.cut_flags = (uint8_t)random_.below(8);
            draw.cut_ref = share();
        }
        if (random_.chance(15)) {
            draw.alpha_test_func = (uint8_t)(1 + random_.below(NGL_VK_CUT_ALWAYS));
            draw.alpha_test_flags = (uint8_t)random_.below(8);
            draw.alpha_test_ref = share();
        }
        if (random_.chance(10)) {
            draw.lod_dither = NGL_VK_LOD_DITHER_TAG | (switched(50) ? NGL_VK_LOD_DITHER_OUTGOING : 0) | random_.below(256);
            draw.lod_alpha = share();
        }
        if (random_.chance(10)) {
            draw.scissor_x = (int32_t)random_.below(100);
            draw.scissor_y = (int32_t)random_.below(100);
            draw.scissor_width = 1 + random_.below(400);
            draw.scissor_height = 1 + random_.below(300);
        }
    }
    void add_sampling(Draw &draw)
    {
        static const uint32_t FILTERS[] = { NGL_VK_FILTER_POINT, NGL_VK_FILTER_BILINEAR };

        if (random_.chance(10))
            draw.filter = random_.one_of(FILTERS);
        if (random_.chance(15))
            draw.address = NGL_VK_ADDRESS_TAG | random_.below(0x10000);
        if (random_.chance(15)) {
            draw.sampling_tag = NGL_VK_SAMPLING_TAG;
            for (uint8_t &sampling : draw.sampling)
                sampling = (uint8_t)(random_.below(8) | random_.below(8) << NGL_VK_SAMPLING_ANISO_SHIFT);
        }
    }
    void add_oddities(Draw &draw)
    {
        if (random_.chance(20))
            draw.cull = random_.below(3);
        if (random_.chance(10)) {
            random_.fill(draw.wind, 3, -1.0f, 1.0f);
            draw.wind[3] = 1.0f;
        }
        if (random_.chance(10))
            color(draw.add_color);
        if (random_.chance(10))
            draw.far_fade = 1 + random_.below(2);
        if (random_.chance(15)) {
            draw.camo_texture = textures_.flat();
            draw.camo_specular_texture = random_.chance(50) ? textures_.flat() : 0;
            draw.camo_environment_texture = random_.chance(50) ? textures_.flat() : 0;
            draw.camo_glow_texture = random_.chance(30) ? textures_.flat() : 0;
            draw.camo_scale = random_.between(0.5f, 4.0f);
            random_.fill(draw.camo_slide, 2, -1.0f, 1.0f);
            random_.fill(draw.camo_glow_slides, 4, -1.0f, 1.0f);
            draw.camo_strength = random_.between(0.1f, 1.0f);
            draw.camo_is_paint = random_.chance(50);
        }
        if (random_.chance(3))
            draw.texture = 60000;       // a number no texture has
    }

    RandomNumbers &random_;
    const TextureShelf &textures_;
    const MeshShelf &meshes_;
};
