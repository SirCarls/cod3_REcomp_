/* Part of ngl_vk.h: pictures, textures, 2D quads and mesh geometry, and the pools they live in. Include ngl_vk.h, not this file (lines 403-550 of the one-file header). */
/* Draws a picture of width x height pixels into the target, scaled to fit and centered on black. The pixels are
 * 4 bytes each, in the order blue, green, red, unused (Direct3D's X8R8G8B8), and each row starts pitch bytes after
 * the one before. Returns 0 when the drawing is done and the target can be read. */
int ngl_vk_draw_picture(const void *pixels, uint32_t width, uint32_t height, uint32_t pitch);

/* One corner of a 2D triangle; a quad is two triangles, six of these. */
struct ngl_vk_vertex {
    float x, y;         /* the game's screen pixels, (0, 0) top left */
    float u, v;         /* picture coordinates, 0..1 */
    uint32_t color;     /* D3DCOLOR, 0xAARRGGBB; the picture is multiplied by it */
    float textured;     /* 0: the color alone; 1: the picture, opaque, times the color; 2: with its alpha */
    uint32_t texture;   /* the texture (from ngl_vk_texture), or 0 for the picture given to ngl_vk_draw_quads */
};

/* [rexglue-native-render] 2026-11-11 rn48l: added to a corner's textured (0, 1 or 2 + this, the same on all six
 * corners of a quad): the same picture and color, blended additively (source x source alpha + what is there, the
 * target's alpha kept: Direct3D's SRCALPHA / ONE, as Call of Duty 3 draws its quads with +0x5C 01C00000). */
#define NGL_VK_QUAD_ADD 4.0f

/* A texture for quads to use: width x height pixels of 4 bytes, blue, green, red, alpha, rows packed. Returns its
 * number (1 and up), or 0 when it can't be made. */
uint32_t ngl_vk_texture(const void *pixels, uint32_t width, uint32_t height);

/* The same with the texture's own smaller levels: levels[i] is level i, max(1, width >> i) x max(1, height >> i)
 * pixels laid out the same way; level_count of them (stopping early at a NULL one), sampled with linear blending
 * between levels as the GPU does. ngl_vk_texture is this with one level. */
uint32_t ngl_vk_texture_levels(const void *const *levels, uint32_t level_count, uint32_t width, uint32_t height);

/* [waw-decomp] 2026-11-10: new pixels for a texture made by ngl_vk_texture (one level: not one made with smaller
 * levels, and not a cube). width x height must be the size it was made with, the pixels laid out the same way. For a
 * picture the game writes anew as it runs (Call of Duty 2 writes its water's height map each frame). Draws from the
 * next ngl_vk_draw_quads on see the new pixels. On the thread that draws. 0 when done, -1 when it can't be. */
int ngl_vk_texture_rewrite(uint32_t texture, const void *pixels, uint32_t width, uint32_t height);

/* [rexglue-native] 2026-11-09 rn34: a cube texture (for ngl_vk_mesh_draw's metal_cube only): six square faces of
 * size x size pixels laid out as ngl_vk_texture's, in Direct3D's order (+x, -x, +y, -y, +z, -z), each with its smaller
 * levels: faces[6 x level + face] is that face's level, max(1, size >> level) on a side; level_count levels (stopping
 * early at a NULL one). Sampled by a direction as Direct3D samples a cube. Returns its number (as ngl_vk_texture's; it
 * isn't a 2D texture, so only metal_cube takes it), or 0 when it can't be made. */
uint32_t ngl_vk_texture_cube(const void *const *faces, uint32_t level_count, uint32_t size);

/* Forgets every texture and mesh made so far and frees their memory (a new level, or before ngl_vk runs out of
 * room). Numbers are given out again from 1, so every number kept from before is no longer valid. It waits for the
 * last frame first. Call it between frames, on the thread that draws. [acct2-bro 2026-11-08] */
void ngl_vk_forget(void);

