// NGL on Vulkan: depth of field and blur, the blurred picture over the sharp one (Call of Duty 3's). The opaque
// meshes' depth (0 near to 1 far) picks how much: by depth from near_depth (none) to far_depth (all), at least
// blanket everywhere, and none where the depth is under keep_depth (what is drawn in front of the world). Blended by
// the alpha written here.
// [acct2-bro] 2026-11-13 rn64a: with a scale above 0 the depth picks as Call of Duty 3's own mix does (its pixel
// shader 257C1107399A3162): none between near_depth and far_depth, outside them scale times how far outside, and
// front_amount where the depth is under front_depth.
#version 450
#extension GL_GOOGLE_include_directive : require  // [frontband-nets] fb1: depth_band.glsl

layout(location = 0) in vec2 picture_uv;
layout(location = 0) out vec4 color;

layout(set = 0, binding = 0) uniform sampler2D blurred;
layout(set = 1, binding = 2) uniform sampler2D scene_depth;     // the shadow set's binding 2: the opaque depth

layout(push_constant) uniform Focus {
    float near_depth;
    float far_depth;
    float keep_depth;
    float blanket;
    float scale;            // rn64a: 0: the ramp from near_depth to far_depth; above 0: the two bands
    float front_depth;      // with a scale: under this depth the amount is front_amount
    float front_amount;
    float dim;              // [rexglue-native thread2] 2026-11-24: the blurred picture times this (0: 1; ngl_vk_set_blanket_rects)
} focus;

// [rexglue-native thread2] 2026-11-24 rz: 1 with ngl_vk_set_reversed_depth (ngl_vk.c reversed_depth_shaders): the
// depth and every depth pushed run 1 near to 0 far, so each test is its mirror (nearer is larger) and each distance
// is taken the other way round; 0 (the default, as before): the expressions as they were, exactly.
layout(constant_id = 1) const int REVERSED_DEPTH = 0;
#include "depth_band.glsl"  // [frontband-nets] fb1: the depth readers' one remap
// [rexglue-native thread2 helper frontband-nets] 2026-12-01 fb1: reversed, the world's depths are ngl_side's
// WorldShare() of the game's, so two focus depths a unit apart far away can differ by less than 1e-6: the guard against
// a zero span is a number far below any depth step, not a depth (1e-6 flattened the ramp there). Standard: as before.

void main()
{
    float depth = texelFetch(scene_depth, ivec2(gl_FragCoord.xy), 0).r;
    float by_depth = REVERSED_DEPTH != 0
        ? clamp((focus.near_depth - depth) / max(focus.near_depth - focus.far_depth, 1e-30), 0.0, 1.0)
        : clamp((depth - focus.near_depth) / max(focus.far_depth - focus.near_depth, 1e-6), 0.0, 1.0);
    if (focus.scale > 0.0) {    // rn64a
        by_depth = REVERSED_DEPTH != 0
            ? clamp(max(depth - focus.near_depth, focus.far_depth - depth) * focus.scale, 0.0, 1.0)
            : clamp(max(focus.near_depth - depth, depth - focus.far_depth) * focus.scale, 0.0, 1.0);
        if (depth_nearer(depth, focus.front_depth))  // fb1: depth_band.glsl
            by_depth = focus.front_amount;
    }
    bool kept = depth_nearer(depth, focus.keep_depth);  // fb1: depth_band.glsl
    float amount = kept ? 0.0 : max(focus.blanket, by_depth);

    color = vec4(texture(blurred, picture_uv).rgb * (focus.dim > 0.0 ? focus.dim : 1.0), amount);
}
