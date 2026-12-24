// NGL on Vulkan: a shadow caster's pixels in a shadow map, the sun's (ngl_vk_set_sun_shadow) or a lamp's
// (ngl_vk_set_lamps), depth only. Alpha-tested
// casters keep only the pixels mesh.frag keeps (alpha above one half, or by the draw's own tests: [acct2-bro] rn115a;
// [rexglue-native thread2] 2026-12-01 drawcut), so a tree's leaves cast their own shapes.
#version 450

layout(set = 0, binding = 0) uniform sampler2D base_texture;
// [rexglue-native thread2] 2026-12-01 drawcut: the draws' slots (mesh.frag's DrawLights; the shadow pass binds the
// shadow set, whose binding 3 is the same buffer), for the draw's alpha tests, whatever its lights
layout(std430, set = 3, binding = 3) readonly buffer DrawLights {
    vec4 draw_lights[];
};

layout(location = 1) flat in uvec2 tint_slot;   // mesh.vert: the draw's tint word, its slot number (1 up)
layout(location = 2) in vec2 texture_uv;
layout(location = 7) flat in uvec4 light_toward;    // [thread2 weapon-p1] bits 30-31 of [0]: the base texture's
                                                    // address code (ngl_vk.c push_mesh_draw, as mesh.frag reads it)
layout(location = 4) in vec4 vertex_color;  // drawcut: the corners' alpha, for the fixed-function test (shadow_alpha)
layout(location = 11) flat in uint flags;   // ngl_vk.c's PUSH_*: which of a lamp's caster's sides cast no shadow

const uint DRAW_LIGHT_VEC4S = 32u;          // mesh.frag's (ngl_vk.c's DRAW_LIGHT_FLOATS / 4; f1-wind: was 23)
const uint TINT_AT = 22u;                   // ngl_vk.c's TINT_FLOATS_AT / 4
const uint SHADOW_TINT_TEXTURED = 1u, SHADOW_TINT_ALPHA_TEST = 2u;  // ngl_vk.c's: the shadow pass's two bits
const uint CUT_AT = 20u;                    // mesh.frag's (ngl_vk.c's CUT_FLOATS_AT / 4)
const uint TEST_AT = 21u;                   // mesh.frag's (ngl_vk.c's TEST_FLOATS_AT / 4)
const uint CUT_NONE = 0u, CUT_NEVER = 1u, CUT_LESS = 2u, CUT_EQUAL = 3u, CUT_LEQUAL = 4u, CUT_GREATER = 5u,
           CUT_NOTEQUAL = 6u, CUT_GEQUAL = 7u, CUT_ALWAYS = 8u;     // ngl_vk.h NGL_VK_CUT_*
const uint CUT_ANY_MODE = 2u, CUT_ROUND_8BIT = 4u;                  // ngl_vk.h's cut_flags, alpha_test_flags
const uint DROP_CW = 0x00100000u, DROP_CCW = 0x00200000u;           // mesh.frag's (ngl_vk.c's PUSH_DROP_*)
// ngl_vk.c's SHADOW_ALPHA_*: the alpha the fixed-function test is made on here
const uint SHADOW_ALPHA_NONE = 0u, SHADOW_ALPHA_TEXTURE = 1u, SHADOW_ALPHA_TEXTURE_CORNERS = 2u,
           SHADOW_ALPHA_CORNERS = 3u;

// mesh.frag's DrawTests, draw_tests and cut_keeps, the same lines (a pixel kept here is kept there)
// One test: x its ref, y its compare (0: none), z its flags
struct DrawTests {
    vec3 kill;          // the shader's kill, on the texture's alpha
    vec3 fixed_test;    // the fixed-function alpha test, on the final alpha
    uint marks;
    uint shadow_alpha;
};

// The draw's tests. An alpha-tested draw with neither has the default kill: the texture's alpha above 128 / 255, as
// before (the oak's hardware test).
DrawTests draw_tests(uint slot)
{
    vec4 kill = slot != 0u ? draw_lights[DRAW_LIGHT_VEC4S * (slot - 1u) + CUT_AT] : vec4(0.0);
    vec4 fixed_test = slot != 0u ? draw_lights[DRAW_LIGHT_VEC4S * (slot - 1u) + TEST_AT] : vec4(0.0);
    uint kill_func = uint(kill.y + 0.5), test_func = uint(fixed_test.y + 0.5);
    DrawTests t;

    t.kill = vec3(kill.x, float(kill_func <= CUT_ALWAYS ? kill_func : CUT_NONE), kill.z);
    t.fixed_test = vec3(fixed_test.x, float(test_func <= CUT_ALWAYS ? test_func : CUT_NONE), fixed_test.z);
    t.marks = uint(kill.w + 0.5);
    t.shadow_alpha = uint(fixed_test.w + 0.5);
    if (t.kill.y < 0.5 && t.fixed_test.y < 0.5)
        t.kill = vec3(128.0 / 255.0, float(CUT_GREATER), 0.0);
    return t;
}

