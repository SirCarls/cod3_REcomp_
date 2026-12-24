/* Part of ngl_vk.cpp (included there, in order): what a game calls to make textures and give them back, and forgetting
 * them all. They are the class TextureStore (../textures/texture_store.h) since step 5. */

void ngl_vk_texture_free(uint32_t texture)
{
    renderer.textures.give_back(texture);
}

void ngl_vk_texture_used(uint32_t texture)
{
    renderer.textures.named(texture);
}

void ngl_vk_set_texture_reuse(ngl_vk_texture_reused_fn reused, void *user)
{
    renderer.textures.set_reuse(reused, user);
}

void ngl_vk_texture_pool(struct ngl_vk_texture_counts *out)
{
    if (out)
        *out = renderer.textures.counts();
}

uint32_t ngl_vk_texture(const void *pixels, uint32_t width, uint32_t height)
{
    return renderer.textures.make_flat(&pixels, 1, width, height);
}

uint32_t ngl_vk_texture_levels(const void *const *levels, uint32_t level_count, uint32_t width, uint32_t height)
{
    return renderer.textures.make_flat(levels, level_count, width, height);
}

uint32_t ngl_vk_texture_blocks(uint32_t format, const void *const *levels, uint32_t level_count, uint32_t width,
                               uint32_t height)
{
    return renderer.textures.make_flat_of_blocks(format, levels, level_count, width, height);
}

uint32_t ngl_vk_texture_cube(const void *const *faces, uint32_t level_count, uint32_t size)
{
    return renderer.textures.make_cube(faces, level_count, size);
}

int ngl_vk_texture_rewrite(uint32_t texture, const void *pixels, uint32_t width, uint32_t height)
{
    return renderer.textures.rewrite(texture, pixels, width, height) ? 0 : -1;
}

/* [rexglue-native] 2026-11-09: see ngl_vk.h */
int ngl_vk_set_batched_textures(int on)
{
    return renderer.texture_uploads.set_batching(on != 0) ? 0 : -1;
}

uint64_t ngl_vk_take_texture_uploads(uint64_t *flushes)
{
    return renderer.texture_uploads.take_counts(flushes);
}

/* [acct2-bro] 2026-11-23 c3camo v2: see ngl_vk.h */
void ngl_vk_set_block_textures(int on, int borrowed_device_has_it)
{
    renderer.textures.ask_for_blocks(on != 0, borrowed_device_has_it != 0);
}

int ngl_vk_block_textures(void)
{
    return renderer.gpu.device() && renderer.gpu.features().block_textures;
}

/* [acct2-bro 2026-11-08] Every texture and mesh forgotten (see ngl_vk.h). The last frame is waited for first, so
 * nothing the GPU may still read is freed. Each texture's descriptor set stays allocated for its number's next use. */
void ngl_vk_forget(void)
{
    if (!renderer.gpu.device())
        return;
    renderer.last_frame.finish();
    renderer.textures.forget_all();
    renderer.meshes.forget_all();
    /* numbers the caller set for this frame, no longer valid */
    vk.grass_blade = 0;
    vk.grass_patch_count = 0;
    vk.grass_extra_count = 0;   /* [rexglue-native thread2] 2026-11-24 split: and the views added */
    vk.lookup_table = 0;
}

/* [cod2-native 2026-11-24] Every mesh forgotten, the textures kept (see ngl_vk.h): ngl_vk_forget without its textures,
 * so a game whose mesh corners run out (Call of Duty 2's world, every minute or two) doesn't decode and upload every
 * texture again. The last frame is waited for first, as there. */
void ngl_vk_forget_meshes(void)
{
    if (!renderer.gpu.device())
        return;
    renderer.last_frame.finish();
    renderer.meshes.forget_all();   /* (the textures' own uploads wait apart, and stay) */
    /* numbers the caller set for this frame: as ngl_vk_forget, set again each frame */
    vk.grass_patch_count = 0;
    vk.grass_extra_count = 0;   /* [rexglue-native thread2] 2026-11-24 split: and the views added */
}

void ngl_vk_room(uint32_t *textures, uint32_t *texture_room, uint32_t *corners, uint32_t *corner_room)
{
    if (textures)
        *textures = renderer.textures.highest_number();
    if (texture_room)
        *texture_room = MAX_TEXTURES;
    if (corners)
        *corners = renderer.meshes.corners_used();
    if (corner_room)
        *corner_room = GeometryBuffers::MESH_CORNERS;
}

static int make_dof(void);
static int make_tint(void);
static int make_effect_layer(void);     /* [rexglue-native] 2026-11-10 */
static int make_glow(void);             /* [rexglue-native] 2026-11-10 */
static int make_heat(void);             /* [rexglue-native-fx] 2026-11-11 fx1 */
