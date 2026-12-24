/* Part of ngl_vk.h: closed shapes that keep something out of themselves. Include ngl_vk.h, not this file. */
/* A game may draw closed shapes that are never seen, only to say "not in here": World at War puts a box into each
 * landing craft, so that the sea isn't drawn over the men inside. Every pixel whose opaque surface lies inside a shape
 * is marked, and what asks for it leaves the marked pixels out (ngl_vk/sea_water.h, spares_cut_outs).
 *
 * This is the consoles' stencil volume: each face of a shape that is hidden behind the opaque scene turns the pixel's
 * mark over, so an odd number of hidden faces means inside. It holds with the eye inside a shape too. The shapes have
 * to be closed; two that overlap cancel out where they do, as in the stencil.
 *
 * A game that never calls this pays nothing for it. NGL_VK_CUT_OUTS: it is here. */
#define NGL_VK_CUT_OUTS 1

/* The shapes of the frames from here on, until the next call (as ngl_vk_set_meshes); no shapes: none. They are copied.
 * Of a draw only its mesh, corners, index_count, world, view_projection and scissor are used: split screen has each
 * view's shapes with that view's own. */
void ngl_vk_set_cut_outs(const struct ngl_vk_mesh_draw *shapes, uint32_t count);
