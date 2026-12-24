/* Part of ngl_vk.h: Call of Duty 3's grass. Include ngl_vk.h, not this file (lines 1841-1890 of the one-file header). */
/* The grass (Call of Duty 3's GrassRenderNode), drawn by the game's own grass shaders translated: one strip of blades
 * shared by every patch, made once: vertex_count vertices of NGL_VK_GRASS_VERTEX_BYTES (two 16-bit signed numbers,
 * the blade's root on its patch, then two sets of four 8-bit signed ones, its shape and its variety; little-endian)
 * and index_count 16-bit indices, 0xFFFF between blades. Returns 0 when it is ready (not when ngl_vk has no grass
 * pipeline, or it was made already). */
#define NGL_VK_GRASS_VERTEX_BYTES 12
int ngl_vk_grass_mesh(const void *vertices, uint32_t vertex_count, const uint16_t *indices, uint32_t index_count);

/* One patch of grass: its cell's two textures (from ngl_vk_texture: the color texture, its alpha the density, and
 * the cell texture, its alpha the height), how many of the strip's indices to draw (its level of detail; 0: all),
 * and its two vectors (the game's c84: the place in the cell's textures and in the world; c85: the cell's lowest
 * height and its height range). */
struct ngl_vk_grass_patch {
    uint32_t color_texture, cell_texture;
    uint32_t index_count;
    float place[8];
};

/* The next draw's grass, drawn after the opaque meshes: the game's vertex shader constants c0..c95
 * (NGL_VK_GRASS_CONSTANTS x 4 floats; c12..c15 the view-projection as Direct3D's columns, z 0..1), bend (the game's
 * b0: blades pushed away from c42), the blade texture (from ngl_vk_texture) and the patches (at most 1024; copied). */
#define NGL_VK_GRASS_CONSTANTS 96
void ngl_vk_set_grass(const float *constants, uint32_t bend, uint32_t blade_texture,
                      const struct ngl_vk_grass_patch *patches, uint32_t count);
/* [rexglue-native] 2026-11-09: the part of the target the next draw's grass is kept to, in pixels from the top-left
 * corner (split screen: the part of the player whose camera the grass's constants hold; without it that player's
 * nearest blades spread into the next player's part). A width or height of 0: the whole target. Set it before
 * ngl_vk_set_grass each frame; it is used once, like the patches. */
void ngl_vk_set_grass_scissor(int32_t x, int32_t y, uint32_t width, uint32_t height);
/* [rexglue-native thread2] 2026-11-24 split: one more split-screen view's grass for the next draw, after
 * ngl_vk_set_grass (which stays view 0, with ngl_vk_set_grass_scissor as its scissor; calling ngl_vk_set_grass drops
 * the extra views added before it). Each view is as ngl_vk_set_grass's: its own constants c0..c95 (c12..c15 that view's
 * view-projection), bend, blade texture and patches (at most 1024; copied), and its part of the target (as
 * ngl_vk_set_grass_scissor's; a width or height of 0: the whole target). Up to NGL_VK_GRASS_VIEWS views in all (view 0
 * and NGL_VK_GRASS_VIEWS - 1 added); more are ignored. Drawn after view 0, each kept to its own part; used once, like
 * the patches. */
#define NGL_VK_GRASS_VIEWS 4
#if defined(NGL_VK_GRASS_SIZED)
/* [rexglue-native thread2] 2026-12-01 tr8 (CoD3; NGL_VK_GRASS_SIZED, every other port builds without it): the grass
 * patch arrays, `patches` long, for the `views` views in use (view 0 and views - 1 extra views; at most
 * NGL_VK_GRASS_VIEWS). Set at a level load and when a player joins or leaves; one allocation a view then, none a
 * frame; 0 until set (no grass). ngl_vk_set_grass and ngl_vk_add_grass keep at most `patches`, and a view beyond
 * `views` is ignored. Call it on the thread that calls ngl_vk_set_grass. Returns 1, or 0 when the memory isn't there
 * (then no grass is drawn; the caller logs it). Without NGL_VK_GRASS_SIZED the limit stays 1024 a view, 4 views. */
int ngl_vk_set_grass_capacity(uint32_t patches, uint32_t views);
#endif
void ngl_vk_add_grass(const float *constants, uint32_t bend, uint32_t blade_texture,
                      const struct ngl_vk_grass_patch *patches, uint32_t count, int32_t scissor_x, int32_t scissor_y,
                      uint32_t scissor_width, uint32_t scissor_height);