// Whether a pixel of alpha `alpha` is kept by the test (ref, func, flags): the compare itself, exact on fp32 (no
// tolerance: the game's kill and Xenos' alpha test compare fp32, ngl_vk.h). GLSL's != is unordered (true for NaN)
// and the others ordered, as Direct3D and the SDK's translator have them. With CUT_ROUND_8BIT the alpha is first
// rounded to 8 bits (the NV2A's), precise so no fused multiply-add moves a half step. No test (0) keeps everything.
bool cut_keeps(float alpha, vec3 cut)
{
    uint func = uint(cut.y + 0.5), flags = uint(cut.z + 0.5);
    precise float a = alpha;

    if ((flags & CUT_ROUND_8BIT) != 0u)
        a = floor(clamp(alpha, 0.0, 1.0) * 255.0 + 0.5) / 255.0;
    switch (func) {
    case CUT_NEVER: return false;
    case CUT_LESS: return a < cut.x;
    case CUT_EQUAL: return a == cut.x;
    case CUT_LEQUAL: return a <= cut.x;
    case CUT_GREATER: return a > cut.x;
    case CUT_NOTEQUAL: return a != cut.x;
    case CUT_GEQUAL: return a >= cut.x;
    default: return true;   // CUT_ALWAYS, and none
    }
}

void main()
{
    if (((flags & DROP_CW) != 0u && gl_FrontFacing) || ((flags & DROP_CCW) != 0u && !gl_FrontFacing))
        discard;    // (never the sun's casters: only blended draws have these, and those cast no sun shadow)
    // drawcut: the kill on the texture's alpha as mesh.frag's (an untextured caster's alpha is 1, as mesh.frag's tint
    // color's); the fixed-function test on the alpha ngl_vk.c says this pass can make as mesh.frag's final alpha (the
    // texture's, the corners', or both multiplied), none where only the picture's shading makes it
    // drawcut v4: the draw's slot is its first instance (mesh.vert's tint_slot.y); whether it samples its texture and
    // is alpha-tested (draw_shadow's first instance before) are the slot's shadow bits (ngl_vk.c put_tint)
    uint slot = tint_slot.y;
    uint shadow_bits = slot != 0u ? uint(draw_lights[DRAW_LIGHT_VEC4S * (slot - 1u) + TINT_AT].z + 0.5) : 0u;
    bool textured = (shadow_bits & SHADOW_TINT_TEXTURED) != 0u;
    bool alpha_tested = (shadow_bits & SHADOW_TINT_ALPHA_TEST) != 0u;
    DrawTests tests = draw_tests(slot);
    uint kill_flags = uint(tests.kill.z + 0.5);
    bool kill_tested = tests.kill.y > 0.5 && (alpha_tested || (kill_flags & CUT_ANY_MODE) != 0u);
    bool fixed_tested = tests.fixed_test.y > 0.5 && tests.shadow_alpha != SHADOW_ALPHA_NONE;
    // the texture repeats and the sampler clamps: wrapped as mesh.frag does, with the unwrapped derivatives (taken
    // before the branch, so they are defined for every pixel of the quad)
    // [rexglue-native thread2] 2026-12-01 weapon-p1 (FOLIAGE.md F4c): as mesh.frag's base_addressed: a texture the
    // game clamps or borders (address code 2 or 3) read through its own sampler unwrapped, so it casts the shape the
    // picture shows; the rest wrapped as before (tr8: merged onto drawcut's tests)
    bool unwrapped = (light_toward[0] >> 30) >= 2u;
    vec2 uv = unwrapped ? texture_uv : fract(texture_uv);
    vec2 slope_x = dFdx(texture_uv), slope_y = dFdy(texture_uv);
    float texture_alpha = (kill_tested || fixed_tested) && textured
                          ? textureGrad(base_texture, uv, slope_x, slope_y).a : 1.0;

    if (kill_tested && !cut_keeps(texture_alpha, tests.kill))
        discard;
    if (fixed_tested) {
        float final_alpha = tests.shadow_alpha == SHADOW_ALPHA_TEXTURE ? texture_alpha
                          : tests.shadow_alpha == SHADOW_ALPHA_TEXTURE_CORNERS ? texture_alpha * vertex_color.a
                                                                               : vertex_color.a;

        if (!cut_keeps(final_alpha, tests.fixed_test))
            discard;
    }
}