/* Forgets every mesh made so far, as ngl_vk_forget does, but keeps every texture: mesh numbers are given out again from
 * 1, and every mesh number kept from before is no longer valid; texture numbers stay valid. For a caller whose mesh
 * corners run out long before its textures do. It waits for the last frame first. Call it between frames, on the
 * thread that draws. [cod2-native 2026-11-24] */
void ngl_vk_forget_meshes(void);

/* [native1201] 2026-12-01 H2c: meshes given back one at a time. NGL_VK_MESH_FREE tells a caller this header has them.
 * A game that calls neither behaves exactly as before (the same numbers, places and refusals).
 *
 * ngl_vk_mesh_free: gives a mesh back (a number from ngl_vk_mesh). Its number must not be drawn with after the call;
 * a draw that names it anyway draws nothing. Its corners, its indices and its number are given to new meshes only once
 * no frame that may draw it can still be on the GPU: ngl_vk's own frame fences decide (the frame being built when it
 * is given back and the one after it both finished), not a count of time or frames, so it holds at any frame rate.
 * Never waits. 0, numbers not made and numbers already given back are ignored (counted in free_ignored). Room given
 * back is kept by size: a new mesh takes a given-back block that fits (an exact size first), so a level that streams
 * the same meshes out and in again reuses the same room and doesn't grow (src/meshes/mesh_room.h).
 *
 * Thread and timing: call it on the thread that draws, between frames (as ngl_vk_forget_meshes); ngl_vk takes no
 * lock for its meshes. A mesh given back after a frame's draws were handed to ngl_vk but before that frame is drawn
 * is left out of that frame too (its index count is read when the frame is recorded).
 *
 * Numbers: a given-back number is given to a later mesh once its frames are done (last given back, first reused).
 * Give each number back once: a second ngl_vk_mesh_free of a number after it went to a new mesh gives back the new
 * mesh. So a caller forgets every place it keeps a number when it gives it back.
 *
 * ngl_vk_mesh_pool: where the meshes' room stands, and counts since ngl_vk started (the forgets keep the counts; a
 * restart, ngl_vk_shutdown then ngl_vk_init, starts them again). */
#define NGL_VK_MESH_FREE 1
struct ngl_vk_mesh_counts {
    uint64_t made, freed, reused_numbers, reused_blocks, refused, free_ignored, lost_blocks;
    uint32_t highest;           /* the highest number given out */
    uint32_t waiting;           /* given back, waiting for their frames to finish */
    uint32_t free_numbers;      /* numbers free for new meshes */
    uint32_t corner_top, corner_room, index_top, index_room;   /* room taken from the bottom up, and all of it */
    uint64_t free_corners, free_indices;                       /* of the room taken, given back and free again */
};
void ngl_vk_mesh_free(uint32_t mesh);
void ngl_vk_mesh_pool(struct ngl_vk_mesh_counts *out);

/* How many textures and mesh corners are in use, and how many there's room for. Any pointer may be NULL. */
void ngl_vk_room(uint32_t *textures, uint32_t *texture_room, uint32_t *corners, uint32_t *corner_room);

