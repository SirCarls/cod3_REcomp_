// [acct2-bro] 2026-11-22 Camo lane: the camo pass's color (ngl_vk.h camo_texture; src/ngl_vk.c make_camo, draw_camo).
// The factor the picture under it is multiplied by: mix(1, the camo's color / its mean color, strength), so where
// the pattern is as bright as its mean the gun keeps its own color and light, and the pattern's colors show over
// its shading. The pipeline blends DST_COLOR x out + SRC_COLOR x behind (the picture x 2 x out), so the factor goes
// out halved: 0 to 2 fits the UNORM target. The camo is wrapped here (the textures' sampler clamps to the edge),
// read with the unwrapped coordinates' slopes so its level doesn't jump at the seams.
#version 450

layout(set = 0, binding = 0) uniform sampler2D camo_map;

layout(location = 0) in vec2 camo_uv;
layout(location = 1) flat in vec4 strength_mean;   // the strength (0 to 1), then the mean red, green and blue

layout(location = 0) out vec4 color;

// [rexglue-native thread2] 2026-12-01 weapon-p1: the one-pixel depth probe (debug; helpers/weapon/WEAPON.md 1.3;
// ngl_vk.h ngl_vk_debug_zprobe). Only in the NGL_VK_ZPROBE build, which ngl_vk uses only while the probe is on: a
// shader that stores to a buffer needs the device's fragmentStoresAndAtomics, and ngl_vk's own device doesn't turn
// it on, so the store can't sit in the everyday module behind a specialization constant. Every fragment that lands
// on the probed pixel is noted before anything can discard it; with stores and no early_fragment_tests the depth
// test runs after this shader, so the fragments that lose it are noted too. gl_SampleMaskIn, not gl_SampleID:
// reading the sample's number would run the shader once per sample and change the picture being measured.
#ifdef NGL_VK_ZPROBE
layout(set = 3, binding = 4, std430) buffer ZProbe {
    uvec4 pixel_count;      // x, y: the probed pixel (target pixels); z: fragments noted so far; w: room for them
    uvec4 records[];        // two for each fragment (ngl_vk.c zprobe_publish reads them)
} zprobe;

void zprobe_note(uint kind, uint draw_word, uint tint_word, vec3 where)
{
    if (any(notEqual(uvec2(gl_FragCoord.xy), zprobe.pixel_count.xy)))
        return;
    uint at = atomicAdd(zprobe.pixel_count.z, 1u);
    if (at >= zprobe.pixel_count.w)
        return;
    zprobe.records[2u * at] = uvec4(kind | (uint(gl_SampleMaskIn[0]) & 255u) << 8, draw_word,
                                    floatBitsToUint(gl_FragCoord.z), floatBitsToUint(gl_FragCoord.w));
    zprobe.records[2u * at + 1u] = uvec4(tint_word, floatBitsToUint(where));
}
#endif

void main()
{
#ifdef NGL_VK_ZPROBE
    zprobe_note(2u, 0u, 0u, vec3(camo_uv, 0.0));     // kind 2: the camo pass (draw_camo, right after its draw)
#endif
    vec3 camo = textureGrad(camo_map, fract(camo_uv), dFdx(camo_uv), dFdy(camo_uv)).rgb;
    vec3 factor = mix(vec3(1.0), camo / max(strength_mean.yzw, vec3(1.0 / 255.0)), clamp(strength_mean.x, 0.0, 1.0));
    color = vec4(clamp(factor, 0.0, 2.0) * 0.5, 1.0);
}
