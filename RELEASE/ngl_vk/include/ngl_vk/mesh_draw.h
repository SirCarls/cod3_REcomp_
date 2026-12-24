/* Part of ngl_vk.h: one mesh draw (struct ngl_vk_mesh_draw), the frame's list of them, fades and light limits. Include ngl_vk.h, not this file (lines 551-1562 of the one-file header). */
/* How a mesh is lit (its draw's shading). */
enum {
    NGL_VK_SHADE_LIGHT,         /* one fixed light (the scene's lights come later) */
    NGL_VK_SHADE_LIGHTMAP,      /* its lightmap at the corners' second coordinates, doubled */
    NGL_VK_SHADE_VERTEX_COLOR,  /* its corners' colors, doubled */
    NGL_VK_SHADE_UNLIT,         /* its corners' colors as they are */
};

/* [rexglue-native] 2026-11-10 rn41q: a textured NGL_VK_SHADE_UNLIT draw's tint (its color is not used then) can carry
 * one of Call of Duty 3's unlit effects (the lanterns' glass, effect standard_7_1, and their flames, standard_10):
 * NGL_VK_TINT_EFFECT marks it; with NGL_VK_TINT_MAP_ALPHA its alpha is the texture's alone (not times the corners');
 * its low 4 bits are how many frames the texture holds side by side (0 or 1: it is one picture) and bits 4-7 the one
 * shown: read at u = (fract(u) + that frame) / frames, v = fract(v). */
enum {
    NGL_VK_TINT_EFFECT = 0x04000000,
    NGL_VK_TINT_MAP_ALPHA = 0x02000000,
    /* [rexglue-native] 2026-11-10 rn41x: a textured NGL_VK_SHADE_LIGHT draw with lit 1 (Call of Duty 3's SpeedTree
     * leaves, vertex shader 51732ACF1B6A87C5): its directional lights are times its corners' red (0 to 1, the leaf's
     * dimming) and not dimmed by the sun's shadow (the leaf pixel shader 6189945E43D7FBC8 reads none). */
    NGL_VK_TINT_LIGHT_DIMMED = 0x01000000,
    /* [rexglue-native] 2026-11-10 rn46c: a textured NGL_VK_SHADE_LIGHT draw with lit 1 and a lightmap texture set
     * (Call of Duty 3's SpeedTree branches and fronds, pixel shaders EA6B670C8ACDCED1 and F38DD169E44123DB): its
     * directional lights are times that texture's color at the corners' lightmap coordinates (the tree's
     * self-shadow map) and not dimmed by the sun's shadow; the ambient is not dimmed by it. Not with a normal map,
     * an environment map or two textures mixed (the lightmap's place is taken then).
     * [rexglue-native] 2026-11-10 21:40: moved from 0x00800000 to 0x02000000. Bit 23 is the top bit of the tint
     * color's red, so a textured lit draw that left a bright color in its tint was taken for a self-shadowed tree
     * (waw-decomp's 21:10 report: Call of Duty 2 handed 0x808080 with every draw). Now outside the color's 24 bits,
     * as the other flags are. The same number as NGL_VK_TINT_MAP_ALPHA: that one is read on textured
     * NGL_VK_SHADE_UNLIT draws with NGL_VK_TINT_EFFECT only, this one on NGL_VK_SHADE_LIGHT draws only. */
    NGL_VK_TINT_LIGHT_MAPPED = 0x02000000,
    /* [acct2-bro] 2026-11-13 rn67a: a textured NGL_VK_SHADE_LIGHT draw that is seen from one side only (Call of
     * Duty 3's old simple class, cdSimple: its draw sets the cull mode from its material, and an oak's leaf cards
     * show their front alone). No pipeline of ngl_vk culls, so mesh.frag drops the pixels of the faces that wind
     * clockwise on the screen (the game's D3DCULL_CW); with NGL_VK_TINT_OTHER_SIDE too, those that wind the other
     * way instead. The same number as NGL_VK_TINT_EFFECT: that one is read on textured NGL_VK_SHADE_UNLIT draws
     * only, this one on textured NGL_VK_SHADE_LIGHT draws only. NGL_VK_TINT_OTHER_SIDE is the tint color's lowest
     * bit (a textured draw's color is not used) and is read only with NGL_VK_TINT_ONE_SIDED. */
    NGL_VK_TINT_ONE_SIDED = 0x04000000,
    NGL_VK_TINT_OTHER_SIDE = 0x00000001,
};

/* How a mesh's pixels use its texture's alpha. */
enum {
    NGL_VK_ALPHA_OPAQUE,        /* not at all */
    NGL_VK_ALPHA_TEST,          /* a pixel is drawn only where alpha is above one half */
    NGL_VK_ALPHA_BLEND,         /* blended over what's behind it (drawn after the others, without writing depth) */
};

/* One mesh to draw. The matrices are Direct3D's (row-vector, 16 floats row by row): a corner at p lands at
 * p * world * view_projection, in Direct3D's clip space (z 0..1). Drawn with its texture, or in its tint's color,
 * lit as its shading says. */