/* [acct2-bro] 2026-11-28 pools1128: textures given back one at a time, and (for a caller that asks) the number of the
 * texture named longest ago given to a new texture when the table is full. NGL_VK_TEXTURE_FREE tells a caller this
 * header has them. A game that calls none of them behaves as before: every number stays until ngl_vk_forget, and a
 * texture past the table's room is refused (0). All on the thread that draws, between frames.
 *
 * ngl_vk_texture_free: gives a texture back (from ngl_vk_texture, _levels, _blocks or _cube). Its number must not be
 * drawn with after the call. Its image lives on until the frame being built now and the one after it are both done on
 * the GPU (a frame's list may be submitted twice), then the number goes to a new texture; meanwhile its set names a
 * 1 x 1 grey picture, so a stray draw shows grey. Never waits. Number 1 is never given back (its set stands in for
 * untextured draws); 0, numbers not made and numbers already given back are ignored (counted in free_ignored).
 *
 * ngl_vk_texture_used: the caller names a texture in the frame being built (every frame it draws it in, before that
 * frame's ngl_vk_draw_quads). Only textures named this way are ever reused. Cheap (one store).
 *
 * ngl_vk_set_texture_reuse: with reused set, a new texture that finds the table full takes the number of the texture
 * named longest ago (ngl_vk_texture_used) and not named in the frame being built; reused(that number, user) is called
 * first, inside the ngl_vk_texture* call, so the caller forgets the number (it must not call ngl_vk from there). A
 * texture named in one of the two frames before is taken only after the last frame is waited for (reuse_waits).
 * NULL: off (the default). It also makes the grey picture once (a wait for the last frame).
 *
 * ngl_vk_texture_pool: where the table stands, and counts since ngl_vk started (ngl_vk_forget keeps the counts). */
#define NGL_VK_TEXTURE_FREE 1
typedef void (*ngl_vk_texture_reused_fn)(uint32_t texture, void *user);
struct ngl_vk_texture_counts {
    uint32_t made;          /* numbers holding a texture now (given-back ones still waiting for the GPU included) */
    uint32_t room;          /* how many the table holds */
    uint32_t highest;       /* the highest number given out since ngl_vk started or was last forgotten */
    uint32_t waiting;       /* given back, waiting for the GPU to finish with them */
    uint64_t bytes;         /* the textures' memory now, as the device asked for it */
    uint64_t refused;       /* ngl_vk_texture* calls that returned 0, for any reason */
    uint64_t refused_full;  /* of those, for want of a number (the table full and nothing to reuse) */
    uint64_t freed;         /* textures given back (ngl_vk_texture_free) */
    uint64_t free_ignored;  /* ngl_vk_texture_free calls that gave nothing back */
    uint64_t reused;        /* numbers taken from the texture named longest ago (ngl_vk_set_texture_reuse) */
    uint64_t reuse_waits;   /* of those, the times the last frame was waited for first */
};
void ngl_vk_texture_free(uint32_t texture);
void ngl_vk_texture_used(uint32_t texture);
void ngl_vk_set_texture_reuse(ngl_vk_texture_reused_fn reused, void *user);
void ngl_vk_texture_pool(struct ngl_vk_texture_counts *out);

/* Draws count vertices (count / 3 triangles, alpha-blended in order) on black, the game's screen_width x
 * screen_height screen scaled to fit the target. Textured ones sample the picture given (as ngl_vk_draw_picture
 * takes it; NULL for none). Returns 0 when the drawing is done and the target can be read. */
int ngl_vk_draw_quads(const struct ngl_vk_vertex *vertices, uint32_t count, float screen_width, float screen_height,
                      const void *pixels, uint32_t width, uint32_t height, uint32_t pitch);

/* 3D: a mesh's triangles, made once and kept: corner_count corners (NGL_VK_CORNER_FLOATS floats each: the position
 * x, y, z in the mesh's own space; the base texture's u, v; the lightmap's u, v; a color, 4 bytes blue, green, red,
 * alpha (a D3DCOLOR) in the eighth float's place; the normal x, y, z in the mesh's own space, or 0, 0, 0 for none, when
 * the face's is used) and index_count 16-bit corner numbers, three a triangle. Returns its number (1 and up), or 0
 * when there is no room left. */
#define NGL_VK_CORNER_FLOATS 11
uint32_t ngl_vk_mesh(const float *corners, uint32_t corner_count, const uint16_t *indices, uint32_t index_count);

/* Corners for one draw of this frame only (as ngl_vk_mesh's: a skinned mesh's, moved by its bones),
 * drawn with a mesh's triangles through a draw's corners field. Returns that number (1 and up), or 0 when the frame's
 * room is used up. The room is given back after the frame's meshes are drawn. */
uint32_t ngl_vk_frame_corners(const float *corners, uint32_t corner_count);

