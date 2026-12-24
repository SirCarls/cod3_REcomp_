// [rexglue-native thread2 helper frontband-nets] 2026-12-01 fb1: the ONE place a shader reads meaning out of a scene
// depth (the opaque depth at binding 2, or a fragment's own). ngl_vk's depth runs 0 near to 1 far (standard), or 1 near
// to 0 far (reversed: the including shader's REVERSED_DEPTH, constant_id 1, declared before the #include), the world
// drawn into [0, share] and a scene in front of it (CoD3's gun) into [share, 1]. The share is ngl_side's WorldShare(), handed to the one shader that needs it as
// ngl_vk_set_effect_depth_share; every other depth a shader compares with (keep, focus, a soft fade's scale) is made on
// the CPU from the same WorldShare(). Nothing here holds a share, a band or a scale of its own. Included with
// GL_GOOGLE_include_directive (glslc resolves it beside the including shader; the CMake rules list it in DEPENDS).
// Each test keeps REVERSED_DEPTH a specialization constant, so the SPIR-V is the shaders' own expressions inlined.

// Something is drawn at this depth (it isn't the cleared far end)
bool depth_drawn(float depth)
{
    return REVERSED_DEPTH != 0 ? depth > 0.0 : 1.0 - depth > 0.0;
}

// depth is nearer the eye than limit (both in ngl_vk's units)
bool depth_nearer(float depth, float limit)
{
    return REVERSED_DEPTH != 0 ? depth > limit : depth < limit;
}

// How far own lies in front of behind, in ngl_vk's units (positive: nearer); a soft fade's gap
float depth_in_front(float own, float behind)
{
    return REVERSED_DEPTH != 0 ? own - behind : behind - own;
}

// The game's own depth (1 near, 0 far): reversed, a world depth divided back by the share, a front one as it is;
// standard, turned over
float depth_as_game(float depth, float share)
{
    if (REVERSED_DEPTH != 0)
        return depth < share ? depth / share : depth;
    return 1.0 - depth;
}