struct ngl_vk_mesh_draw {
    uint32_t mesh;              /* from ngl_vk_mesh */
    uint32_t tint;              /* the color it is drawn in when it has no texture (28 bits are used) */
    uint32_t texture;           /* from ngl_vk_texture, or 0: no texture, the tint's color */
    uint32_t lightmap;          /* from ngl_vk_texture, for NGL_VK_SHADE_LIGHTMAP */
    uint32_t shading;           /* NGL_VK_SHADE_* */
    uint32_t alpha;             /* NGL_VK_ALPHA_* */
    uint32_t corners;           /* from ngl_vk_frame_corners, or 0: the mesh's own corners */
    float world[16];
    float view_projection[16];
    float fog[3];               /* start and end (distances from the eye) and the fog's amount at the end; end <= start:
                                 * no fog. [waw-decomp] 2026-11-10: a start below 0 asks for exponential fog instead
                                 * (Call of Duty 2's): the amount at the end x (1 - 2^(start x the distance)). */
    /* [waw-decomp] 2026-11-23: with a start below 0, the end is where the exponential fog begins: the amount at the
     * end x (1 - 2^(start x max(the distance - end, 0))). An end of 0 is the curve above (Call of Duty 2 passes 0);
     * an end below 0 is fog already at the eye (World at War's fog, kept = min(2^(c21.w - c21.y x c21.z x F x d), 1):
     * start -(c21.y x c21.z x F), end c21.w / (c21.y x c21.z x F)). NGL_VK_FOG_START says this header has it. */
#define NGL_VK_FOG_START 1
    uint32_t fog_color;         /* the fog's color, red, green, blue bytes, then the amount before the start (a byte) */
    /* NGL_VK_SHADE_LIGHT: when lit is 1, the scene's light for this mesh: the ambient color, plus one directional
     * light (light_direction is the way it travels, in world space; its color 0 for none, 0 to 4) and up to three
     * more (extra_light_count, below). When lit is 0, one fixed light from above. */
    uint32_t lit;
    float ambient[3];
    float light_direction[3];
    float light_color[3];
    /* Two textures mixed (Big Red One's cdWorldBlend): when blend_texture is set, the base texture and it are mixed by
     * the corners' alpha (it at the lightmap's coordinates), then multiplied by blend_light when that is set (at the
     * coordinates in the normal's place: its x and y), else not lit; shading and the normals aren't used then. Both
     * from ngl_vk_texture; 0 for none. blend_light without blend_texture (and not shiny): the draw is lit as its
     * shading says, then multiplied by it the same way (Big Red One's cdOcean foam, times the map over the sea). */
    uint32_t blend_texture;
    uint32_t blend_light;
    /* 1: NGL_VK_SHADE_LIGHTMAP's lightmap and NGL_VK_SHADE_VERTEX_COLOR's colors multiply once, as Big Red One's
     * pixel shaders do (cdWorld's 0x008A0280: t0 x t1); 0: doubled. */
    uint32_t light_once;
    /* For effects drawn as quads (Big Red One's particles): how many of the mesh's indices to draw, from its first
     * (0: all of them), and how an NGL_VK_ALPHA_BLEND draw goes onto what's behind it (NGL_VK_BLEND_*). */
    uint32_t index_count;
    uint32_t blend;
    /* A shiny surface (Call of Duty 3's guns): env_texture, an environment map, looked up as a sphere map by the
     * surface's normal turned toward the eye (0.5 + 0.5 x its x and y), times env_mask's color at the base texture's
     * coordinates (or as it is without one), and added to the lit color. Not with two textures mixed or a lightmap.
     * Both from ngl_vk_texture; 0 for none. */
    uint32_t env_texture;
    uint32_t env_mask;
    /* 1: two textures mixed by blend_texture's alpha times the corners' (Big Red One's cdOcean: its second layer by
     * its own alpha x the share the sea shows); 0: by the corners' alpha alone. */
    uint32_t blend_by_alpha;
    /* NGL_VK_SHADE_LIGHT with lit 1: up to three more directional lights beside the first (Call of Duty 3's vertex
     * shaders light by four: the normal against each one's direction, at least 0, times its color, plus the
     * ambient), each the way it travels in world space and its color (0 to 4); extra_light_count of them, 0 for none.
     * light_saturate 1: the ambient and the lights together are held to 1 before the texture, as those shaders'
     * saturated vertex color is; 0: not held. */
    uint32_t extra_light_count;
    float extra_light_direction[3][3];
    float extra_light_color[3][3];
    uint32_t light_saturate;
    /* The sun's shadow (ngl_vk_set_sun_shadow; Call of Duty 3's sun cascades). shadow_caster 1: drawn into the shadow
     * map too (depth only, alpha-tested as it is drawn; not when blended). sun_shadowed 1: its first light (or the
     * fixed light) is dimmed where the shadow map has something nearer the sun; its view_projection must be the
     * camera's given to ngl_vk_set_sun_shadow. Both 0: as before.
     * [rexglue-native thread2] 2026-11-24 split: with ngl_vk_set_sun_shadows (one map per split-screen view), a
     * value n from 1 to NGL_VK_SUN_SHADOWS names map n - 1: shadow_caster n is drawn into map n - 1 only, and
     * sun_shadowed n reads map n - 1 (its view_projection must then be that map's camera). So 1 keeps its old meaning
     * (map 0, the only map ngl_vk_set_sun_shadow sets). A value naming a map not set this frame: not drawn into any map,
     * not dimmed. Any other nonzero value (above NGL_VK_SUN_SHADOWS; the port's 0xFFFFFFFF "no rows yet" mark) is taken
     * as 1, as every nonzero value was before maps were counted. */
    uint32_t shadow_caster;
    uint32_t sun_shadowed;
    /* 1 (a blended draw; Call of Duty 3's particles): faded where it nears the opaque meshes behind it, its alpha times
     * saturate((their depth - its depth) x scale), each corner's scale in its lightmap u's place (1 / the depth a
     * soft distance farther on, less its own: the game's soft particles). 0: as before. [rexglue-native thread2]
     * 2026-11-24 rz: with ngl_vk_set_reversed_depth(1), saturate((its depth - theirs) x scale), the scale still
     * positive (1 / its own depth less the depth a soft distance farther on; a negative scale keeps its meaning, the
     * draw's own depth in the lightmap v, given 1 near to 0 far). */
    uint32_t soft_depth;
    /* Call of Duty 3's per-pixel lit models (the gun and arms: pixel shader CDBAC6026B525050), NGL_VK_SHADE_LIGHT
     * with lit 1 only, not shiny: normal_map bends the normal the ambient and the lights see (a DXT5 normal map: x
     * and y in alpha and green, 2t - 1, at the base texture's coordinates; its frame from the screen slopes of the
     * position and those coordinates); specular_map adds a highlight from the first light (power 30, toward the
     * eye) times its color. Both from ngl_vk_texture; 0 for none. */
    uint32_t normal_map;
    uint32_t specular_map;
    /* NGL_VK_SHADE_LIGHTMAP with lit 1, Call of Duty 3's lightmapped world (its pixel shaders 141294CDC7C97127,
     * E72CD0D5E1523920 and their kin): when lightmap_scale is above 0, the light is
     *     lightmap_scale x (the lightmap's color x (1 + lightmap_up x the normal's up part, world z)
     *                       + the first light's color x the lightmap's alpha x the normal against that light)
     * instead of the lightmap doubled (or once): the first light is the sun (its color is the game's
     * COD_SHADOW_PROJCOLOR), and the lightmap's alpha is how much of it reaches there, times the sun's shadow map
     * when sun_shadowed is 1 (the shaders with COD_SHADOW_DEPTHMAP). lightmap_scale is the lightmap's fetch exponent
     * as a factor (1: none). The ambient and extra lights aren't used. 0: as before. */
    float lightmap_scale;
    float lightmap_up;
    /* With lightmap_scale above 0, or with lit 1: up to two nearby point lights (the game's LIGHT_POSITION1/2,
     * LIGHT_COLOR1/2 and LIGHT_INVFAR1/2), each adding its color x saturate(1 - its distance x inverse range) x the
     * normal against it to the light (before lightmap_scale): x, y, z its place in world space (as world maps the
     * mesh), its inverse range (1 / the distance it reaches), then red, green, blue (0 up: a fire is about 10) and an
     * unused float. point_light_count 0: none. */
    uint32_t point_light_count;
    float point_light[2][8];
    /* With lit 1: Call of Duty 3's per-pixel lit models' light, as the game hands each of their draws (its lighting,
     * 0x82142360; their pixel shaders' IrradianceCoeffs_0..8): nine rows of red, green and blue against xx, yy, zz,
     * xy, yz, zx, x, y and z of the normal, in the mesh's own space (the caller turns them), taken in place of the
     * ambient when irradiance_rows is 9 (0: none). The rows hold the set's ambient and its other lights, so such a
     * draw takes no extra lights. */
    uint32_t irradiance_rows;
    float irradiance[9][3];
    /* 1: its alpha is its corners' alpha alone, not its base texture's (Call of Duty 3's lightmapped world's second
     * layer, DiffuseMapB: drawn again over the first, blended by the weight each corner carries, lit the same way, so
     * the two come out as the game's shader mixes them). 0: as before.
     * [waw-decomp] 2026-11-24 (proposal): 2 (NGL_VK_CORNER_TIMES_MAP): the corners' alpha times the base texture's
     * (World at War's second layers whose map has its own alpha; Call of Duty 2's grime). */
    uint32_t corner_alpha;
#define NGL_VK_CORNER_TIMES_MAP 2
    /* [rexglue-native] 2026-11-09: split screen (Call of Duty 3's 2 to 4 local players). When scissor_width is above
     * 0, the draw only touches the target's pixels from scissor_x, scissor_y (its top-left corner, as the picture is
     * shown) to scissor_x + scissor_width, scissor_y + scissor_height: each player's view (its view_projection already
     * puts it in its own part of the screen) stays in its part. 0: the whole target, as before. */
    int32_t scissor_x, scissor_y;
    uint32_t scissor_width, scissor_height;
    /* [rexglue-native] 2026-11-09: Call of Duty 3's uniforms (the soldiers' bodies and some heads: the game's fabric
     * pixel shader 3BA30872B3955C23). With normal_map and specular_map set and lit 1, and both of these set (from
     * ngl_vk_texture; 0: none, drawn as before):
     *   - fabric_mask (the material's Fabric_Mask) and normal_swatch (its Normal_Swatch, a woven detail normal map, DXT5
     *     like the normal map). The swatch is read at (the coordinates - 0.5) x fabric_swatch_repeat + 0.5, combined
     *     with the normal map's normal (n.x s.z + s.x n.z, n.y s.z + s.y n.z, n.z s.z), and blended into it per
     *     channel by the mask's red, green and blue;
     *   - the base texture becomes fabric_diffuse_scale x a mix of it and pow(it, fabric_sheen) (red, green, blue), by
     *     how grazing the eye's view of the surface is (t = saturate(1 - normal . toward the eye), t^2 (3 - 2t));
     *   - the specular map takes highlights of power fabric_specular_power from the first light (times the sun's
     *     shadow) and from the nearby point lights (times their falloff), each toward the eye.
     * The numbers are the shader's own literals: 28.717, 0.51, (0.50694, 0.583088, 0.71) and 30. Needs a device with
     * six descriptor sets (every desktop driver has eight or more); with fewer, these draws stay bumped as before. */
    uint32_t fabric_mask;
    uint32_t normal_swatch;
    float fabric_swatch_repeat;
    float fabric_diffuse_scale;
    float fabric_sheen[3];
    float fabric_specular_power;
    /* [rexglue-native] 2026-11-09 rn30: the soldiers' own uniforms (third person) are drawn by another pixel shader,
     * 21168F53BCF9D156 (3BA30872B3955C23 draws only the view model's sleeves). With fabric_shadow_floor above 0, the
     * first light's color becomes max(mix(its color x the sun's shadow, 1, saturate(fabric_shadow_fade x the view
     * depth)), fabric_shadow_floor), for its light and its highlights: the game's COD_SHADOW_GREYLEVEL (0.4 in The Mace)
     * and COD_SHADOW_FARZ (0.001). 0: as 3BA30872B3955C23 (memset draws, Big Red One's, stay as before). */
    float fabric_shadow_floor;
    float fabric_shadow_fade;
    /* [rexglue-native] 2026-11-09 rn32: Call of Duty 3's soldiers' skin (the heads: the game's pixel shader
     * 3949D29E09A78AA1). With normal_map and specular_map set and lit 1, noise_swatch set (the material's Noise_Swatch,
     * from ngl_vk_texture) and fabric_mask 0:
     *   - the normal map bends the normal as for any bumped draw (no swatch is folded in);
     *   - the base texture becomes it x mix(skin_edge_lift, 1, s), s = t^2 (3 - 2t), t = saturate(normal . toward the
     *     eye): skin_edge_lift times it where the surface is seen edge-on, itself where it faces the eye;
     *   - the highlights (power fabric_specular_power, from the first light and the nearby point lights) are taken by
     *     mix(skin_specular_scale x the specular map, the noise swatch, skin_noise_mix), the swatch read at (the
     *     coordinates - 0.5) x fabric_swatch_repeat + 0.5;
     *   - the first light as fabric_shadow_floor and fabric_shadow_fade say (the same as the soldiers' uniforms).
     * The shader's own literals: 1.215, 0.4, 0.38, 11.018 and 68.528. 0 (memset draws): as before.
     * rn40t: the soldiers' helmets (the game's 1D4725CEF0551EBB, the same form without a noise swatch) are drawn this
     * way with 1.737, 2.38486 and 13.662, their specular map in noise_swatch and skin_noise_mix 0 (it adds nothing). */
    uint32_t noise_swatch;
    float skin_edge_lift;
    float skin_specular_scale;
    float skin_noise_mix;
    /* [rexglue-native] 2026-11-10 rn40x: and with skin_swatch set (a woven Normal_Swatch, DXT5 like the normal map, from
     * ngl_vk_texture) and skin_swatch_repeat above 0, the swatch read at (the coordinates - 0.5) x skin_swatch_repeat +
     * 0.5 is folded into the normal map whole (as the uniforms' fabric_mask would with a mask of 1): the game's
     * ADC02DCE4FDC9253 (helmets and bodies with a woven swatch; 1.737, 3.641, 0.345, 23.783, 28.717, 13.662). 0 (memset
     * draws): no swatch. */
    uint32_t skin_swatch;
    float skin_swatch_repeat;
    /* [rexglue-native] 2026-11-10 rn40y: and with skin_terminator_scale above 0, the first light and the nearby point
     * lights are each also taken by s = t^2 (3 - 2t), t = saturate(skin_terminator_scale x (the vertex normal, not the
     * normal map's, . toward the light + skin_terminator_bias)): they fade out where the surface itself turns from
     * the light. The game's 2340DF59702A9AD4 (the Polish infantry's heads drawn without a specular map; 0.2 and 5,
     * its c254.y and c254.w). 0 (memset draws): none. */
    float skin_terminator_bias;
    float skin_terminator_scale;
    /* [rexglue-native] 2026-11-09 rn34: Call of Duty 3's gun metal (the Springfield, the BREN: the game's pixel shader
     * CFC45995D1294CCE). With normal_map and specular_map set and lit 1, metal_cube set (an environment cube, from
     * ngl_vk_texture_cube), and fabric_mask and noise_swatch 0:
     *   - the normal map bends the normal as for any bumped draw;
     *   - the base texture becomes metal_hue (red, green, blue) x it, and the light (the irradiance rows, the first light
     *     x the sun's shadow x N.L, the nearby point lights x their falloff x N.L) times metal_brightness;
     *   - the highlights: metal_brightness x (the first light x the shadow, and the nearby point lights x their falloff)
     *     x saturate(N.H)^metal_power, toward the eye's own place, without N.L; plus metal_reflection x the cube at the
     *     eye's reflection about the normal in world space, read as the game reads it: at (x, z, y) of that reflection
     *     plus metal_cube_bias on each part;
     *   - those times a mask: the specular map + metal_scratch's color (0 for none) + mix(the base texture as it was,
     *     metal_rim, s), s = t^2 (3 - 2t), t = saturate(metal_rim_scale x (metal_rim_edge - N.V)).
     * Out: the base x the light + the highlights x the mask. The material's numbers are the game's texture_brightness,
     * Reflection_Amt, SpecularPower and Metal_Hue (its c29-c32); the rest the shader's literals (0.337, 3.546, (0.294,
     * 0.316, 0.412)). Needs a device that binds seven descriptor sets; with fewer, drawn bumped as before. 0 (memset
     * draws): as before. */
    uint32_t metal_cube;
    uint32_t metal_scratch;
    float metal_hue[3];
    float metal_brightness;
    float metal_reflection;
    float metal_power;
    float metal_rim[3];
    float metal_rim_edge;
    float metal_rim_scale;
    float metal_cube_bias;
    /* [rexglue-native] 2026-11-09 rn36: Call of Duty 3's detail-mapped vehicle metal (The Mace's tank body: the game's
     * pixel shaders C90DF51FF5AAF4F8 in the sun's shadow range and 8E7F713B9E3C1FAD beyond it). With normal_map and
     * specular_map set and lit 1, detail_map set (the material's Detail map, a DXT5 normal map like the normal map, from
     * ngl_vk_texture), and fabric_mask, noise_swatch and metal_cube 0:
     *   - the detail map is read at the coordinates x detail_repeat and folded into the normal map's normal everywhere:
     *     (n.x d' + d.x n', n.y d' + d.y n', n.z d.z), n' = n.z x detail_normal_scale, d' = d.z x detail_scale;
     *   - highlights of power detail_specular_power from the first light and the nearby point lights, toward the eye's
     *     own place, without N.L, times the specular map;
     *   - the first light as fabric_shadow_floor and fabric_shadow_fade say (0 for both: as it is).
     * The numbers are the material's (the shaders' c31-c34 / c27-c30). Needs a device that binds six descriptor sets;
     * with fewer, drawn bumped as before. 0 (memset draws): as before. */
    uint32_t detail_map;
    float detail_repeat;
    float detail_scale;
    float detail_normal_scale;
    float detail_specular_power;
    /* [rexglue-native] 2026-11-10 rn39: Call of Duty 3's bumped vehicle parts with a specular map (The Mace's tank
     * treads and wheels: the game's pixel shaders B2E0DA0062DFF88D and 9A3D3175A6CAFE56, the treads, and
     * 7D4E7CAD9503762D, the wheels; beyond the sun's shadow range BA59B7419D390DB8 / E470EE60FDF3D47D and the treads'
     * unshadowed pass). With normal_map and specular_map set and lit 1, vehicle_bumped 1, and fabric_mask,
     * noise_swatch, metal_cube and detail_map 0:
     *   - the normal map's x and y are scaled by vehicle_normal_scale (its z from the unscaled ones);
     *   - highlights of power vehicle_specular_power from the first light and the nearby point lights, toward the
     *     eye's own place, without N.L, times the specular map;
     *   - the first light as fabric_shadow_floor and fabric_shadow_fade say (the same as the soldiers' uniforms; 0 for
     *     both, as all but B2E0DA00 have: as it is).
     * The numbers are the material's (B2E0DA00's c31.x and c32.x, c29 and c30 the fade and the floor). Needs a device
     * that binds six descriptor sets; with fewer, drawn bumped as before. 0 (memset draws): as before. */
    uint32_t vehicle_bumped;
    float vehicle_normal_scale;
    float vehicle_specular_power;
    /* [rexglue-native] 2026-11-10 rn40: Call of Duty 3's glass with an environment cube (the soldiers' goggle lenses:
     * the game's per-pixel lit models' pixel shader FC767C09DBD34C2A with a cube in its tf1, drawn blended by alpha).
     * With lens_cube a cube texture, a color map, lit 1 and shading NGL_VK_SHADE_LIGHT, no normal map, environment map
     * or second texture, and the draw blended (NGL_VK_ALPHA_BLEND):
     *   color = the color map x its alpha x (the irradiance rows + lens_sun_color x N.L + the nearby point lights)
     *           + (highlights of power lens_power from that sun and the nearby point lights, toward the eye's own place,
     *              + the cube along the eye's reflection about the normal) x (1 - the alpha) x lens_reflection,
     *   alpha = the color map's alpha;
     * the sun at lens_sun_place (in the world, as the point lights), no shadow (that shader reads none), and
     * lens_cube_bias added to each part of the cube's direction. The numbers are the pass's (c31.x, c30, c29 and c16.x;
     * the power its literal c255.w, 300). Needs a device that binds six descriptor sets; with fewer, or lens_cube 0
     * (memset draws): as before.
     * rn40e: with lens_opaque 1, the soldiers' eyes (the game's pixel shader 5931940F174EA055; rn40e-rn40m took them
     * for the helmets, which are drawn as the skin, noise_swatch) the same way, but opaque and without the alpha's
     * parts:
     *   color = the color map x (the irradiance rows + sun x N.L + the nearby point lights)
     *           + (highlights of power lens_power + the cube x lens_reflection) x lens_tint,
     *   sun = max(mix(lens_sun_color x the sun's shadow, 1, saturate(lens_shadow_fade x the view depth)),
     *             lens_shadow_floor) when lens_shadow_floor > 0, else lens_sun_color (the glass reads no shadow).
     * The glass's lens_tint is 1 1 1. */
    uint32_t lens_cube;
    float lens_reflection;
    float lens_power;
    float lens_cube_bias;
    float lens_sun_place[3];
    float lens_sun_color[3];
    uint32_t lens_opaque;
    float lens_tint[3];
    float lens_shadow_floor;
    float lens_shadow_fade;
    /* [rexglue-native] 2026-11-10 rn40m: a check of the eyes' parts (ngl_side's cod3_debug_ngl_side_eyes_show):
     * 0 (memset draws) the whole as above; 1 only their light (the color map as white, no highlights or cube); 2 only
     * the color map (lit by 1, no highlights or cube); 3 magenta. */
    uint32_t lens_show;
    /* [waw-decomp] 2026-11-10: Call of Duty 2's water (the game's water.hlsl; on the Xbox 360 its pixel shader
     * DD12484223A211FC). With water_cube a cube texture (from ngl_vk_texture_cube), texture the water's height map (its
     * red, read repeating and blended between its four nearest texels), no second texture, environment map, normal
     * map, metal_cube or lens_cube, on a device that binds six descriptor sets, the draw is water. The mesh's own
     * space is taken for the world's, z up. Per pixel, with e the unit way from the eye to the pixel and uv its
     * texture coordinates:
     *   - uv moves by (0.5 - the height at uv / 2) x e.xy x 1.5 / 64;
     *   - the ripples' height there is three octaves of the map (the height at uv, + 0.6 x that at 3.7 uv, + 0.36 x
     *     that at 13.69 uv); from it at uv, at uv + (0.5 / 128, 0) and at uv + (0, 0.5 / 128) the normal
     *     n = normalize(across - here, along - here, 1);
     *   - m = e mirrored about n; the cube is read at (m.x, m.y, |m.z|);
     *   - color = mix(water_color x n.z, the cube's color, the cube's alpha)
     *             + max(m . water_sun_toward, 0)^64 x water_sun_color;
     *   - its alpha is its corners' alone; it is fogged as other draws (not with NGL_VK_SHADE_UNLIT).
     * water_sun_toward is the unit way toward the sun in the mesh's own space. water_cube 0 (memset draws): not
     * water, everything as before. */
    uint32_t water_cube;
    float water_color[3];
    float water_sun_toward[3];
    float water_sun_color[3];
    /* [rexglue-native] 2026-11-10: Call of Duty 3's effect layer. The game draws its smoke, dust and fire into a
     * target of half the picture's width and height, tested against the picture's depth at every second pixel, and
     * blends that target back over the picture with a filter of its own (its pixel shader 8E6F505DEE7CDF9E: an even
     * pixel takes its own layer pixel, an odd one the mean of those it lies between, or one of them whole at a depth
     * edge). effect_layer 1 on an NGL_VK_ALPHA_BLEND draw: drawn into that layer, in the order given among the
     * layer's draws, with the blending its `blend` asks for (NGL_VK_BLEND_ALPHA or NGL_VK_BLEND_ADD); the layer goes
     * over the picture after the other blended draws and before the depth of field and the tint. A soft draw
     * (soft_depth) fades by the layer's own depth. 0 (memset draws), or a device where the layer couldn't be made:
     * drawn straight into the picture, as before. */
    uint32_t effect_layer;
    /* [waw-decomp] 2026-11-10: Call of Duty 2's models with a specular map (its "_s" model shaders: the soldiers'
     * lprobe_s_pfog, on the Xbox 360 pixel shader 98A77B2DFA1049B4; the PC copy's lightprobe.hlsl). With normal_map
     * and specular_map set and lit 1 (the bumped path), specular_lookup a texture, and none of fabric_mask,
     * noise_swatch, metal_cube, detail_map, vehicle_bumped, blend_light, on a device that binds six descriptor sets:
     *   - the normal map's x and y (read as the bumped path reads them: alpha and green, each 2t - 1) bend the
     *     normal as N + x T + y B, made unit length, T and B the frame's unit ways along rising u and rising v (from
     *     the screen's slopes); the map gives no z;
     *   - the light is the bumped path's (the irradiance rows or the ambient, and the lights) at that normal;
     *   - the highlight, added to the lit color: the specular map's color x specular_lookup_color x the lookup
     *     texture read at (the specular map's alpha, N . H) x mix(specular_lookup_shadowed, 1, how much of the sun
     *     reaches the pixel), H halfway between the ways to the first light and to the eye's own place;
     *   - the color map is multiplied by the corners' color (18:23; the game's instruction 38).
     * The lookup texture is the game's own picture of a highlight's strength (sharpness across, N . H down); it is
     * read clamped, its top level only. specular_lookup 0 (memset draws): everything as before.
     * [waw-decomp] 2026-11-10 21:40, its second half: the same three fields and specular_map on a lightmapped draw
     * with a sun (NGL_VK_SHADE_LIGHTMAP, lit 1, lightmap_scale above 0; Call of Duty 2's world, its lmap_s shaders,
     * 6C7F0E21C61DF68F's instructions 14, 17, 29 to 31 and 39), no second texture or blend_light: added to the lit
     * color, the specular map's color x specular_lookup_color x the lookup read at (the specular map's alpha, N . H) x
     * mix(specular_lookup_shadowed, 1, the lightmap's alpha (the sun's share) x how much of the sun reaches the
     * pixel); N the corners' normal (the lightmap sits where a normal map would), H halfway between the ways to the
     * first light and to the eye. The specular map is read at the color map's coordinates. Before this such a draw
     * ignored the four fields. */
    uint32_t specular_lookup;
    float specular_lookup_color[3];
    float specular_lookup_shadowed;
    /* [waw-decomp] 2026-11-10: one third-degree term more for the irradiance rows (irradiance_rows 9), added to
     * their light: irradiance_cubic x (a . n)(b . n)(c . n), n the normal and a, b, c the three rows of
     * irradiance_cubic_axes, all in the mesh's own space. Call of Duty 2's light grid needs it: its eight weights
     * are (1 +- a)(1 +- b)(1 +- c) / 8 along three axes of its own, and the nine rows hold all of that but the
     * product of the three. Not for fabric, glass or water draws (their own numbers lie where it goes in the
     * draw's slot). The axes' first row all 0 (memset draws): none, everything as before. */
    float irradiance_cubic[3];
    float irradiance_cubic_axes[3][3];
    /* [waw-decomp] 2026-11-10: Call of Duty 2's light grid for a lit model (lit 1; not a fabric, glass or water
     * draw, no other cube), read as the game's lprobe pixel shaders read it. grid_cube is a cube texture
     * (ngl_vk_texture_cube) of four weights by direction. The light at a normal n of the mesh's own space, turned to
     * the world by grid_turn's three rows (the world's part k is n . grid_turn[k]), is for each color c (0 red,
     * 1 green, 2 blue)
     *     the cube at that direction . grid_colors[2c] + the cube at the opposite direction . grid_colors[2c + 1],
     * the cube's red, green, blue and alpha against the four numbers. It takes the place of the ambient and of the
     * irradiance rows, which stay the light where the device binds four descriptor sets only; the lights are added
     * as before. grid_cube 0 (memset draws): everything as before. */
    uint32_t grid_cube;
    float grid_colors[6][4];
    float grid_turn[3][3];
    /* [waw-decomp] 2026-11-10: Call of Duty 2's detail map (its pixel shaders with "_dtl" in their names; the PC
     * copy's shade.hlsl: sample.rgb += tex2D(detailMapSampler, texCoords * detailScale.xy).rgb - 0.5; on the Xbox
     * 360 lmap_s_dtl_pfog 6C7F0E21C61DF68F, instructions 19, 27 and 33). With detail_add_map a 2D texture, on a draw
     * that is not a fabric, glass or water draw and on a device that binds six descriptor sets, the color map's
     * color becomes itself + the detail map's at the texture coordinates x detail_add_repeat (wrapped) +
     * detail_add_offset (the game's: -0.5), not below 0, before the corners' color and the light multiply it.
     * detail_add_map 0 (memset draws): everything as before. */
    uint32_t detail_add_map;
    float detail_add_repeat[2];
    float detail_add_offset;
    /* [waw-decomp] 2026-11-11: Call of Duty 2's world by its normal map (its lmap shaders, such as 6C7F0E21C61DF68F:
     * instructions 4 and 9 to 13 make the normal N + (2x - 1) V + (2y - 1) W, of unit length, x and y the normal
     * map's, V and W the corners' two vectors; 35 to 37 and 14 use it for the sun and for the highlight). On a
     * lightmapped draw with a sun (NGL_VK_SHADE_LIGHTMAP, lit 1, lightmap_scale above 0) that is not of the fabric's,
     * the glass's or the water's kinds, on a device that binds the fabric's sets, with world_normal_map a 2D texture
     * laid out as the bumped path's normal_map (the bend along rising u in alpha, along rising v in green, each
     * 2t - 1; read at the texture coordinates, wrapped):
     *   - the normal the sun's part of the light and the highlight (specular_lookup's second half) see is the
     *     corners' normal + the two bends along the screen slopes' frame (each way of unit length), made unit
     *     length; the lightmap's own color is as before;
     *   - the map rides in set 4, where a world surface's highlights' lookup rode, so on such a draw the lookup is
     *     read from world_tables instead: a cube from ngl_vk_texture_cube whose +z face holds it (across: the
     *     specular map's alpha; down: N . H), read inside the face, its top level only. A draw with a
     *     specular_lookup and a world_normal_map but no world_tables is drawn as before, without the normal map; a
     *     draw without a highlight needs no world_tables.
     * world_normal_map 0 (memset draws): everything as before. NGL_VK_WORLD_NORMAL_MAP tells a caller that this
     * header has the two fields. */
#define NGL_VK_WORLD_NORMAL_MAP 1
    uint32_t world_normal_map;
    uint32_t world_tables;
    /* [rexglue-native] 2026-11-10 rn46m: Call of Duty 3's props with an overlay map (crates and boxes: effect
     * "standard_18", the game's pixel shader 9960D40B0F3CECA1, lit as the bumped vehicle parts are). On a
     * vehicle_bumped draw (see there) with overlay_map set (from ngl_vk_texture, not a cube) and overlay_scale above 0,
     * the base texture's color is darkened by the overlay before the light:
     *   - the overlay is read at (0.94 + a cos(angle) + b sin(angle), 0.5 - a sin(angle) + b cos(angle)), with
     *     a = (u - 0.5) x overlay_scale - 0.44 and b = (v - 0.5) x overlay_scale (angle 0: about the map's middle);
     *   - t = clamp((overlay - overlay_key) / (0.059 - overlay_key), 0, 1) for each of red, green and blue, and the
     *     color x t x t x (3 - 2 t): as it is where the overlay is dark, black where the overlay reaches the key.
     * overlay_angle is in radians (the game's constant is in turns: 2 pi x fract(turns + 0.5) - pi). Needs a device
     * that binds six descriptor sets (the map rides in set 4, which a vehicle_bumped draw leaves empty); with fewer,
     * no overlay. overlay_map 0 (memset draws): everything as before. */
    uint32_t overlay_map;
    float overlay_scale;
    float overlay_angle;
    float overlay_key[3];
    /* [rexglue-native-world] 2026-11-11 w1: Call of Duty 3's SpeedTree leaves (the game's leaf vertex shader
     * 51732ACF1B6A87C5 turns each leaf card to face the camera). billboard 1: each corner's lightmap u and v (such a
     * draw has no lightmap) are its offset from its position across and up the view, in the mesh's own units; the
     * corner is drawn at its position + u x the view's right + v x the view's up, both unit ways in the mesh's own
     * space (from the view-projection: in the sun's shadow map, the light's). 0 (memset draws): as before.
     * NGL_VK_BILLBOARD tells a caller that this header has the field. */
#define NGL_VK_BILLBOARD 1
    uint32_t billboard;
    /* [rexglue-native-guns] 2026-11-11: the gun metal's reflection blurred as Call of Duty 3's metal shaders blur
     * it (CFC45995D1294CCE's instructions 59-90 and its kin's: the cube read with register gradients,
     * setGradientH/V). On a metal_cube draw with metal_cube_blur above 0, the cube is read at the reflection R
     * (world space, z up; read at R.x, R.z, R.y as before) with the gradients metal_cube_blur x (0, -R.y / |R.z|,
     * sign R.z) and metal_cube_blur / |R.z| x (R.y^2 + R.z^2, -R.x R.z, -R.x R.y), in the cube's own axes.
     * metal_cube_blur 0 (memset draws): the cube read at the level the screen gives, as before.
     * NGL_VK_METAL_CUBE_BLUR tells a caller that this header has it. */
#define NGL_VK_METAL_CUBE_BLUR 1
    float metal_cube_blur;
    /* [acct2-bro] 2026-11-11: the gun metal's mask with a grey floor, as Call of Duty 3's 687855C9BA600FC3 (the
     * Thompson) has it (its instructions 76-90 and 132). On a metal_cube draw with metal_mask_floor above 0 the mask
     * is the specular map + metal_scratch's color + metal_mask_floor + s x metal_rim (the rim added to a grey), in
     * place of the specular map + the scratch + mix(the base texture, metal_rim, s); s as above.
     * metal_mask_floor 0 (memset draws): as before. NGL_VK_METAL_MASK_FLOOR tells a caller that this header has it. */
#define NGL_VK_METAL_MASK_FLOOR 1
    float metal_mask_floor;
    /* [acct2-bro] 2026-11-12: the gun metal's Normal_Map_Depth, as Call of Duty 3's 687855C9BA600FC3 (the Thompson,
     * instructions 21-26: c36.x) and CC31EB0C3D04DBEF / 35841B3D12A90CA4 (the M1 Garand: c29.x) have it. On a
     * metal_cube draw with metal_normal_depth above 0 the normal map's x and y are multiplied by it; its z stays the
     * one from the unscaled x and y. metal_normal_depth 0 (memset draws): the map as it is, as before.
     * NGL_VK_METAL_NORMAL_DEPTH tells a caller that this header has it. */
#define NGL_VK_METAL_NORMAL_DEPTH 1
    float metal_normal_depth;
    /* [acct2-bro] 2026-11-12: Call of Duty 3's bumped world, step 1: its normal (the game's pixel shaders
     * 141294CDC7C97127, 3CC8661DDBB318D9, 6D703BD4597C9D00 and kin, read whole: the first one's instructions 17-41;
     * dev/agents/rexglue-native/RENDER-NOTES.md has the formulas). On a draw world_normal_map applies to (above)
     * that has no specular_lookup, world_bump_scale not 0 says the map is read that game's way, not Call of Duty 2's:
     *   - x and y are the map's alpha and green, each 2t - 1, and z = sqrt(1 - x^2 - y^2);
     *   - with world_detail_normal_map a 2D texture packed the same way and world_detail_repeat above 0, the detail
     *     map is read at the texture coordinates x world_detail_repeat (wrapped) and the two are mixed as the
     *     shader mixes them: (x, y) = world_bump_scale x the map's (x, y) x the detail's z + world_detail_scale x
     *     the detail's (x, y) x the map's z, and z = the two z's multiplied; without one, (x, y) =
     *     world_bump_scale x the map's (x, y) and z stays the map's;
     *   - the normal is x along the frame's first way + y along its second + z along the corner's normal, made
     *     unit length; the frame is world_normal_map's (from the screen slopes of the position and the texture
     *     coordinates, each way of unit length). world_bump_frame turns it about, for tests: bit 0 x the other
     *     way, bit 1 y the other way, bit 2 x and y changed over.
     * The lightmap's up term, the sun's part and the nearby lights see that normal. world_bump_scale 0 (memset
     * draws): as before. NGL_VK_WORLD_BUMP tells a caller that this header has the fields. */
#define NGL_VK_WORLD_BUMP 1
    float world_bump_scale;
    uint32_t world_detail_normal_map;
    float world_detail_scale;
    float world_detail_repeat;
    uint32_t world_bump_frame;
    /* [acct2-bro] 2026-11-12 rn60a: a skin draw's own tint. With skin_tint not all 0, a draw taken as the soldiers'
     * skin (noise_swatch, above) has its base texture also multiplied by it (red, green, blue). The game's pixel
     * shader D2B5785887F9C326 (a soldier's simpler body: the model of three surfaces the game draws from some way
     * off) multiplies its color map by a color compiled into it (c255: 1.11383 1.115 1.04475) and has no sheen and
     * no highlights; it is drawn as the skin with every extra off and this. 0 0 0 (memset draws): as before.
     * NGL_VK_SKIN_TINT tells a caller that this header has the field. */
#define NGL_VK_SKIN_TINT 1
    float skin_tint[3];
    /* [acct2-bro] 2026-11-13 rn69a: the faces the game's own state drops for this draw (its cull mode):
     * NGL_VK_CULL_NONE (0; memset draws: drawn from both sides, as before), NGL_VK_CULL_CW the faces that wind
     * clockwise on the screen (D3DCULL_CW), NGL_VK_CULL_CCW the others (D3DCULL_CCW, the usual back faces). For
     * opaque draws (alpha NGL_VK_ALPHA_NONE or NGL_VK_ALPHA_TEST) only; a blended draw is drawn from both sides as
     * before. NGL_VK_CULL tells a caller that this header has the field. */
#define NGL_VK_CULL 1
    uint32_t cull;
    /* [acct2-bro] 2026-11-13 rn86a: Call of Duty 3's water (its pixel shader 99861CE203379D5B: the island's sea and
     * puddles, and Saint-Lo's, Hostage's, Laison's, The Mace's water). With cod3_water 1 on a draw that is drawn as
     * Call of Duty 2's water (water_cube a cube, the base texture a 2D texture, none of the kinds that rules out),
     * the base texture is the water's ripple normal map, not a height map (x in its alpha, y in its green, as the
     * bumped world's), and the draw keeps its shading and lightmap (NGL_VK_SHADE_LIGHTMAP: lit as the world is).
     * Per pixel, with uv its texture coordinates and e the unit way from the eye to the pixel (the mesh's own space):
     *   - the map is read twice, at uv x cod3_water_ripple[k][0] + (cod3_water_ripple[k][1], cod3_water_ripple[k][2])
     *     for k 0 and 1 (the caller moves the offsets with the time), each read's x and y 2t - 1, and the normal is
     *     n = normalize(the corner's normal + (the two x's added, the two y's added, 0) x cod3_water_bump);
     *   - the light is the draw's own at n (its lightmap's, as the world's); m = e mirrored about n;
     *   - f = cod3_water_fresnel[0] + cod3_water_fresnel[1] x (1 - |e . n|)^cod3_water_fresnel[2], held to 0..1;
     *   - the sky is the cube at m (read at its x, z, y, as the gun metal's), its level of detail biased by
     *     cod3_water_cube_bias;
     *   - color = cod3_water_color x the light x (1 - f) + (the sky x f + max(m . the first light's way, 0) ^
     *     cod3_water_power x the first light's color x how much of the sun reaches) x cod3_water_reflection,
     *     the sun's reach as the world's (the lightmap's alpha x the sun's shadow);
     *   - alpha = 1 - (1 - cod3_water_opacity) x f, the game's form (nearly opaque looking down, the opacity at a
     *     grazing look; [acct2-bro] 2026-11-13 rn86e); a negative cod3_water_opacity o asks for |o| + (1 - |o|) x f
     *     instead (rn86a's form, for a debug comparison).
     * cod3_water 0 (memset draws): Call of Duty 2's water, as before. NGL_VK_COD3_WATER tells a caller that this
     * header has the fields. */
#define NGL_VK_COD3_WATER 1
    uint32_t cod3_water;
    float cod3_water_ripple[2][3];
    float cod3_water_bump;
    float cod3_water_color[3];
    float cod3_water_reflection[3];
    float cod3_water_opacity;
    float cod3_water_fresnel[3];
    float cod3_water_power;
    float cod3_water_cube_bias;
    /* [acct2-bro] 2026-11-15 rn99a: Call of Duty 3's K98 shader (its pixel shader BDA4BB849BDF0C39: the Kar98k, the
     * BAR's wood). With k98 1 on a vehicle_bumped draw (see there; vehicle_normal_scale 1, vehicle_specular_power
     * the shader's power), with E the unit way to the eye's own place and N the bent normal:
     *   - the base texture is multiplied by mix(k98_tint, 1, s), s = t x t x (3 - 2t), t = clamp((N . E - 0.29) x
     *     -4.1841, 0, 1) (the shader's literals): k98_tint where the surface faces the eye, 1 seen edge-on;
     *   - the specular map is multiplied by k98_specular (red, green, blue) before it scales the highlights;
     *   - the light (the rows, the first light's and the point lights' N.L) and the highlights are multiplied by
     *     k98_light_scale, and the light isn't held to 1 for a HELD draw (the shader doesn't hold it).
     * Needs a device that binds six descriptor sets (as vehicle_bumped). k98 0 (memset draws): as before.
     * NGL_VK_K98 tells a caller that this header has the fields. */
#define NGL_VK_K98 1
    uint32_t k98;
    float k98_tint[3];
    float k98_specular[3];
    float k98_light_scale;
    /* [rexglue-native stlo 2026-11-16] with blend NGL_VK_BLEND_DECAL (below): how the draw's pixels use its texture's alpha
     * (NGL_VK_ALPHA_OPAQUE or NGL_VK_ALPHA_TEST), as an opaque draw's `alpha` says. 0 (memset draws): opaque. */
    uint32_t decal_alpha;
    /* [acct2-bro] 2026-11-21 rn101: the normal map's frame on a bumped draw with the nine irradiance rows
     * (irradiance_rows 9), as Call of Duty 3's per-pixel model shaders build it. 0 (memset draws): the two
     * cotangents from the screen slopes, as before (along the slopes of u and of v). 1: the game's (its pixel
     * shader CDBAC6026B525050's instructions 28-52 and its kin; the guns' metal and the K98 the same way from the
     * corners' tangent): T along dP/du (the coordinates' slopes' determinant's sign keeps it along rising u),
     * made square to the normal, and B = T x N, both of unit length, in the mesh's own space (where the game's
     * shaders work). Where the coordinates aren't mirrored B runs along falling v, so the map's green bends the
     * other way from the cotangent pair's. NGL_VK_GAME_BUMP_FRAME tells a caller that this header has the
     * field. */
#define NGL_VK_GAME_BUMP_FRAME 1
    uint32_t game_bump_frame;
    /* [acct2-bro] 2026-11-21 rn102: a metal_cube draw's reflection read with the gradients Call of Duty 3's metal
     * shaders set (CFC45995D1294CCE's instructions 12-15 and 58-90, read whole; 687855C9BA600FC3, 5CA91BD2CD3CBA09,
     * 565BDF8642BC64BC, D680A2FF7F96DC2E and CC31EB0C3D04DBEF the same). 0 (memset draws): metal_cube_blur's shape
     * as before. 1 (with metal_cube_blur above 0): with d the way the cube is read at (R.x, R.z, R.y),
     * L = sqrt(d.y^2 + d.z^2), A = (0, -d.z, d.y) / L and B = (L, -d.x d.y / L, -d.x d.z / L) (both square to d),
     * the horizontal gradient is (du/dx, dv/dx, 0) + s metal_cube_blur A and the vertical (du/dy, dv/dy, 0) +
     * t metal_cube_blur B, u and v the base coordinates, s and t the signs of A and B against those slopes.
     * [acct2-bro] 2026-11-21 rn104: 1 reads the cube at d over its longest part (the direction the emulator
     * makes of the game's face coordinates, so the gradients span what they span there), s and t +1 where the
     * dot is 0 (the game's sgt - sgt of it plus 1e-16).
     * NGL_VK_METAL_CUBE_GAME_GRADIENTS tells a caller that this header has the field. */
#define NGL_VK_METAL_CUBE_GAME_GRADIENTS 1
    uint32_t metal_cube_game_gradients;
    /* [acct2-bro] 2026-11-22 rn111: a shiny draw's strength and tint (env_texture above, without a normal map), as
     * Call of Duty 3's B0D2C2278FE3586C has them (the bullets on a belt, the shotgun's shells; its last lines read):
     *   color = (light x base + env_strength x environment x mask) x env_tint
     * env_strength 0 (memset draws): the environment times the mask added as it is and nothing tinted, as before.
     * Above 0, env_tint is used as given (set it to 1 1 1 for none). Only on draws with env_texture and no
     * normal_map, blend_texture or lightmap that are none of the kinds with numbers of their own in the slot (the
     * fabric's, the glass, the waters, the lookups, the light grid, the detail map); the two ride in the draw's
     * slot (its last vec4), which such a draw then always has. NGL_VK_ENV_STRENGTH tells a caller that this header
     * has them. */
#define NGL_VK_ENV_STRENGTH 1
    float env_strength;
    float env_tint[3];
    /* [acct2-bro] 2026-11-22 rn115a: an alpha-tested draw's own test (alpha NGL_VK_ALPHA_TEST): its pixels are drawn
     * where the texture's alpha is at or above alpha_cut (0 to 1; k / 255 keeps the texels of k and up, the test of
     * the games' shaders), in the picture and in the sun's shadow map alike. Call of Duty 3's SpeedTree leaves cut
     * each level so (84 of 255 fully in, up to 255 as a level fades out for the next). 0 (memset draws): above one
     * half, as before. [rexglue-native thread2] 2026-12-01 drawcut: taken as the draw's own test below (cut_func;
     * the same pixels: GREATER alpha_cut - 0.5 / 255) whatever its lights (it rode in the fourth light's place in
     * the push constants and was dropped on a draw with four). NGL_VK_ALPHA_CUT tells a caller that this header has
     * the field. */
#define NGL_VK_ALPHA_CUT 1
    float alpha_cut;
    /* [acct2-bro] 2026-11-22 SP lane, defect E: the multiplayer scopes' tinted glass (the Springfield's and the scoped
     * Kar98k's lens: Call of Duty 3's pixel shader D464FD2ECA69C5E4, effect "standard_12", over its vertex shader
     * 136BEC0F23AFBC5A, which lights it). A draw of rn40's glass (lens_cube a cube, a color map, lit 1, shading
     * NGL_VK_SHADE_LIGHT, no normal map, environment map or second texture) with lens_opaque 2 is drawn so:
     *   light = the irradiance rows + lens_sun_color x N.L + the nearby point lights (as the glass's, unshadowed)
     *   highlights = of power lens_power from that sun and the nearby point lights (as the glass's)
     *   color = (the color map x lens_color_scale x light
     *            + the tint map x lens_tint x (the cube x lens_reflection + highlights)) x lens_out_scale,
     *   alpha = the color map's alpha x lens_color_scale (at most 1);
     * the cube along the eye's reflection about the normal plus lens_cube_bias, as the glass's. lens_tint_map is the
     * tint map (a 2D texture from ngl_vk_texture, read at the color map's coordinates; 0: white). lens_shadow_floor
     * and lens_shadow_fade are not read for it, nor lens_show. The shader's numbers: lens_color_scale c252.x (1.519),
     * lens_tint c255.xyz (0.161504 0.291734 0.392), lens_reflection c255.w (4), lens_out_scale c254.zyx (0.42
     * 0.410837 0.4053); the vertex shader's power c255.z (200). Blended or not as the draw's alpha and blend say (the
 * scopes': NGL_VK_BLEND_PREMULTIPLIED, below). Where the
     * device binds fewer than six descriptor sets, as before (not the glass). lens_opaque 0 or 1 (memset draws): as
     * before. NGL_VK_LENS_TINTED tells a caller that this header has the fields. */
#define NGL_VK_LENS_TINTED 1
    uint32_t lens_tint_map;
    float lens_color_scale;
    float lens_out_scale[3];
    /* A weapon camo painted onto the draw before the light falls on it ([camoconv-1221] 2026-12-22; until then the
     * finished pixel was multiplied by the camo's pattern, which lost its colors and its shine). For an opaque draw
     * (alpha NGL_VK_ALPHA_OPAQUE) that doesn't sway (wind); camo_texture 0 (memset draws): no camo.
     *
     * The camo's maps are 2D textures of ngl_vk_texture, ngl_vk_texture_levels or ngl_vk_texture_blocks, 0 for one it
     * doesn't have. They mean what they mean in Black Ops:
     *   camo_texture              the colors; the alpha says how solid the camo is (1) in front of its glow (0);
     *   camo_specular_texture     the color of its shine; the alpha how even (1) or mirrorlike (0) the shine is. With
     *                             it the camo's shine takes the place of the draw's own highlights and reflection;
     *   camo_environment_texture  how much of the shine shows; the alpha how much light reaches the colors;
     *   camo_glow_texture         a light of its own behind the camo: two copies of it, multiplied.
     * All are read at the base texture's coordinates x camo_scale (above 0, at most 64), repeated. What moves is given
     * as how far it has slid by now, in widths of the picture, to the right and down: camo_slide for the first three
     * maps, camo_glow_slides for the glow's two copies (the first's right and down, the second's right and down).
     * camo_strength: how much of the camo shows, above 0 and at most 1. camo_is_paint 1: the draw's own fine detail
     * (its base texture's scratches and seams) shows through the colors.
     * A draw whose numbers are outside these is drawn without its camo, and so is every draw on a GPU that binds fewer
     * than eight descriptor sets. NGL_VK_CAMO tells a caller that this header has ngl_vk_camo_count, NGL_VK_CAMO_PAINT
     * that it has these fields. */
#define NGL_VK_CAMO 1
#define NGL_VK_CAMO_PAINT 1
    uint32_t camo_texture;
    uint32_t camo_specular_texture;
    uint32_t camo_environment_texture;
    uint32_t camo_glow_texture;
    float camo_scale;
    float camo_slide[2];
    float camo_glow_slides[4];
    float camo_strength;
    uint32_t camo_is_paint;
    /* [acct2-bro] 2026-11-28 proven1128: two marks a port may set on its world's draws, read only while the frame's
     * matching choice below is on (ngl_vk_set_far_fade, ngl_vk_set_world_depth_floor); 0 (memset draws, and every
     * draw of a port that never makes those choices): as before. far_fade 1: dissolved before the far plane.
     * world_band 1: drawn through a viewport whose depth starts at the world's floor. NGL_VK_PROVEN1128 tells a
     * caller that this header has the fields and the calls below. */
#define NGL_VK_PROVEN1128 1
    uint32_t far_fade;
    uint32_t world_band;
    /* [acct2-bro] 2026-11-28 bro1128 F5: the draw's own texture filter for its base texture and the 2D textures in
     * sets 1 and 2 (the lightmap, the second and the third texture): NGL_VK_FILTER_POINT (the nearest texel of the
     * nearest level: Direct3D's POINT / POINT / POINT) or NGL_VK_FILTER_BILINEAR (linear inside the nearest level:
     * LINEAR / LINEAR / POINT, Big Red One's nglSetTextureAddressMode flag 2, which every mesh class and the particles
     * set). Any other value (0, memset draws): as before (linear between levels, or the anisotropic sampler). Not
     * while ngl_vk_set_anisotropy's sampler is in use (the player's choice stays), not for cubes. The tags keep a draw
     * that never set the field (left uninitialized) from being read as filtered. NGL_VK_DRAW_FILTER: the field. */
#define NGL_VK_DRAW_FILTER 1
#define NGL_VK_FILTER_POINT 0x464C0001u
#define NGL_VK_FILTER_BILINEAR 0x464C0002u
    uint32_t filter;
    /* [acct2-bro] 2026-11-28 bro1128 F4: with decal_slope_set NGL_VK_DECAL_SLOPE_SET, an NGL_VK_BLEND_DECAL,
     * _DECAL_ALPHA or _DECAL_DEPTH draw's slope factor is decal_slope instead of ngl_vk_set_decal_depth_bias's (the
     * constant stays that one's). Any other decal_slope_set (0, memset draws): as before. */
#define NGL_VK_DRAW_DECAL_SLOPE 1
#define NGL_VK_DECAL_SLOPE_SET 0x44530001u
    uint32_t decal_slope_set;
    float decal_slope;
    /* [acct2-bro] 2026-11-28 rz-on-popv: decal_slope is in the caller's depth convention, as
     * ngl_vk_set_decal_depth_bias's (rz): toward the eye negative in standard Z, positive with
     * ngl_vk_set_reversed_depth(1). ngl_vk hands both to vkCmdSetDepthBias as given (no flip inside), so the constant
     * and a draw's own slope always meet in one convention. */
    /* [acct2-bro] 2026-11-28 bro1128 F3: an alpha test on a blended draw's final alpha (the texture's times the
     * corners', as the NV2A tests its combiners' output; ALPHA_TEST draws test the texture's alone, alpha_cut): with
     * fewer than four lights, final_cut NGL_VK_FINAL_CUT | k (k 1 to 255) keeps the pixels whose final alpha is k / 255
     * or more (Direct3D's ALPHAFUNC GREATER with ALPHAREF k - 1). It wins over alpha_cut. Any other value (0, memset
     * draws): no such test. [rexglue-native thread2] 2026-12-01 drawcut: taken as the draw's own test below (cut_func;
     * the same pixels: GREATER k / 255 - 0.5 / 255 on the final alpha, whatever the alpha mode) whatever its lights. */
#define NGL_VK_FINAL_ALPHA_CUT 1
#define NGL_VK_FINAL_CUT 0x46430000u
    uint32_t final_cut;
    /* [acct2-bro] 2026-11-29 audit C11: how the draw's 2D textures are read past their edges, as the game's own
     * sampler states say (Direct3D's AddressU/V). address: NGL_VK_ADDRESS_TAG in its top 16 bits, then two bits for
     * each texture field at its NGL_VK_ADDRESS_AT_* shift, one of NGL_VK_ADDRESS_*:
     *   AS_BEFORE (0): the sampler clamps at the edge and mesh.frag repeats the coordinates past it, as before;
     *   WRAP (1): repeated, the edge texels blended with the other side's as Direct3D's WRAP blends them (a repeating
     *     sampler; mesh.frag's repeat then changes nothing);
     *   CLAMP (2): the edge texels past the edge (CLAMP); the base texture and (NGL_VK_ADDRESS_BLEND_CLAMP) the second
     *     texture mixed in (blend_texture, set 1, at the lightmap's coordinates, pair_sum's second fetch included),
     *     any other field as before;
     *   BORDER (3): transparent black past the edge (BORDER, border color 0, so an alpha test cuts it away); the base
     *     texture only, any other field as before.
     * A field's code counts for the set it fills (sets 0 to 2: the base texture, then the second texture, the
     * environment map, the normal map or the lightmap, then the third, the mask or the specular map). Any other
     * address (0, memset draws, left uninitialized): every field as before. Cubes are never changed. A draw with its
     * own filter (NGL_VK_FILTER_*) keeps the filter's sets. */
#define NGL_VK_DRAW_ADDRESS 1
#define NGL_VK_ADDRESS_TAG 0xADD50000u
#define NGL_VK_ADDRESS_AS_BEFORE 0u
#define NGL_VK_ADDRESS_WRAP 1u
#define NGL_VK_ADDRESS_CLAMP 2u
#define NGL_VK_ADDRESS_BORDER 3u
#define NGL_VK_ADDRESS_AT_TEXTURE 0
#define NGL_VK_ADDRESS_AT_BLEND_TEXTURE 2
#define NGL_VK_ADDRESS_AT_LIGHTMAP 4
#define NGL_VK_ADDRESS_AT_ENV_TEXTURE 6
#define NGL_VK_ADDRESS_AT_NORMAL_MAP 8
#define NGL_VK_ADDRESS_AT_BLEND_LIGHT 10
#define NGL_VK_ADDRESS_AT_ENV_MASK 12
#define NGL_VK_ADDRESS_AT_SPECULAR_MAP 14
/* [rexglue-native thread2 helper oldclasses] 2026-12-08 (BRO request, blendclamp): CLAMP at
 * NGL_VK_ADDRESS_AT_BLEND_TEXTURE is honored (a textured draw with its blend_texture: mesh.frag reads the second
 * texture unwrapped, so its edge-clamping sampler decides past the edge, as Direct3D's ADDRESSU/V/W 3). A draw that
 * doesn't set CLAMP there is drawn as before. Defined so that a caller can test for it. */
#define NGL_VK_ADDRESS_BLEND_CLAMP 1
    uint32_t address;
    /* [rexglue-native thread2] 2026-12-01 weapon-p1: the game's own filtering for each texture field, as its sampler
     * state asks (Call of Duty 3: the material's MinFilter, MagFilter, MipFilter and MaxAnisotropy). With
     * sampling_tag NGL_VK_SAMPLING_TAG, sampling[NGL_VK_SAMPLING_AT_*] is one byte per field: bit 0 set (the field
     * is told; 0: that field as before), bit 1 its levels' filter nearest (Direct3D's MIPFILTER POINT; 0: linear),
     * bit 2 its magnification and minification nearest (POINT; 0: LINEAR), bits 3-5 the anisotropy it asks for as
     * NGL_VK_ANISO_* (MinFilter ANISOTROPIC with MaxAnisotropy n; 0: none). The draw's address codes (address, when
     * tagged) are kept with it, and ngl_vk_set_anisotropy_floor may raise the anisotropy, never lower it. The
     * anisotropy needs the device's samplerAnisotropy (else none) and a texture with smaller levels (else none: its
     * one level isn't minified across levels). Any other tag (0, memset draws): every field as before, filter and
     * address as those fields say. NGL_VK_DRAW_SAMPLING: the fields. */
#define NGL_VK_DRAW_SAMPLING 1
#define NGL_VK_SAMPLING_TAG 0x53414D50u
#define NGL_VK_SAMPLING_TOLD 1u
#define NGL_VK_SAMPLING_MIP_NEAREST 2u
#define NGL_VK_SAMPLING_NEAREST 4u
#define NGL_VK_SAMPLING_ANISO_SHIFT 3
#define NGL_VK_ANISO_NONE 0u
#define NGL_VK_ANISO_2 1u
#define NGL_VK_ANISO_4 2u
#define NGL_VK_ANISO_8 3u
#define NGL_VK_ANISO_16 4u
#define NGL_VK_SAMPLING_AT_TEXTURE 0
#define NGL_VK_SAMPLING_AT_BLEND_TEXTURE 1
#define NGL_VK_SAMPLING_AT_LIGHTMAP 2
#define NGL_VK_SAMPLING_AT_BLEND_LIGHT 3
#define NGL_VK_SAMPLING_AT_ENV_TEXTURE 4
#define NGL_VK_SAMPLING_AT_ENV_MASK 5
#define NGL_VK_SAMPLING_AT_NORMAL_MAP 6
#define NGL_VK_SAMPLING_AT_SPECULAR_MAP 7
    uint32_t sampling_tag;
    uint8_t sampling[8];
    /* [rexglue-native thread2] 2026-12-01 drawcut (flicker1130/drawcut/DRAWCUT.md): the draw's two alpha tests, each as
     * the game's own compare, independent of each other and of the draw's lights (both ride in the draw's slot of set
     * 3 binding 3, not in the push constants). A pixel is kept only where every test it has holds.
     *   - cut_func / cut_ref / cut_flags: the pixel shader's own kill, on the base texture's alpha (Xenos' kill_* on
     *     the fetched alpha, as Call of Duty 3's foliage and SpeedTree shaders have it), before the shading. Tested on
     *     an NGL_VK_ALPHA_TEST draw (and an NGL_VK_BLEND_DECAL one with decal_alpha NGL_VK_ALPHA_TEST), or on any
     *     draw with NGL_VK_CUT_ANY_MODE. In the picture and in the sun's shadow map.
     *   - alpha_test_func / alpha_test_ref / alpha_test_flags: the fixed-function alpha test (Direct3D's
     *     ALPHATESTENABLE / ALPHAFUNC / ALPHAREF; Xenos' RB_COLORCONTROL and RB_ALPHA_REF; the NV2A's), on the final
     *     alpha (after the corners' alpha, the effects' own alphas and soft depth), whatever the alpha mode. In the
     *     shadow map too where a caster's final alpha is its texture's, its corners' or both multiplied (not for the
     *     glass, the waters or the eyes, whose alpha only the picture's shading makes).
     * A func: 0 (memset draws) none; 1 to 8 Direct3D 9's D3DCMPFUNC numbers (D3DCMP_NEVER 1 to D3DCMP_ALWAYS 8);
     * Xenos' CompareFunction (RB_COLORCONTROL bits 0-2, its ALU compares) is func - 1; the NV2A's (OpenGL's GL_NEVER
     * 0x200 to GL_ALWAYS 0x207) func - 1 + 0x200. Any other value: as 0. Exact on fp32, no tolerance: notequal holds
     * for NaN, the others don't (Direct3D, the SDK's translator). A ref that isn't finite: that test is none.
     * An NGL_VK_ALPHA_TEST draw with neither test (and neither alpha_cut nor final_cut) keeps its texture's alpha above
     * 128 / 255, as before. alpha_cut maps onto the kill (GREATER alpha_cut - 0.5 / 255), final_cut onto the
     * fixed-function test (GREATER k / 255 - 0.5 / 255); cut_func and alpha_test_func win over them.
     * Flags (both): NGL_VK_CUT_ANY_MODE (bit 1, the kill only; the fixed-function test is always any mode),
     * NGL_VK_CUT_ROUND_8BIT (bit 2): the alpha rounded to 8 bits first, floor(alpha x 255 + 0.5) / 255 (the NV2A's
     * test of its 8-bit combiner output); Xenos compares the fp32 value as it is (off for Call of Duty 3).
     * Under MSAA a GREATER/GEQUAL (LESS/LEQUAL) kill on an alpha-tested draw keeps its share of samples by how far the
     * alpha is past ref, as the default test does. NGL_VK_DRAW_CUT tells a caller that this header has the fields. */
#define NGL_VK_DRAW_CUT 1
#define NGL_VK_CUT_NONE 0u
#define NGL_VK_CUT_NEVER 1u
#define NGL_VK_CUT_LESS 2u
#define NGL_VK_CUT_EQUAL 3u
#define NGL_VK_CUT_LEQUAL 4u
#define NGL_VK_CUT_GREATER 5u
#define NGL_VK_CUT_NOTEQUAL 6u
#define NGL_VK_CUT_GEQUAL 7u
#define NGL_VK_CUT_ALWAYS 8u
#define NGL_VK_CUT_ANY_MODE 2u
#define NGL_VK_CUT_ROUND_8BIT 4u
    float cut_ref;
    uint8_t cut_func;
    uint8_t cut_flags;
    uint8_t alpha_test_func;
    uint8_t alpha_test_flags;
    float alpha_test_ref;
    /* [thread2 f1-wind] 2026-12-01: foliage sway (Call of Duty 3's foliage vertex shader 45949C0D5F0EB710). With
     * wind[3] 1, each world coordinate of a corner (its place through world) moves by wind[1] x sin(that coordinate x
     * wind[0] + wind[2]) before view_projection, as the game's shader moves it (its c19.x, c19.y and c19.z x c20.x);
     * every pass that draws the draw (the picture, the MSAA twins, the sun's shadow map) moves it alike. All 0 (the
     * default, and every game that never sets it): no sway, as before. NGL_VK_DRAW_WIND tells a caller the field is
     * here. */
#define NGL_VK_DRAW_WIND 1
    float wind[4];
    /* [rexglue-native thread2 useglow] 2026-12-07: a color added to the draw's finished color before its fog (Call of
     * Duty 3's p_objective effect: the gold pulse on the objective models, w_m1_OBJTV and the rest; its pixel shaders
     * 612A022894C08817 and the NoShadows twin 181E10EC92CA3E8B end with oC0.rgb = lit + Tint x (1 - TEMP2) x pulse).
     * The caller works out the pulse from the game's own Time for this draw, so the color is the frame's: red, green,
     * blue, 0 to 1 each (kept to 1/255 steps on the way to the GPU). All 0 (memset draws): nothing added, as before.
     * Read only after ngl_vk_set_add_color_on(1); off (the default): nothing is added whatever the field holds.
     * NGL_VK_ADD_COLOR tells a caller that this header has the field. Last in the struct (BRO review 2026-12-07), so
     * callers that fill the struct by position or memset it keep every earlier field where it was. */
#define NGL_VK_ADD_COLOR 1
    float add_color[3];
    /* [rexglue-native thread2 vmalign] 2026-12-07 part B (1): a draw that is one of the two levels of detail of a
     * thing while the port crossfades them (Call of Duty 3's cod3_native_fade_lod). Each pixel of such a draw is kept
     * or dropped by a fixed key of its place in the target and the salt (a hash, no frame or time in it): the
     * incoming level keeps the pixels whose key is below lod_alpha, the outgoing level (NGL_VK_LOD_DITHER_OUTGOING)
     * those whose key is at or above it. Both levels of one thing get the same salt and alpha, so each pixel shows
     * exactly one of them. lod_dither: NGL_VK_LOD_DITHER_TAG in the top 16 bits, the outgoing bit, an 8-bit salt;
     * lod_alpha 0 to 1 (kept to 1/1023). Any other tag (0: memset draws, and every game that never sets it): drawn
     * whole, as before. Last in mesh.frag, after everything that takes derivatives, as the far fade. Not read by the
     * shadow pass (a port leaves the outgoing level out of the casters). NGL_VK_LOD_DITHER: the fields are here. */
#define NGL_VK_LOD_DITHER 1
#define NGL_VK_LOD_DITHER_TAG 0x4C440000u
#define NGL_VK_LOD_DITHER_OUTGOING 0x8000u
#define NGL_VK_LOD_DITHER_SALT_MASK 0x00FFu
    uint32_t lod_dither;
    float lod_alpha;
    /* [rexglue-native thread2 helper impactmark] 2026-12-07: 1: the corners' red, green and blue are floats, in
     * the lightmap's u, v and the normal's x (0 to 1 each, as a vertex shader's output color), their alpha the
     * D3DCOLOR's; the lightmap's coordinates and the normal are not used then (none, the face's). Call of Duty 3's
     * impact marks: their vertex shader's light sum (7C1946144F8BCC18) is made per corner by the caller and goes on
     * unrounded. 0 (memset draws, every other draw): the D3DCOLOR, as before. Last in the struct, so callers that fill
     * it by position or memset it keep every earlier field where it was. NGL_VK_FLOAT_COLOR: the field is here. */
#define NGL_VK_FLOAT_COLOR 1
    uint32_t float_color;
    /* [rexglue-native thread2 helper oldclasses] 2026-12-08 (BRO effects B3): 1: the draw's color is the sum of two weighted textures,
     * rgba = saturate(t0 x w0 + t1 x w1) (oldclasses batch 2: the game's max_sat), with t0 the base texture
     * (`texture`) at the corners' texture coordinates, t1 the second texture (`blend_texture`) at the corners'
     * lightmap coordinates, read as `address` at NGL_VK_ADDRESS_AT_BLEND_TEXTURE says (CLAMP: clamped at the edge,
     * NGL_VK_ADDRESS_BLEND_CLAMP; anything else: repeated, as every second texture), and w0, w1 the corners' normal x and y (interpolated; the normal is not used for anything else then).
     * That color goes
     * onto the target as `alpha` and `blend` say (NGL_VK_BLEND_ADD: behind + rgb x alpha), and the fixed-function alpha
     * test (alpha_test_func) tests its alpha. The caller sets the shading NGL_VK_SHADE_UNLIT (no fog) and nothing else
     * that shades (no lightmap, environment map, normal map, effect). Big Red One's cdWorld dynamic-light passes, which
     * sum two lights' discs in one pixel shader (their cross terms are lost when drawn as two draws). Opt-in: 0
     * (memset draws, every other draw): as before. Last in the struct. NGL_VK_PAIR_SUM: the field is here. */
#define NGL_VK_PAIR_SUM 1
    uint32_t pair_sum;
    /* [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 4: 1: Call of Duty 3's cdWorldBlend base draw (its
     * Render 0x820E4B80, cod3mp 0x820F6BC0; pixel shaders 0x8200F9A0 and 0x8200FC08):
     *     rgb = saturate(t2 x ((t0 + (t1 - t0) x c.a) x c.rgb)), alpha = saturate(t0.a)
     * each step as the shader's, unfused: add, mad (a multiply, then an add), mul, mul, max_sat. t0 is the base
     * texture (`texture`) at the corners' texture coordinates and t1 the second (`blend_texture`) at their lightmap
     * coordinates, each read as `address` says at NGL_VK_ADDRESS_AT_TEXTURE / AT_BLEND_TEXTURE; c is the corners'
     * color. t2 is `blend_light` at the corners' normal x and y, read unwrapped, so its sampler decides past the edge
     * (the game clamps that stage: the caller sets CLAMP at NGL_VK_ADDRESS_AT_BLEND_LIGHT); with no blend_light the
     * t2 factor is left out (the two-texture shader 0x8200F9A0). The caller sets the shading NGL_VK_SHADE_UNLIT (the
     * shaders read no fog) and nothing else that shades. 0 (memset draws, every other draw): as before. Last in the
     * struct. NGL_VK_WORLD_BLEND: the field is here. */
#define NGL_VK_WORLD_BLEND 1
    uint32_t world_blend;
    /* [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 5: 1: Call of Duty 3's cdWheelMark, the tire tracks
     * (its Render 0x820D4F70, cod3mp 0x820E7118; pixel shader container 0x82004870, cod3mp 0x820048B0, the same
     * bytes), with f the corners' normal x (the vertex shader's o0.z, interpolated as the other corner values) and t
     * the base texture (`texture`, read as `address` says at NGL_VK_ADDRESS_AT_TEXTURE) at the corners' texture
     * coordinates, each step as the shader's, unfused:
     *     red = t.r x f + (1 - f), green = (t.g x f - f) + 1, blue = (t.b x f - f) + 1, alpha = 1
     * The caller sets the shading NGL_VK_SHADE_UNLIT (the shader reads no fog) and nothing else that shades; the
     * game multiplies what's behind by it (NGL_VK_BLEND_PRODUCT). 0 (memset draws, every other draw): as before.
     * Last in the struct. NGL_VK_WHEEL_MARK: the field is here. */
#define NGL_VK_WHEEL_MARK 1
    uint32_t wheel_mark;
    /* [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 7: 1: a blended draw (alpha NGL_VK_ALPHA_BLEND)
     * drops the faces its `cull` names (NGL_VK_CULL_CW: those winding clockwise on the screen, D3DCULL_CW; CCW the
     * others), as Direct3D culls whatever the blending: mesh.frag discards their pixels (the blended pipelines cull
     * nothing). Call of Duty 3's cdWater (its Render 0x820E25B8 sets cull 2 and blends). 0 (memset draws, every other
     * draw): a blended draw is drawn from both sides, as before. Last in the struct. NGL_VK_BLENDED_CULL: the field
     * is here. */
#define NGL_VK_BLENDED_CULL 1
    uint32_t blended_cull;
    /* [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 9: 1: the draw's color is
     *     rgba = saturate((t x c) x 2)
     * each step as the shader's, unfused (mul, mul, max_sat), with t the base texture (`texture`, read as `address`
     * says at NGL_VK_ADDRESS_AT_TEXTURE) at the corners' texture coordinates and c the corners' color in floats: red
     * and green in the lightmap's u and v, blue and alpha in the normal's x and y (interpolated as the other corner
     * values; the lightmap and the normal are not used for anything else then). Call of Duty 3's cdSimpleAlpha pixel
     * shader 0x82004DC8 (c255.x = 2.0), its vertex shader's color made per corner by the caller. The caller sets the
     * shading NGL_VK_SHADE_UNLIT (the shader reads no fog) and nothing else that shades. The alpha tests (cut_func,
     * alpha_test_func) and the blend take that result. 0 (memset draws, every other draw): as before. Last in the
     * struct. NGL_VK_COLOR_TWICE: the field is here. */
#define NGL_VK_COLOR_TWICE 1
    uint32_t color_twice;
    /* [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 9: 1: the draw's color is
     *     rgb = saturate(t0 x n + t1 x c), alpha = 1
     * each step as the shader's, unfused (mul, mad: a multiply then an add, max_sat), with t0 the base texture
     * (`texture`) at the corners' texture coordinates, t1 the second (`blend_texture`) at the corners' lightmap
     * coordinates, each read as `address` says (NGL_VK_ADDRESS_AT_TEXTURE / AT_BLEND_TEXTURE), n the corners' normal
     * (red, green, blue in x, y, z, as floats) and c the corners' color (the D3DCOLOR). Call of Duty 3's
     * cdAirplaneMetal pixel shader 0x82009DF0, its vertex shader's outputs made per corner by the caller (o2 in the
     * normal, o3 in the color, o1 in the lightmap coordinates). The caller sets NGL_VK_SHADE_UNLIT and nothing else
     * that shades. 0 (memset draws, every other draw): as before. Last in the struct. NGL_VK_METAL_SUM: the field is
     * here. */
#define NGL_VK_METAL_SUM 1
    uint32_t metal_sum;
    /* [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 10: 1: the draw's color is
     *     s = saturate(t x c),  rgb = saturate((s.rgb - f) x w + f),  alpha = s.a
     * each step as the shader's, unfused (mul, max_sat, add, mad: a multiply then an add, max_sat), with t the base
     * texture (`texture`, read as `address` says at NGL_VK_ADDRESS_AT_TEXTURE) at the corners' texture coordinates,
     * c the corners' color in floats (red, green in the lightmap's u and v, blue in the normal's x; its alpha 1), w the
     * corners' fog weight in the normal's y, and f = simple_fog_color (one value for the whole draw, carried in the
     * draw's own slot). Call of Duty 3's cdSimple pixel shader 0x8200B000, its vertex shader's outputs (o1, o2.w) made
     * per corner by the caller and o2.rgb = saturate(c16) by the caller in simple_fog_color. The caller sets the shading
     * NGL_VK_SHADE_UNLIT (no other fog) and nothing else that shades. The alpha tests and the blend take that result.
     * 0 (memset draws, every other draw): as before. Last in the struct. NGL_VK_SIMPLE_FOG: the fields are here. */
#define NGL_VK_SIMPLE_FOG 1
    uint32_t simple_fog;
    float simple_fog_color[3];
    /* [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 11: the draw's place in the first half's tail (a
     * game that draws a blended, depth-writing surface inside its opaque list, and opaque surfaces after it: Call of
     * Duty 3's cdWater). NGL_VK_TAIL_WATER: that blended draw (alpha NGL_VK_ALPHA_BLEND, blend NGL_VK_BLEND_ALPHA or
     * NGL_VK_BLEND_ALPHA_DEPTH); NGL_VK_TAIL_AFTER: a draw of a node the game draws after it. While
     * ngl_vk_tail_ready() says so, the first half (draw_meshes' opaque part) draws every draw so marked after all its
     * other draws, in the order given: the NGL_VK_TAIL_WATER ones (with their MSAA twins under MSAA, never written by
     * coverage: their alpha test is the one-sample test), the opaque NGL_VK_TAIL_AFTER ones (as ever: their culling,
     * their camo, their MSAA twins, casting the sun's shadow as before), and the NGL_VK_TAIL_AFTER second
     * layers when ngl_vk_set_msaa_layers puts those in the first half; the blended half then leaves out the
     * NGL_VK_TAIL_WATER ones. Every other NGL_VK_TAIL_AFTER blended draw stays in the blended half, after the water as
     * in the game. 0 (memset draws, every other draw): as before. NGL_VK_TAIL_DRAW: the field is here. */
#define NGL_VK_TAIL_DRAW 1
#define NGL_VK_TAIL_AFTER 1u
#define NGL_VK_TAIL_WATER 2u
    uint32_t tail_draw;
    /* Fog that thins with height, as World at War's vertex shaders make it (read only with a fog start below 0,
     * the exponential fog). Height is the world's third axis. With fog_thinning above 0 the distance the fog is
     * taken from is multiplied by (1 - 2^-h) / h, h = fog_thinning x (the corner's height - fog_eye_height) +
     * 0.000001 (by 1 when that height is within 0.01 of the eye's). fog_distance above 0 fogs every corner as if
     * it were that far in its direction (a sky). All 0 (memset draws, every other draw): as before. Last in the
     * struct. NGL_VK_FOG_HEIGHT: the fields are here. */
#define NGL_VK_FOG_HEIGHT 1
    float fog_thinning;
    float fog_eye_height;
    float fog_distance;
    /* The draw's lamp for this frame (ngl_vk_set_lamps), from 1; its light is added to the draw's other light. 0
     * (memset draws, every other draw): no lamp, and drawn as before. Last in the struct. NGL_VK_LAMP_DRAW: the fields
     * are here.
     * lamp_share says where the share of the lamp that the game worked out beforehand is, and how it meets the shadow
     * map: in the lightmap's alpha (NGL_VK_LAMP_SHARE_LIGHTMAP) or by the way n the surface faces, from lamp_baked
     * (NGL_VK_LAMP_SHARE_NORMAL: lamp_baked[0] + [1..3] . n + [4] n.x n.y + [5] n.y n.z + [6] n.z n.x + [7] n.x n.y n.z,
     * n the normal along the world's axes divided by its largest part, so on the side of a cube around it: eight
     * corners blended): with either, the shadow map takes that share's place as far as its strength says. With
     * NGL_VK_LAMP_SHARE_CONE there is no such share, and it counts as 1 (a pass that adds a lamp's light to a surface
     * already drawn). The lamp's cone counts with all three. */
#define NGL_VK_LAMP_DRAW 1
#define NGL_VK_LAMP_SHARE_LIGHTMAP 0u
#define NGL_VK_LAMP_SHARE_NORMAL 1u
#define NGL_VK_LAMP_SHARE_CONE 2u
    uint32_t lamp;
    uint32_t lamp_share;
    float lamp_baked[8];
    /* Set by ngl_vk itself for a caster of a lamp's shadow map. */
    uint32_t lamp_caster;
};
/* [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 11: ngl_vk_tail_ready: 1 when the pipelines the tail
 * needs exist (with MSAA made: the NGL_VK_TAIL_WATER twins too), so the draws marked tail_draw will be drawn in the
 * tail; 0: they are drawn in their usual places (the caller counts them as not handled). ngl_vk_tail_count: the draws
 * drawn in the tail in the last frame. */
