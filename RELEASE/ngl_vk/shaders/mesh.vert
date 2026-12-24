// NGL on Vulkan: 3D meshes, with their base texture, lit by their lightmap, their corners' colors or the scene's light.
#version 450

// [rexglue-native thread2] 2026-12-01 weapon-p1: cross-pass invariance (helpers/weapon/WEAPON.md section 1). The
// second layers, the MSAA twins and the guns painted with a camo draw these corners again in other pipelines and test
// them nearer-or-level against this pass's depth. Without `invariant` Vulkan doesn't promise two pipelines the same
// position bits (a driver may fuse the matrix's multiply-adds differently in each module), so a second pass lost
// pixels where the two depths differed by an ulp. `precise` keeps those multiply-adds unfused (SPIR-V NoContraction)
// so every module rounds them alike on every driver. NGL_VK_LOOSE_POSITION, proof only (removed at landing): the
// build without them, as before.
#ifndef NGL_VK_LOOSE_POSITION
invariant gl_Position;
precise gl_Position;
#endif

layout(location = 0) in vec3 position;      // the mesh's own space
layout(location = 1) in vec2 uv;            // the base texture's coordinates
layout(location = 2) in vec2 lightmap_uv;   // the lightmap's (cdWorld)
layout(location = 3) in vec4 color;         // a D3DCOLOR, read as blue, green, red, alpha bytes: rgba here
layout(location = 4) in vec3 normal;        // the mesh's own space; 0, 0, 0: none

// Direct3D's row-vector matrices: the world-view-projection row by row, read into a GLSL mat4 as its transpose, so
// matrix * vector here is Direct3D's vector * matrix.
layout(push_constant) uniform Draw {
    mat4 world_view_projection;
    vec3 fog;               // start and end (distances from the eye), the amount at the end; end <= start: no fog
    uint fog_color;         // red, green, blue bytes, then the amount before the start as a byte
    vec3 ambient;
    uint flags;             // ngl_vk.c's PUSH_*: the scene's light or a fixed one, mirrored, how many more lights,
                            // held to 1; bits 8-15 the draw's MESH_MODE_* bits
    uvec4 toward;           // the way toward each light in the mesh's own space, x, y, z 10 bits each, signed
    uvec4 light_colors;     // each light's color, red, green, blue 10 bits each, 0 to 4
} draw;

// [rexglue-native thread2] 2026-11-24 rz: 1 with ngl_vk_set_reversed_depth (ngl_vk.c reversed_depth_shaders; never
// for the shadow casters, whose light keeps standard Z): the matrix's depth row (z) grows toward the eye, not away;
// 0 (the default): away from it, as before
layout(constant_id = 1) const int REVERSED_DEPTH = 0;

const uint FLOAT_COLOR = 0x00010000u;   // impactmark: ngl_vk.c's PUSH_FLOAT_COLOR

layout(location = 0) out vec3 object_position;  // the mesh's own space: the fragment shader's normal comes from it
// [rexglue-native thread2] 2026-12-01 drawcut v4: x the draw's tint word, y its slot number (1 up; see below)
layout(location = 1) flat out uvec2 tint_slot;
layout(location = 2) out vec2 texture_uv;
layout(location = 3) out vec2 lightmap_texture_uv;
layout(location = 4) out vec4 vertex_color;
layout(location = 5) out float fog_amount;
layout(location = 6) flat out vec3 fog_rgb;
layout(location = 7) flat out uvec4 light_toward;
layout(location = 8) flat out uvec4 light_colors;
layout(location = 9) flat out vec3 ambient;
layout(location = 10) out vec3 vertex_normal;
layout(location = 11) flat out uint flags;
layout(location = 12) flat out vec4 eye_x;     // the world-view-projection's rows for x, y and w, each of unit length:
layout(location = 13) flat out vec4 eye_y;     // a normal in the mesh's space turned toward the eye (shiny surfaces);
layout(location = 14) flat out vec4 eye_w;     // their w's: the eye's place in the mesh's own space (x, y, z)
layout(location = 15) out vec4 shadow_position;   // in the sun's shadow map's clip space (mesh.frag's sun_reaching)

