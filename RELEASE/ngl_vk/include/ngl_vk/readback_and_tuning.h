/* Part of ngl_vk.h: reading the target back, the upload and wait counters, anisotropic filtering. Include ngl_vk.h, not this file (lines 1891-1959 of the one-file header). */
/* The target as the last draw left it: width x height pixels of 4 bytes, red, green, blue, alpha. NULL before the
 * first draw, and when the last draw didn't copy it out (ngl_vk_set_readback(0)). */
const uint8_t *ngl_vk_target_pixels(uint32_t *width, uint32_t *height);

/* side220: the meshes' corners and indices in the GPU's own memory (on: the default), copied in through a staging
 * buffer at the start of each draw; off keeps them in memory the host sees, where the GPU reads them over the bus. Before
 * ngl_vk_init (or ngl_vk_init_on_device). */
void ngl_vk_set_geometry_on_gpu(int on);

/* side220: bytes staged for the GPU's corners and indices since the last call, and how many times a full staging half
 * was copied and waited for at once (flushes, unless NULL). On the thread that draws. */
uint64_t ngl_vk_take_staging(uint64_t *flushes);

/* [rexglue-native] 2026-11-09: batched textures. Off (the default), ngl_vk_texture and ngl_vk_texture_levels copy each
 * new texture to the GPU and wait for it there and then: a submit and a wait for every texture, a long frame when many
 * come at once (Call of Duty 3's native picture: about 10 ms a texture on a shared device). On, a new texture's levels
 * wait in a staging buffer of two halves and are copied in at the start of the next draw's commands, before any draw
 * reads them, with no wait; a full half is copied in and waited for at once (counted as a flush). A texture bigger than
 * a half, or one made between ngl_vk_begin_frame and ngl_vk_end_frame, still goes the old way. After ngl_vk_init (or
 * ngl_vk_init_on_device), on the thread that draws. Returns 0 when on (or turned off), -1 when the staging buffer
 * couldn't be made (it stays off). */
int ngl_vk_set_batched_textures(int on);

/* [rexglue-native] 2026-11-09: textures batched (see ngl_vk_set_batched_textures) since the last call, and how many
 * times a full half was copied in and waited for at once (flushes, unless NULL). On the thread that draws. */
uint64_t ngl_vk_take_texture_uploads(uint64_t *flushes);

/* side219: how long ngl_vk waited for the GPU to finish the last frame (in ns), and how many times (waits, unless
 * NULL), since the last call; the counts start again from 0. On the thread that draws. */
uint64_t ngl_vk_take_gpu_wait(uint32_t *waits);

/* The parts of a frame the GPU's time is told apart by, in the order they are recorded. A part a frame doesn't have
 * takes no time. */
enum ngl_vk_gpu_part {
    NGL_VK_GPU_UPLOADS,          /* the copies of new corners, textures and the game's picture */
    NGL_VK_GPU_SHADOW_MAPS,      /* the shadow maps: the sun's and the lamps' */
    NGL_VK_GPU_SOLID_SCENE,      /* the solid meshes of every view */
    NGL_VK_GPU_DEPTH_COPY,       /* the depth and the picture kept for what is drawn through (multisampling resolved) */
    NGL_VK_GPU_SEE_THROUGH,      /* the sea and the blended meshes */
    NGL_VK_GPU_EFFECT_LAYER,     /* the half size effects, the heat haze, and their mix back */
    NGL_VK_GPU_DEPTH_OF_FIELD,   /* depth of field and the menus' blur */
    NGL_VK_GPU_POST_EFFECTS,     /* tint, glow, motion blur and the film effect */
    NGL_VK_GPU_QUADS,            /* the 2D quads and the last frame's picture kept */
    NGL_VK_GPU_PRESENT,          /* everything from there to the frame's end: what shows it */
    NGL_VK_GPU_PARTS
};