int ngl_vk_tail_ready(void);
uint32_t ngl_vk_tail_count(void);
/* How many draws were painted with a camo since ngl_vk started (for logs and tests) */
uint32_t ngl_vk_camo_count(void);
/* [acct2-bro] 2026-11-28 proven1128: four choices for the frames to come, each 0 until a port makes it, and 0 is
 * exactly the picture before them (so the other games, which never call these, draw as before).
 *  - ngl_vk_set_sun_shadow_fade(share): the sun's shadow fades out over the outer `share` of each map's half width
 *    (by the map's own coordinates: q = the larger of |x| and |y| in the map's clip space, the shadow taken by
 *    saturate((1 - q) / share)); 0 to 0.5, 0: it ends at the map's edge, as before. Read when the maps are set.
 *  - ngl_vk_set_far_fade(far_depth, band): the draws marked far_fade are dissolved by a fixed 4 x 4 pattern of the
 *    target's pixels (no frame or time in it) over the last `band` units of view depth (clip w) before far_depth: a
 *    pixel is kept where saturate((far_depth - depth) / band) is above its pattern step, so at far_depth nothing is
 *    left, as the far plane's cut leaves nothing past it. far_depth 0 (or band 0): none.
 *  - ngl_vk_set_msaa_layers(on): with MSAA, the blended draws with corner_alpha 1 and NGL_VK_BLEND_ALPHA (a world's
 *    second layer mixed in by its corners) are drawn inside the multisampled first half, in the list's order, so each
 *    of their samples meets its first layer's sample at the same place (as one pass of the game's mixes); without
 *    MSAA, or without their pipeline, in the blended half as before. ngl_vk_msaa_layer_count: such draws drawn so in
 *    the last frame.
 *  - ngl_vk_set_world_depth_floor(depth_floor): the draws marked world_band are drawn through the meshes' viewport
 *    with its depth from depth_floor to 1 instead of 0 to 1 (depth = depth_floor + (1 - depth_floor) x z / w, the clip
 *    planes unchanged), so such a world leaves [0, depth_floor) to the scenes squeezed in front of it; 0 to 0.25,
 *    0: none. */
