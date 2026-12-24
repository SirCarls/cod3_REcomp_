// A lamp's light on a pixel (ngl_vk.h ngl_vk_set_lamps; src/scene/lamp_lights.h writes the rows read here). Included by
// mesh.frag, which declares object_position before it.

// Every lamp's shadow map, each in a square of its own, compared as it is read (1: nothing nearer the lamp).
layout(set = 3, binding = 5) uniform sampler2DShadow lamp_maps;
// Row 0: x, where the draws' rows start. Then the lamps, LAMP_ROWS rows each, then the falloff curves' colors, then the
// draws, LAMP_DRAW_ROWS rows for each slot number (from 1); only a draw with a lamp has its rows written.
layout(std430, set = 3, binding = 6) readonly buffer LampRows {
    vec4 lamp_rows[];
};

const uint LAMP = 0x02000000u;              // ngl_vk.c's PUSH_LAMP: the draw has a lamp
const uint LAMP_ROWS = 9u;                  // LampLights::kLampRows
const uint LAMP_PLACE = 0u;                 // place, 1 / radius
const uint LAMP_COLOR = 1u;                 // color, 1 with a shadow map
const uint LAMP_DIRECTION = 2u;             // direction, the falloff curve's first row
const uint LAMP_CONE = 3u;                  // scale, offset, power, the shadow's strength
const uint LAMP_TO_MAP = 4u;                // four rows: x, y, z and w of the map's clip space
const uint LAMP_SQUARE = 8u;                // the map's corner in lamp_maps and its side, in texels
const uint LAMP_DRAW_ROWS = 6u;             // LampLights::kDrawRows
const uint LAMP_DRAW_NAMES = 0u;            // the lamp's first row, NGL_VK_LAMP_SHARE_*, the falloff curve's length
const uint LAMP_DRAW_TO_EYE = 1u;           // three rows: the mesh's space to x, y and z from the eye
const uint LAMP_DRAW_BAKED = 4u;            // the baked share by the way n faces: 1, x, y, z; then xy, yz, zx, xyz
const uint LAMP_SHARE_LIGHTMAP = 0u, LAMP_SHARE_NORMAL = 1u, LAMP_SHARE_CONE = 2u;     // NGL_VK_LAMP_SHARE_*

// The falloff curve at a share of the radius, blended between its two nearest colors as a clamped picture is.
vec3 lamp_falloff(uint first, float count, float share)
{
    float at = share * count - 0.5;
    float low = floor(at);
    uint before = uint(clamp(low, 0.0, count - 1.0)), after = uint(clamp(low + 1.0, 0.0, count - 1.0));

    return mix(lamp_rows[first + before].rgb, lamp_rows[first + after].rgb, at - low);
}

// The four texels around a corner of the lamp's square, each 1 when nothing in it is nearer the lamp than `depth`. The
// corner is held inside the square: the next lamp's map lies beside it.
vec4 lamp_map_read(vec3 square, vec2 corner, float depth)
{
    vec2 texel = square.xy + clamp(corner, 1.0, square.z - 1.0);

    return textureGather(lamp_maps, texel / vec2(textureSize(lamp_maps, 0)), depth);
}

// How much of the lamp its shadow map lets through to a place, 0 to 1: the share of a square around it, two texels
// wide, that lets it through; each texel counts by the part of it that lies in the square. (The console's shaders read
// the same three by three texels and weigh them the same way.) The weights are worked out here, not by the texture
// unit, whose steps differ from one graphics card to the next.
float lamp_shadow(uint lamp, vec3 place)
{
    vec4 p = vec4(place, 1.0);
    vec4 clip = vec4(dot(lamp_rows[lamp + LAMP_TO_MAP], p), dot(lamp_rows[lamp + LAMP_TO_MAP + 1u], p),
                     dot(lamp_rows[lamp + LAMP_TO_MAP + 2u], p), dot(lamp_rows[lamp + LAMP_TO_MAP + 3u], p));

    if (clip.w <= 0.0)      // beside or behind the lamp, where its cone is 0
        return 1.0;
    vec2 uv = vec2(0.5 + 0.5 * clip.x / clip.w, 0.5 - 0.5 * clip.y / clip.w);
    float depth = clip.z / clip.w;
    vec3 square = lamp_rows[lamp + LAMP_SQUARE].xyz;
    vec2 at = uv * square.z, corner = floor(at), into = at - corner;
    vec4 reads = lamp_map_read(square, corner, depth) + lamp_map_read(square, corner + vec2(1.0, 0.0), depth) +
                 lamp_map_read(square, corner + vec2(0.0, 1.0), depth) + lamp_map_read(square, corner + 1.0, depth);

    // textureGather's order: below left, below right, above right, above left
    return 0.25 * dot(reads, vec4((1.0 - into.x) * into.y, into.x * into.y, into.x * (1.0 - into.y),
                                  (1.0 - into.x) * (1.0 - into.y)));
}