// The sun's shadow (ngl_vk_set_sun_shadow): the camera's clip space to the light's, Direct3D's row by row like the
// world-view-projection; then the bias and a texel (read by mesh.frag)
layout(set = 3, binding = 1) uniform Shadow {
    mat4 lookup;
    vec4 bias_texel;
} shadow;

// [rexglue-native thread2] 2026-12-01 drawcut v4: the draws' slots (ngl_vk.c set_meshes; mesh.frag's DrawLights). The
// draw's slot number is its first instance (a whole word: gl_InstanceIndex = firstInstance for its one instance, core
// Vulkan 1.0, no shaderDrawParameters needed); the slot's vec4 22 holds the tint word that rode in there before, as
// two 16-bit halves (ngl_vk.c put_tint)
layout(std430, set = 3, binding = 3) readonly buffer DrawLights {
    vec4 draw_lights[];
};
const uint DRAW_LIGHT_VEC4S = 32u;          // ngl_vk.c's DRAW_LIGHT_FLOATS / 4 ([thread2 f1-wind]: was 23)
const uint TINT_AT = 22u;                   // ngl_vk.c's TINT_FLOATS_AT / 4
const uint WIND_AT = 23u;                   // [thread2 f1-wind] ngl_vk.c's WIND_FLOATS_AT / 4 (vec4s 23 to 29)
const uint FOG_HEIGHT_AT = 30u;             // ngl_vk.c's FOG_HEIGHT_FLOATS_AT / 4 (vec4s 30 and 31)

// [thread2 f1-wind] 2026-12-01: the game's foliage sway (vertex shader 45949C0D5F0EB710, instructions 8-18; read in
// rexglue-native/stlo/dump24): the corner's world place p (c16..c18 there; here the slot's world columns), then each
// axis p_i + c19.y sin(p_i c19.x + c19.z c20.x) before the view-projection. The shader takes the sine as Xenos does,
// of a phase brought into -pi..pi first: frac(phase x 1/(2 pi) + 0.5) x 2 pi - pi (its c255.w, c255.z, c254.y,
// c254.x; the literals as grass.vert's c254, the same compiler's). The move goes back into the mesh's own space
// through the world's inverse, so the world-view-projection draws it: every pipeline built on this module (the
// picture, the MSAA twins, the second layers, the sun's shadow casters) moves the corner alike. wind.w 0: no sway,
// the corner as before.
vec3 swayed(vec3 corner, uint slot)
{
    if (slot == 0u)
        return corner;
    uint at = DRAW_LIGHT_VEC4S * (slot - 1u) + WIND_AT;
    vec4 wind = draw_lights[at + 6u];
    if (wind.w == 0.0)
        return corner;
    vec4 x = draw_lights[at], y = draw_lights[at + 1u], z = draw_lights[at + 2u];
    vec3 world = vec3(dot(x.xyz, corner) + x.w, dot(y.xyz, corner) + y.w, dot(z.xyz, corner) + z.w);
    vec3 phase = world * wind.x + wind.zzz;                             // 11: mad by c19.x, + c19.z c20.x
    phase = fract(phase * 0.159155 + 0.5) * 6.28319 - 3.14159;          // 12-14
    vec3 move = wind.y * sin(phase);                                    // 15-18 (c19.y; the add below)
    vec3 back = vec3(dot(draw_lights[at + 3u].xyz, move), dot(draw_lights[at + 4u].xyz, move),
                     dot(draw_lights[at + 5u].xyz, move));
    return corner + back;
}

// The distance the exponential fog is taken from, for a draw whose fog thins with height (ngl_vk.h fog_thinning,
// fog_distance), as World at War's vertex shaders make it (PC vs_3_0_1bf3bd57; the sky's, vs_3_0_298e6ace):
// h = thinning x (height above the eye) + 0.000001, the distance x (1 - 2^-h) / h. A sky takes every corner as
// that far in its direction. Other draws: the distance as it is.
float distance_in_fog(float eye_distance, vec3 corner, uint slot)
{
    if (slot == 0u)
        return eye_distance;
    uint at = DRAW_LIGHT_VEC4S * (slot - 1u) + FOG_HEIGHT_AT;
    vec4 numbers = draw_lights[at + 1u];     // thinning, sky distance, used
    if (numbers.z == 0.0)
        return eye_distance;
    vec4 row = draw_lights[at];
    float height = dot(row.xyz, corner) + row.w;
    if (numbers.y > 0.0) {
        height *= eye_distance > 0.0 ? numbers.y / eye_distance : 0.0;
        eye_distance = numbers.y;
    }
    if (numbers.x <= 0.0 || abs(height) <= 0.01)
        return eye_distance;
    float halvings = numbers.x * height + 0.000001;
    return eye_distance * (1.0 - exp2(-halvings)) / halvings;
}