/* The GPU's time on the frames ngl_vk has waited for: by part (in ns, summed over the frames) and how many frames. A
 * part's edge is where the GPU finished the work before it, so work that overlaps an edge can count on either side of
 * it; the parts together are the frame's whole time. */
struct ngl_vk_gpu_times {
    uint64_t part_ns[NGL_VK_GPU_PARTS];
    uint32_t frames;
};

/* The times since the last call; the counts start again from 0. All 0 on a GPU without time stamps. On the thread that
 * draws. */
void ngl_vk_take_gpu_times(struct ngl_vk_gpu_times *times);

/* A part's name in words, for a log. */
const char *ngl_vk_gpu_part_name(enum ngl_vk_gpu_part part);

/* [acct2-bro] 2026-11-12: anisotropic filtering. most: how many samples at most a texture with smaller levels
 * (ngl_vk_texture_levels with more than one level) is read with along the direction it is stretched in on the
 * screen: 2, 4, 8 or 16 (the GPU's own most if that is less); 1 or less: none (the default: every texture read as
 * before). A texture of one level, the cubes, the picture and ngl_vk's own targets are always read as before.
 * Vulkan wants the device's samplerAnisotropy feature on for it: ngl_vk's own device (ngl_vk_init) gets it when
 * anisotropy is asked for and the GPU has it; on a borrowed device (ngl_vk_init_on_device)
 * borrowed_device_has_it says whether its owner turned the feature on (0: no anisotropy there).
 * Before ngl_vk_init (or ngl_vk_init_on_device): the samplers are made at the start.
 * NGL_VK_ANISOTROPY tells a caller that this header has it. */
#define NGL_VK_ANISOTROPY 1
void ngl_vk_set_anisotropy(float most, int borrowed_device_has_it);

/* [acct2-bro] 2026-11-12: the samples in use (see ngl_vk_set_anisotropy) once ngl_vk has started; 1: none. */
float ngl_vk_anisotropy(void);

/* [rexglue-native thread2] 2026-12-01 aniso-live: ngl_vk_set_anisotropy's `most`, changed while ngl_vk runs (the
 * player's setting, followed live). The same value again costs nothing; a new one is applied at the start of the next
 * frame (ngl_vk_draw_* or ngl_vk_begin_frame), once the GPU is done with the frame before it (its fence): the
 * anisotropic sampler and its repeating and bordered twins are made again, every set that holds them is written again,
 * and only then are the old ones destroyed. No restart and no device-wide wait. All or nothing: if a new sampler
 * can't be made, the old ones stay (said on stderr). The device's samplerAnisotropy stays what it was at the start
 * (ngl_vk_set_anisotropy, ngl_vk_set_anisotropy_floor): without it, nothing changes. Before ngl_vk starts: as
 * ngl_vk_set_anisotropy(most, ...) with borrowed_device_has_it left alone. One value for the whole picture (every view
 * of a split screen). NGL_VK_ANISOTROPY_LIVE tells a caller that this header has it. */
#define NGL_VK_ANISOTROPY_LIVE 1
void ngl_vk_set_anisotropy_live(float most);

/* [rexglue-native thread2] 2026-12-01 weapon-p1: the player's anisotropic filtering for draws that tell the game's
 * own (sampling_tag above), live: from the next draw on, each such texture is read with the larger of its own
 * anisotropy and `most` (1, 2, 4, 8 or 16; 1 or less: the game's own alone), never fewer samples than the game asks.
 * Nothing is remade (each filter's sampler is made once, at its first use). Needs the device's samplerAnisotropy:
 * ngl_vk's own device turns it on whenever the GPU has it once this has been called before ngl_vk_init; a borrowed
 * device says so through ngl_vk_set_anisotropy's borrowed_device_has_it. ngl_vk_anisotropy_most: the most the device
 * gives (1: none). NGL_VK_ANISOTROPY_FLOOR tells a caller that this header has them. */
#define NGL_VK_ANISOTROPY_FLOOR 1
void ngl_vk_set_anisotropy_floor(float most);
float ngl_vk_anisotropy_most(void);