// The share of the lamp that the game worked out for this surface beforehand.
float lamp_baked_share(uint draw, uint share_kind, vec3 normal, float lightmap_share)
{
    if (share_kind == LAMP_SHARE_LIGHTMAP)
        return lightmap_share;
    vec4 single = lamp_rows[draw + LAMP_DRAW_BAKED], product = lamp_rows[draw + LAMP_DRAW_BAKED + 1u];
    vec3 n = normal / max(max(abs(normal.x), abs(normal.y)), abs(normal.z));    // out to the side of a cube

    return clamp(single.x + dot(single.yzw, n) + dot(product.xyz, vec3(n.x * n.y, n.y * n.z, n.z * n.x)) +
                 product.w * n.x * n.y * n.z, 0.0, 1.0);
}

// The lamp's light on this pixel. normal: the surface's, in the mesh's own space; lightmap_share: its lightmap's alpha.
vec3 lamp_light(uint slot, vec3 normal, float lightmap_share)
{
    uint draw = uint(lamp_rows[0].x) + LAMP_DRAW_ROWS * (slot - 1u);
    vec4 names = lamp_rows[draw + LAMP_DRAW_NAMES];
    uint lamp = uint(names.x), share_kind = uint(names.y);
    vec4 to_x = lamp_rows[draw + LAMP_DRAW_TO_EYE], to_y = lamp_rows[draw + LAMP_DRAW_TO_EYE + 1u],
         to_z = lamp_rows[draw + LAMP_DRAW_TO_EYE + 2u];
    vec3 place = vec3(dot(to_x, vec4(object_position, 1.0)), dot(to_y, vec4(object_position, 1.0)),
                      dot(to_z, vec4(object_position, 1.0)));
    vec3 world_normal = vec3(dot(to_x.xyz, normal), dot(to_y.xyz, normal), dot(to_z.xyz, normal));
    vec4 source = lamp_rows[lamp + LAMP_PLACE], shine = lamp_rows[lamp + LAMP_COLOR],
         direction = lamp_rows[lamp + LAMP_DIRECTION], cone = lamp_rows[lamp + LAMP_CONE];
    vec3 to_lamp = source.xyz - place;
    float away = length(to_lamp);

    if (away <= 0.0 || dot(world_normal, world_normal) <= 0.0)
        return vec3(0.0);
    to_lamp /= away;
    world_normal = normalize(world_normal);

    float facing = clamp(dot(to_lamp, world_normal), 0.0, 1.0);
    float along = clamp(dot(to_lamp, direction.xyz) * cone.x + cone.y, 0.0, 1.0);

    if (along <= 0.0)       // outside the cone
        return vec3(0.0);
    // the shadow map takes the baked share's place, as far as its strength says (it comes and goes over a second)
    float reaching = share_kind == LAMP_SHARE_CONE
                         ? 1.0 : lamp_baked_share(draw, share_kind, world_normal, lightmap_share);
    if (shine.w > 0.5)
        reaching = mix(reaching, lamp_shadow(lamp, place), cone.w);
    reaching *= pow(along, cone.z);
    return shine.rgb * facing * lamp_falloff(uint(direction.w), names.z, clamp(away * source.w, 0.0, 1.0)) * reaching;
}