void main()
{
    uint c = draw.fog_color;

    object_position = position;
    flags = draw.flags;
    // [rexglue-native-world] 2026-11-11 w1: the billboard bit (ngl_vk.c's PUSH_BILLBOARD) is read here only
    flags &= 0x7FFFFFFFu;
    flags &= ~FLOAT_COLOR;      // impactmark: read here only, as the billboard bit
    light_toward = draw.toward;
    light_colors = draw.light_colors;
    vertex_normal = normal;
    {   // the rows of the matrix's first three columns: GLSL's m * v here, so row r is (m[0][r], m[1][r], m[2][r])
        mat4 m = draw.world_view_projection;
        vec3 x = vec3(m[0][0], m[1][0], m[2][0]), y = vec3(m[0][1], m[1][1], m[2][1]);
        vec3 w = vec3(m[0][3], m[1][3], m[2][3]);
        // [rexglue-native] 2026-11-09: the eye's place in the mesh's own space (the fabric's sheen and highlights,
        // mesh.frag): the point where clip x, y and w are all 0, x . e + m[3][0] = y . e + m[3][1] = w . e + m[3][3] = 0.
        // A projection without perspective has no such point (w is the same everywhere): then a point far back along
        // the depth row (z), so the way toward the eye is the same for every pixel, as it is there.
        vec3 z = vec3(m[0][2], m[1][2], m[2][2]);
        mat3 rows = transpose(mat3(x, y, w));       // rows * e = (x . e, y . e, w . e)
        float scale = length(x) * length(y) * length(w);
        // [rexglue-native thread2] 2026-11-24 rz: reversed, z grows toward the eye: the point far along it, not back
        vec3 back = 1e6 * (dot(z, z) > 0.0 ? normalize(z) : vec3(0.0, 0.0, 1.0));
        vec3 eye = scale > 0.0 && abs(determinant(rows)) > 1e-6 * scale
                   ? inverse(rows) * -vec3(m[3][0], m[3][1], m[3][3])
                   : (REVERSED_DEPTH != 0 ? position + back : position - back);

        eye_x = vec4(dot(x, x) > 0.0 ? normalize(x) : vec3(0.0), eye.x);
        eye_y = vec4(dot(y, y) > 0.0 ? normalize(y) : vec3(0.0), eye.y);
        eye_w = vec4(dot(w, w) > 0.0 ? normalize(w) : vec3(0.0), eye.z);
    }
    // [rexglue-native-world] 2026-11-11 w1: a card turned to face the view (ngl_vk.h billboard; Call of Duty 3's
    // SpeedTree leaves): its lightmap coordinates are the corner's offset across and up the view, in the mesh's own
    // units. The view's right in the mesh's space is the way that leaves clip y and w alone (the cross product of the
    // matrix's y and w rows), its up the way that leaves clip x and w alone; each turned to make clip x (y) grow. A
    // projection without perspective (the sun's shadow map) has no w row: its depth row (z) stands in for it.
    vec3 placed = swayed(position, uint(gl_InstanceIndex));   // [thread2 f1-wind] the sway (none: position)
    if ((draw.flags & 0x80000000u) != 0u) {
        mat4 m = draw.world_view_projection;
        vec3 x = vec3(m[0][0], m[1][0], m[2][0]), y = vec3(m[0][1], m[1][1], m[2][1]);
        vec3 z = vec3(m[0][2], m[1][2], m[2][2]), w = vec3(m[0][3], m[1][3], m[2][3]);
        vec3 ahead = dot(w, w) > 1e-6 * dot(x, x) ? w : z;
        vec3 right = cross(y, ahead), up = cross(ahead, x);
        right = dot(right, right) > 0.0 ? normalize(right) * (dot(right, x) < 0.0 ? -1.0 : 1.0) : vec3(0.0);
        up = dot(up, up) > 0.0 ? normalize(up) * (dot(up, y) < 0.0 ? -1.0 : 1.0) : vec3(0.0);
        placed += right * lightmap_uv.x + up * lightmap_uv.y;
    }
    ambient = draw.ambient;
    {   // drawcut v4: the draw's tint, shading and flags from its slot, the slot passed as its first instance
        uint slot = uint(gl_InstanceIndex);
        vec4 tint_halves = slot != 0u ? draw_lights[DRAW_LIGHT_VEC4S * (slot - 1u) + TINT_AT] : vec4(0.0);

        tint_slot = uvec2(uint(tint_halves.x + 0.5) << 16 | uint(tint_halves.y + 0.5), slot);
    }
    texture_uv = uv;
    lightmap_texture_uv = lightmap_uv;
    vertex_color = color;
    // [rexglue-native thread2 helper impactmark] 2026-12-07: ngl_vk.c's PUSH_FLOAT_COLOR (ngl_vk.h float_color): the
    // corner's red, green and blue as floats in the lightmap's u, v and the normal's x (the impact marks' vertex
    // shader output, 7C1946144F8BCC18's o1), its alpha the D3DCOLOR's; no lightmap and no normal then (the face's)
    if ((draw.flags & FLOAT_COLOR) != 0u) {
        vertex_color = vec4(lightmap_uv, normal.x, color.a);
        lightmap_texture_uv = vec2(0.0);
        vertex_normal = vec3(0.0);
    }
    gl_Position = draw.world_view_projection * vec4(placed, 1.0);   // [thread2 f1-wind] placed: position swayed
    object_position = placed;
    if ((draw.flags & 0x80000000u) != 0u) {     // [rexglue-native-world] 2026-11-11 w1: the turned card's corner
        gl_Position = draw.world_view_projection * vec4(placed, 1.0);
        object_position = placed;
        lightmap_texture_uv = vec2(0.0);
    }
    shadow_position = shadow.lookup * gl_Position;      // only meaningful for draws placed with the camera given
    // linear fog by the distance from the eye (clip w is the view's depth)
    fog_amount = draw.fog.y > draw.fog.x
                 ? mix(float(c >> 24) / 255.0, draw.fog.z,
                       clamp((gl_Position.w - draw.fog.x) / (draw.fog.y - draw.fog.x), 0.0, 1.0))
                 : 0.0;
    // [waw-decomp] 2026-11-10: a start below 0 asks for exponential fog instead, as Call of Duty 2's vertex shaders
    // make it: the amount at the end x (1 - 2^(start x the distance)). Their distance is the length of the corner's
    // place in view space (sqrt of its dot product with itself), the way to the eye itself, not the view's depth
    // (clip w), so it is measured from the eye's place above, in the mesh's own units, times the length of the
    // matrix's w row (a scaled model's scale; 1 for a mesh in the world's units, clip w being the view's depth); a
    // draw without perspective (the eye put far back there) keeps the depth.
    if (draw.fog.x < 0.0) {
        mat4 m = draw.world_view_projection;
        float units = length(vec3(m[0][3], m[1][3], m[2][3]));
        float from_eye = length(position - vec3(eye_x.w, eye_y.w, eye_w.w));
        float eye_distance = from_eye < 1e5 ? from_eye * units : max(gl_Position.w, 0.0);
        // [waw-decomp] 2026-11-23: from fog[1] on (NGL_VK_FOG_START): the amount at the end x
        // (1 - 2^(start x max(the distance - fog[1], 0))); fog[1] 0, as Call of Duty 2 passes, is the old curve,
        // amount x (1 - 2^(start x the distance)), exactly
        eye_distance = distance_in_fog(eye_distance, position, uint(gl_InstanceIndex));
        fog_amount = draw.fog.z * (1.0 - exp2(draw.fog.x * max(eye_distance - draw.fog.y, 0.0)));
    }
    fog_rgb = vec3(float(c & 255u), float((c >> 8) & 255u), float((c >> 16) & 255u)) / 255.0;
    gl_Position.y = -gl_Position.y;         // Direct3D's clip space has y up, Vulkan's down; z is 0..1 in both
}