void ngl_vk_set_sun_shadow_fade(float share);
void ngl_vk_set_far_fade(float far_depth, float band);
/* [rexglue-native thread2 useglow] 2026-12-07: whether the draws' add_color is read (1) or every draw's added color is
 * 0 (0, the default). Only a caller that sets add_color on every draw it hands over (Call of Duty 3's ngl_side) turns it
 * on; the other games' callers never call it, so whatever their draws hold there, nothing is added. */
void ngl_vk_set_add_color_on(int on);

/* [rexglue-native thread2] 2026-12-08 drawdist: a second far fade for the lit draws (NGL_VK_SHADE_LIGHT: models, not
 * the lightmapped world): the draws marked far_fade whose shading is NGL_VK_SHADE_LIGHT dissolve over the same band
 * (ngl_vk_set_far_fade's) before far_depth instead of before ngl_vk_set_far_fade's far. far_depth 0, or not above
 * ngl_vk_set_far_fade's far: none (every marked draw by ngl_vk_set_far_fade, as before; the other games never call
 * this). NGL_VK_FAR_FADE_MODELS tells a caller this call exists. */
#define NGL_VK_FAR_FADE_MODELS 1
void ngl_vk_set_far_fade_models(float far_depth);
/* [rexglue-native thread2] 2026-12-08 drawdist part 2 (per split-screen player): the lit draws' far fade by quarter of
 * the target (0 top left, 1 top right, 2 bottom left, 3 bottom right; a pixel's quarter by its place against the
 * target's middle, vk's width and height halved when this is called), for a split screen whose views are halves and
 * quarters (a half view gives both its quarters the same far). Each quarter's far_depth[q] above 0 takes the place of
 * ngl_vk_set_far_fade_models' far for the lit draws drawn there, as that one does (the same band; not above
 * ngl_vk_set_far_fade's far: none). NULL or all 0: none, every lit draw by ngl_vk_set_far_fade_models' far, as before
 * (the other games never call this). Written as ngl_vk_set_far_fade's numbers are; call it again after a target size
 * change. NGL_VK_FAR_FADE_QUARTERS tells a caller this call exists, and is the quarters' count. */
