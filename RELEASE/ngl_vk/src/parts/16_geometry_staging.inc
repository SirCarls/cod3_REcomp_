/* Part of ngl_vk.cpp (included there, in order; lines 3740-3855 of the one-file version): how the meshes are drawn.
 * (Their memory on the GPU and the copies into it: ../meshes/geometry_buffers.cpp since step 7.) */

/* 3D meshes: corners as 8 floats (position, texture and lightmap coordinates, color), triangle lists of 16-bit
 * indices, depth-tested and depth-written, both faces drawn (the game's culling isn't known yet), not blended; and a
 * second pipeline the same but blended by the pixel's alpha and not writing depth, for NGL_VK_ALPHA_BLEND, with two
 * more like it for effects: added (NGL_VK_BLEND_ADD) and taken away (NGL_VK_BLEND_SUBTRACT). Sets 0,
 * 1 and 2 are textures' (the quads' layout): the base texture, the lightmap (or a mixed draw's second texture) and a
 * mixed draw's third; set 3 the sun's shadow (make_shadow). Push constants: the world-view-projection, the fog and
 * the light (push_mesh_draw). One more pipeline draws shadow casters into the shadow map: the same vertex shader,
 * shaders/shadow.frag (depth only, alpha-tested), the shadow pass, a slope-scaled depth bias. */
