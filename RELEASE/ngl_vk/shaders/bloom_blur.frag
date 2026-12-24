// [cod2-native] 2026-11-24 NGL on Vulkan: one of the IW engine's bloom blurs (ngl_vk_set_bloom). Call of Duty 2's
// filter_symmetric_N (its pixel shader AAAB69EB73A965B2 for N = 7; the PC copy's lib/filter_symmetric_small/_large):
// up to eight tap pairs, each at plus and minus its place, times its weight. The game draws them down, then across,
// with the places and weights in its pixel constants c8 on; the native side hands them over as they were.
// A tap past the target's edge is left out and the others make up for its weight, as in glow_blur.frag: the bloom and
// the sky bleed keep their strength up to the picture's edge.
#version 450

layout(location = 0) in vec2 picture_uv;
layout(location = 0) out vec4 color;

layout(set = 0, binding = 0) uniform sampler2D glow;            // the pass before this one

layout(push_constant) uniform Push {
    vec4 taps[8];       // each: xy its place in the glow's 0..1, w its weight; weight 0: no tap
} push;

bool inside_target(vec2 at)
{
    return all(greaterThanEqual(at, vec2(0.0))) && all(lessThanEqual(at, vec2(1.0)));
}

void main()
{
    vec4 sum = vec4(0.0);
    float whole = 0.0, kept = 0.0;      // the weight of all taps, and of those inside

    for (int i = 0; i < 8; i++) {
        if (push.taps[i].w == 0.0)
            continue;
        for (int side = -1; side <= 1; side += 2) {
            vec2 at = picture_uv + float(side) * push.taps[i].xy;

            whole += push.taps[i].w;
            if (inside_target(at)) {
                sum += push.taps[i].w * textureLod(glow, at, 0.0);
                kept += push.taps[i].w;
            }
        }
    }
    // Away from the edges both are the same sum, so nothing is scaled there.
    color = kept == whole || kept == 0.0 ? sum : sum * (whole / kept);
}