#define NGL_VK_FAR_FADE_QUARTERS 4
void ngl_vk_set_far_fade_models_quarters(const float far_depth[NGL_VK_FAR_FADE_QUARTERS]);
void ngl_vk_set_msaa_layers(int on);
uint32_t ngl_vk_msaa_layer_count(void);
/* [bo1-render] 2026-11-30 C12: the draws given their own lights (ngl_vk_set_meshes): the most one frame has had
 * so far, the limit (ngl_vk_set_draw_light_limit; 0xFFFFFFFF: none), the draws drawn without their own lights because
 * of it, and the frames that had any such draw; any pointer may be NULL. (tr8 merge with drawcut v4: every draw has
 * a slot, so no slot count limits them any more.) */
void ngl_vk_draw_light_stats(uint32_t *peak, uint32_t *limit, uint64_t *refused_draws, uint64_t *refused_frames);
/* [bo1-render] 2026-11-30 C12: at most limit draws given their own lights from the next ngl_vk_set_meshes (0: no
 * limit, the default), so an old limit (4096, 8191) can be compared with none on one build. NGL_VK_C12_SLOTS: this
 * header has both. */
void ngl_vk_set_draw_light_limit(uint32_t limit);
#define NGL_VK_C12_SLOTS 1
void ngl_vk_set_world_depth_floor(float depth_floor);
/* [acct2-bro] 2026-11-13 rn69a: ngl_vk_mesh_draw's cull */
enum {
    NGL_VK_CULL_NONE = 0,
    NGL_VK_CULL_CW = 1,
    NGL_VK_CULL_CCW = 2,
};

/* How a blended mesh draw goes onto what's behind it. */
enum {
    NGL_VK_BLEND_ALPHA,         /* by its alpha: color x alpha + behind x (1 - alpha) */
    NGL_VK_BLEND_ADD,           /* added: behind + color x alpha */
    NGL_VK_BLEND_SUBTRACT,      /* taken away: behind - color x alpha */
    NGL_VK_BLEND_MULTIPLY,      /* [waw-decomp] 2026-11-10: multiplied: behind x color + behind x (1 - alpha), so
                                 * behind x lerp(1, color, alpha) when the color is already times its alpha (decals);
                                 * pulled a little toward the eye (depth bias -1, no slope part) to stay on its surface;
                                 * [rexglue-native thread2] 2026-11-24 rz: +1 with ngl_vk_set_reversed_depth(1) */
};

/* The meshes the next ngl_vk_draw_quads draws first, depth-tested, under the quads (the list is copied;
 * [rexglue-native thread2] 2026-12-01 drawcut: any number, ngl_vk's copy grows to the largest frame and stays:
 * NGL_VK_GROWING_DRAWS). */
#define NGL_VK_GROWING_DRAWS 1
void ngl_vk_set_meshes(const struct ngl_vk_mesh_draw *draws, uint32_t count);

