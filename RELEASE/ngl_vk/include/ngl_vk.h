/* NGL on Vulkan: the presenter, the first piece of the renderer both ports share.
 *
 * It draws one 32-bit picture, scaled to fit and centered, into a picture of its own (the target), and keeps a copy
 * of the target where the host can read it. 2D quads and 3D meshes draw into the same target. With a window
 * (ngl_vk_set_window) each finished target is also shown in it. */
#pragma once
#include <stdint.h>

/* [rexglue-native thread2] 2026-12-01 winfit: C linkage for C++ callers (FH's C++ F2 failed to link
 * ngl_vk_set_window_overlay without it), as ngl_vk_backend.h; an outer extern "C" around the include is harmless. */
#ifdef __cplusplus
extern "C" {
#endif

/* Starts Vulkan on the best GPU it finds, with a target of width x height. Returns 0 when it is ready. */
int ngl_vk_init(uint32_t width, uint32_t height);

/* [rexglue-native] 2026-11-09: ngl_vk doesn't link the Vulkan loader; it opens the system's when it starts
 * (libvulkan.so.1 on Linux, vulkan-1.dll on Windows). This opens it if it isn't open yet and returns its file name, or
 * NULL when there is none (ngl_vk_init and ngl_vk_init_on_device then fail; the reason is on stderr). */
const char *ngl_vk_loader(void);

/* Instead of ngl_vk_init: draws on a Vulkan device someone else made (Call of Duty 3's, the SDK presenter's), so the
 * target can reach their window on the GPU (ngl_vk_output) rather than through the host. instance, gpu and device are
 * the VkInstance, VkPhysicalDevice and VkDevice, made through the system's Vulkan loader, the one ngl_vk opens
 * ([rexglue-native] 2026-11-09: ngl_vk finds their functions through it); ngl_vk submits to
 * queue queue_index of queue_family. That queue is shared, so ngl_vk holds it around each use: lock(user) before,
 * which returns the VkQueue, and unlock(user) after, on the same thread. No window (ngl_vk_set_window is not used),
 * and ngl_vk_shutdown leaves the device and the instance to their owner. Returns 0 when it is ready. */
typedef void *(*ngl_vk_queue_lock)(void *user);
typedef void (*ngl_vk_queue_unlock)(void *user);
int ngl_vk_init_on_device(uint32_t width, uint32_t height, void *instance, void *gpu, void *device,
                          uint32_t queue_family, uint32_t queue_index, ngl_vk_queue_lock lock,
                          ngl_vk_queue_unlock unlock, void *user);

/* Whether each draw also copies the target out for the host (ngl_vk_target_pixels): 1, the default, or 0, when the
 * target only goes on through ngl_vk_output. */
void ngl_vk_set_readback(int on);

/* With ngl_vk_init_on_device: draws the last draw's target over the whole of another image of the device, through a
 * color table, and submits that on the shared queue after the draw (ngl_vk doesn't wait for it). image and view are a
 * VkImage and its VkImageView as 64-bit values: a 2D color image of one level and layer, usable as a color attachment,
 * of format format (a VkFormat), width x height. What it held is dropped: it is taken from VK_IMAGE_LAYOUT_UNDEFINED
 * once the stages after_stages (VkPipelineStageFlags; 0 when it has never been used) are done with it, and left in
 * final_layout (a VkImageLayout) for the stages ready_stages and the accesses ready_access. table is 256 words, red in
 * the low byte, then green and blue: a channel's value v becomes that channel of table[v] (NULL: kept as it is).
 * Returns 0 when it was submitted. [rexglue-native thread2] 2026-12-01 winfit: "over the whole" holds when the image is
 * the target's size; another size is placed by the window fit (ngl_vk_set_window_fit, ngl_vk_window_rect), the rest of
 * the image cleared to black. Before, another size was always stretched over the whole image. */
int ngl_vk_output(uint64_t image, uint64_t view, uint32_t format, uint32_t width, uint32_t height,
                  uint32_t after_stages, uint32_t final_layout, uint32_t ready_stages, uint32_t ready_access,
                  const uint32_t *table);

/* [acct2-bro] 2026-11-12 rn61a: supersampling. When the target is N times larger each way than the image
 * ngl_vk_output draws it into, every pixel of that image is the mean of the N x N target pixels it covers (N from the
 * two sizes, 1 to 4; 1: the pixel itself, as before). ngl_vk_set_shown_scale(N), before ngl_vk_init or
 * ngl_vk_init_on_device, says the target (the init's width and height) is N times the shown picture each way, so
 * that the parts sized from the picture (the depth-of-field blur's quarter, the afterimage's small copy) keep the
 * shown picture's sizes and the picture keeps its look. A setting: it stays across ngl_vk_shutdown. */
#define NGL_VK_OUTPUT_BOX 1
void ngl_vk_set_shown_scale(uint32_t scale);

/* [rexglue-native thread2] 2026-11-24 (owner 07:48: draw the required resolution, with no upscaling or
 * downscaling): the target becomes width x height (the init's size until then).
 *  - Returns 0 on success. Returns 0 at once, remaking nothing, when the target already is that size.
 *  - Returns nonzero on failure (no device yet, a size of 0 or larger than the device allows, out of memory), and the
 *    old target stays, whole and in use: the new set is built first and dropped if any of it can't be made.
 *  - Called on the drawing thread between frames: after the last frame's ngl_vk_output or window copy, before the
 *    next frame's first draw. Called inside a frame (a draw being recorded, or ngl_vk_begin_frame not yet ended by
 *    ngl_vk_end_frame) it says so on stderr and returns nonzero.
 *  - It waits only for the frame in flight that uses the old target (its fence, and ngl_vk_output's), never for the
 *    whole device.
 *  - Remade: the target and its depth, the MSAA twins and their resolve framebuffers, the opaque depth's copy (soft
 *    depth), the host's read-back buffer, the effect buffers sized from the target (the depth of field's half and
 *    quarters, the tint's copy and the last frame's picture, the afterimage's kept picture and its quarter, the
 *    effect layer and the heat mask at half size), every framebuffer and descriptor set that points at them, and
 *    the window's color-table image. Kept: the sky glow (256 x 256), the shadow maps (NGL_VK_SUN_SHADOWS of 2048), textures, meshes,
 *    pipelines and passes (their viewports are dynamic).
 *  - What came before is dropped: the next frame has no last picture (motion blur, afterimage), and pending depth
 *    probe results are dropped (the probe's NDC points stay). ngl_vk_target_pixels and ngl_vk_output give nothing
 *    until the next draw.
 *  - MSAA (ngl_vk_set_msaa) keeps its samples when they fit the new size, else steps down by halves (8, 4, 2) to the
 *    most that fit, and is let go only when not even 2 fit; the count it settles on is said on stderr once per
 *    resize. "Fit" is what make_msaa_target checks at init: the device's framebufferColorSampleCounts,
 *    framebufferDepthSampleCounts and sampledImageDepthSampleCounts all have that count, and width x height x
 *    samples is at most ngl_vk's own budget MSAA_MOST_SAMPLES = 3840 x 2160 x 4 = 33,177,600 samples (ngl_vk.c; a
 *    limit ngl_vk sets on the multisampled color and depth's memory, about 127 MiB each, not a device limit). So 4
 *    samples do fit 3840 x 2160 exactly; 4 is stepped down to 2 only above that many pixels (e.g. 3840 x 2400 or
 *    5120 x 2160), and 8 samples step down to 4 above 1920 x 2160's worth (4,147,200 pixels), so 8 at 4K becomes 4.
 *  - The grass scissor (ngl_vk_set_grass_scissor) is in target pixels and lasts one frame: draw_grass uses it once
 *    and clears it, and Call of Duty 3 (its one caller) sets it each frame with its grass, from that frame's split
 *    screen part. So it needs nothing here; a caller that sets it must set it in the new size's pixels.
 *  - A lower layer on ngl_vk_backend must take the backend again: the target's image and views have changed.
 *  - Presenting. With a window, the placement is worked out in whole pixels; whenever the fitted size equals the
 *    target's (for any port, called or not) the copy is the same-size path, each pixel as it is, at a whole-pixel
 *    offset. Once this has been called, and until ngl_vk_set_window_fit says otherwise, the fit is CENTER: a target
 *    that fits in the window is copied one to one in the same way, centered on black, rather than scaled up; a
 *    target larger than the window is scaled down to fit (ASPECT), said once on stderr ([rexglue-native thread2]
 *    2026-12-01 winfit: the transitional crop is gone; a larger target always takes the fit). The placement and
 *    path are said on stderr once, and again after each resize or new swapchain. With ngl_vk_init_on_device, give
 *    ngl_vk_output an image of the same size (the caller resizes it, for example with RefreshGuestOutput): then each
 *    pixel is copied as it is (another size is placed by the window fit, ngl_vk_set_window_fit).
 *  - ngl_vk_set_shown_scale still applies (width x height is the drawn size).
 * A port that never calls this draws and presents exactly as before. */
#define NGL_VK_SET_TARGET_SIZE 1
int ngl_vk_set_target_size(uint32_t width, uint32_t height);

/* [win-builds] 2026-11-30 res-fix (owner 11-30: "Make the resolutions function properly without any shortcuts"): the
 * largest target ngl_vk_set_target_size can be asked for on this device: the smaller of maxImageDimension2D and
 * maxFramebufferWidth/Height, the same test it makes. A size within it can still fail for memory (said on stderr;
 * the old target stays). 0, or -1 before ngl_vk_init / ngl_vk_init_on_device. Any thread after init. */
#define NGL_VK_MAX_TARGET_SIZE 1
int ngl_vk_max_target_size(uint32_t *width, uint32_t *height);
/* [win-builds] 2026-11-30 res-fix rev 3.2: the target's size now, after ngl_vk_init or ngl_vk_init_on_device (which
 * make a first target over the device's limit smaller, its shape kept) or ngl_vk_set_target_size; -1 before init */
#define NGL_VK_TARGET_SIZE 1
int ngl_vk_target_size(uint32_t *width, uint32_t *height);
/* [rexglue-native thread2] 2026-12-01 first frame (a port that plans its first picture before ngl_vk starts): the
 * largest target ngl_vk_init will be able to make, asked before it has started: the GPU ngl_vk_init picks (a discrete
 * one first, then an integrated one, then anything, with a queue that can draw), through a temporary instance of its
 * own that is destroyed before this returns (no device is made, nothing of ngl_vk's state is touched), and the same
 * min(maxImageDimension2D, maxFramebufferWidth/Height) as ngl_vk_max_target_size. With ngl_vk_set_window, ngl_vk_init
 * also wants a GPU that can show on the window, which can't be asked without its surface: the answer is then the
 * best GPU's, which is ngl_vk's unless that one can't show there. With ngl_vk_init_on_device the GPU is the caller's:
 * ask that device instead. 0, or -1 with no Vulkan loader, no instance or no GPU that can draw. Before ngl_vk_init,
 * from one thread (it opens the loader as ngl_vk_init does). */
#define NGL_VK_QUERY_TARGET_LIMIT 1
int ngl_vk_query_target_limit(uint32_t *width, uint32_t *height);

/* [acct2-bro] 2026-11-22 rn113c: MSAA for the 3D scene. ngl_vk_set_msaa(N), before ngl_vk_init or
 * ngl_vk_init_on_device: the main pass's first half (the opaque meshes and every cut-out, whose edges then take
 * their share of a pixel's samples) drawn with N samples a pixel (2, 4 or 8; fewer where the device can't, or the
 * picture is very large) and resolved into the target; the grass, the second half (blended draws, decals), the
 * effect layer, the post effects, the quads and ngl_vk_output are drawn as before over the resolved picture. 1
 * (the default): one sample, every pass and pipeline as before. A setting: it stays across ngl_vk_shutdown.
 * ngl_vk_msaa: the samples in use once ngl_vk has started (1: none). */
#define NGL_VK_MSAA 1
void ngl_vk_set_msaa(uint32_t samples);
uint32_t ngl_vk_msaa(void);

/* [rexglue-native thread2] 2026-11-24 rz: reversed depth for the 3D scene, as Call of Duty 3's own (Xenos D24FS8,
 * GREATER_EQUAL, 1 at the near plane). On a 32-bit float depth reversed Z is far finer away from the eye than
 * standard Z (about 0.005 units a step at 8,000 units against 0.64), and finer than the game's 24-bit float.
 *
 * ngl_vk_set_reversed_depth(1): the caller's clip-space z / w is 1 at the near plane and 0 at the far plane (the
 * viewport stays minDepth 0, maxDepth 1). ngl_vk converts no value: every depth it is given or gives back is in the
 * caller's convention, the same one: the matrices' z rows (view_projection and the like), keep_depth (the depth of
 * field, the tint and its other post effects), near_depth, far_depth and front_depth, the soft draws' own depth (the
 * lightmap v with a negative scale), the decal depth bias (ngl_vk_set_decal_depth_bias: toward the eye is now a
 * positive constant and slope), and ngl_vk_probe_results' depths (1 near, 0 far; -1 still means off the target).
 * What ngl_vk flips are its own fixed choices: the scene's depth and the effect layer's are cleared to 0 (not 1); the
 * meshes', grass's and camo's test is GREATER_OR_EQUAL (not LESS_OR_EQUAL); the multiplied decals' and camo's
 * built-in bias is +1 (not -1); the shaders that read the scene's depth take nearer as larger (the depth of field's
 * ramp and bands, the tint's keep, the effect layer's edge test, which now reads the depth as the game's without
 * 1 - d, the glow's and bloom's sky test, the soft draws' fade, an orthographic draw's eye); the tint pass's own "keep
 * nothing" (post effect 7, motion blur, afterimage) sits above every depth; and the depth of field is on while
 * near_depth is 0 or more (standard: 1 or less), so "no depth of field, the blanket alone" is near_depth below 0.
 * The sun's shadow maps are the light's own space and stay standard Z whatever this says (light_view_projection z 0
 * nearest the sun to 1, cleared to 1, compared LESS_OR_EQUAL, biased +1 with slope 1.5); the MSAA depth resolve
 * (each pixel's first sample) is the same either way; ngl_vk_low (the state-driven path) takes its compare op and
 * clear value from its caller and is not touched.
 *
 * 0 (the default): standard Z, every pipeline, command and pixel exactly as before the setting existed. May be called
 * before ngl_vk_init or ngl_vk_init_on_device, or at any time between frames on the thread that draws; a change
 * takes effect at the next draw (ngl_vk_draw_quads and the like), which first waits for the GPU and makes the
 * depth-dependent pipelines again (the meshes', their MSAA twins, the grass, the camo and five full-screen passes).
 * Give that draw's matrices and depths in the new convention. A setting: it stays across ngl_vk_shutdown.
 * ngl_vk_reversed_depth: the convention the next draw uses, 1 reversed; when a change couldn't be made (its pipelines
 * failed; said on stderr) it goes back to the old one, and that draw is drawn in it. */
#define NGL_VK_REVERSED_DEPTH 1
void ngl_vk_set_reversed_depth(int on);
int ngl_vk_reversed_depth(void);

/* [acct2-bro] 2026-11-28 tents1128 eb: with reversed depth, the share of the depth range a game draws its world into
 * ([0, share]; a scene drawn in front of the world above it, as CoD3's gun in [kWorldShare, 1]). The effect layer's
 * blend back then takes a depth below it back to the game's own (divided by it), so its depth-edge test compares the
 * game's depths. 1 (the default, and for anything outside (0, 1]): every depth as drawn. Any time between frames. */
#define NGL_VK_EFFECT_DEPTH_SHARE 1
void ngl_vk_set_effect_depth_share(float share);

/* [acct2-bro] 2026-11-22 rn114: the effect layer's samples, for a game that thins its effects by the screen they
 * cover (Call of Duty 3's effects governor). ngl_vk_set_effect_count(1, precise), before ngl_vk_init or
 * ngl_vk_init_on_device (precise: the borrowed device has occlusionQueryPrecise on; ngl_vk's own device turns it
 * on when the GPU has it): every sample of the effect layer's draws that passes the depth test is counted,
 * overdraw included. ngl_vk_effect_count: the last drawn frame's count and the layer's pixels over the game's
 * screen (the layer is half the picture's size each way), 1 when there is a count (0: not asked, no layer, or
 * no frame drawn yet). A frame without effects counts 0. Safe to call from any thread. */
#define NGL_VK_EFFECT_COUNT 1
void ngl_vk_set_effect_count(int on, int precise_on_borrowed_device);
int ngl_vk_effect_count(uint64_t *samples, uint64_t *screen);

/* [acct2-bro] 2026-11-23 c3camo v2: textures made of compressed blocks as stored (Call of Duty 3's BC7 camos), so they
 * take a quarter of an RGBA8 texture's memory and need no decoding on the CPU. ngl_vk_set_block_textures(1, has_it),
 * before ngl_vk_init or ngl_vk_init_on_device: ngl_vk's own device turns textureCompressionBC on when the GPU has it
 * and can sample BC7; on a borrowed device borrowed_device_has_it says whether its owner turned textureCompressionBC on
 * at vkCreateDevice (0: no block textures there). Never called (the default): the device is made exactly as before
 * and there are no block textures. A setting: it stays across ngl_vk_shutdown. ngl_vk_block_textures: 1 once ngl_vk
 * has started with them. ngl_vk_texture_blocks: a texture like ngl_vk_texture_levels' (sampled the same way: UNORM,
 * linear, its levels, the anisotropic sampler when it has more than one), its levels[i] being level i's blocks, max(1,
 * width >> i) x max(1, height >> i) texels as ceil(w / 4) x ceil(h / 4) blocks of 16 bytes, rows of blocks packed
 * (exactly that many bytes are read from each); level_count of them, stopping early at a NULL one, at most a full
 * chain. Returns its number (1 and up; ngl_vk_forget frees it like any other), or 0 when it can't be made (no block
 * textures, an unknown format): the caller then makes it from decoded pixels. Only NGL_VK_BLOCKS_BC7 (BC7 UNORM).
 * NGL_VK_BLOCK_TEXTURES tells a caller that this header has it. */
#define NGL_VK_BLOCK_TEXTURES 1
#define NGL_VK_BLOCKS_BC7 7u
void ngl_vk_set_block_textures(int on, int borrowed_device_has_it);
int ngl_vk_block_textures(void);
uint32_t ngl_vk_texture_blocks(uint32_t format, const void *const *levels, uint32_t level_count, uint32_t width,
                               uint32_t height);

/* A window to show the target in (Big Red One's own window). Called before ngl_vk_init: instance_extensions are the
 * instance extensions the window system needs (SDL_Vulkan_GetInstanceExtensions' list; the strings must outlive
 * ngl_vk_init), make_surface makes the window's surface once the instance exists (instance is a VkInstance and surface
 * points at a VkSurfaceKHR, as SDL_Vulkan_CreateSurface takes them; it returns 0 when it made one), and width x height
 * is the window's drawable size in pixels. ngl_vk_init then also makes a swapchain, and each draw shows the target in
 * the window, scaled to fit and centered on black, besides copying it out for the host as before. When the window
 * can't be used (no surface, no GPU that can show on it, no swapchain) ngl_vk says so and draws offscreen. present_mode
 * is how frames reach the screen: 0 in step with the display (FIFO, as the consoles did), 1 the newest frame at each
 * refresh without waiting (MAILBOX, when the GPU has it; side221: else IMMEDIATE, which may tear). */
typedef int (*ngl_vk_surface_maker)(void *instance, void *surface, void *user);
void ngl_vk_set_window(const char *const *instance_extensions, uint32_t extension_count,
                       ngl_vk_surface_maker make_surface, void *user, uint32_t width, uint32_t height,
                       int present_mode);

/* The window's drawable size changed (0 x 0 while it is minimized: nothing is shown then). */
void ngl_vk_window_resized(uint32_t width, uint32_t height);

/* [acct2-fh] 2026-11-14 Two window settings for Finest Hour's resolution options (dev/agents/acct2-fh/RESOLUTION.md
 * stage 5); a port that never calls them shows its frames as before. Both are settings: they stay across
 * ngl_vk_shutdown, and may be called before ngl_vk_init or while frames are drawn, on the thread that draws.
 *
 * ngl_vk_set_present_mode: ngl_vk_set_window's present_mode changed while the game runs (the swapchain is made again
 * at the next frame): 0 in step with the display (FIFO), 1 the newest frame at each refresh (MAILBOX, else IMMEDIATE),
 * 2 each frame shown the moment it is done (IMMEDIATE, which may tear, else MAILBOX).
 *
 * ngl_vk_set_window_scaling: how the finished target is scaled into the window, centered on black.
 * NGL_VK_SCALE_SMOOTH (the default, as always: fitted and filtered), NGL_VK_SCALE_SHARP (fitted, each pixel kept
 * sharp: nearest), NGL_VK_SCALE_INTEGER (the largest whole-number scale that fits, sharp; a target bigger than the
 * window is shrunk to fit as with SHARP). [rexglue-native thread2] 2026-12-01 winfit: where the picture goes (fitted,
 * stretched or 1:1) is ngl_vk_set_window_fit's, below; "fitted" here means the fit's place. */
#define NGL_VK_HAS_PRESENT_MODE 1
void ngl_vk_set_present_mode(int present_mode);
#define NGL_VK_HAS_WINDOW_SCALING 1
#define NGL_VK_SCALE_SMOOTH 0
#define NGL_VK_SCALE_SHARP 1
#define NGL_VK_SCALE_INTEGER 2
void ngl_vk_set_window_scaling(int scaling);

/* [acct2-fh] 2026-11-14 Two more scalings, AMD FidelityFX's, for ngl_vk_set_window_scaling (written again in ngl_vk's
 * own shaders from AMD's MIT-licensed algorithms; with ngl_vk_set_window_table, after the table):
 * NGL_VK_SCALE_CAS: Contrast Adaptive Sharpening of the picture as scaled to its place (filtered).
 * NGL_VK_SCALE_FSR: FidelityFX Super Resolution 1, the picture scaled up by EASU (a pass for each doubling, at most
 * fsr_passes) then sharpened by RCAS; a picture not smaller than its place goes through CAS.
 * ngl_vk_set_window_sharpness: CAS's sharpness 0..1 (0, the default, still sharpens a little, as CAS does), the stops
 * FSR's RCAS is less sharp by 0..2 (default 0.2), FSR's EASU passes at most 1..8 (default 1; the last pass takes the
 * picture the rest of the way). Settings: they stay across ngl_vk_shutdown. */
#define NGL_VK_HAS_WINDOW_FILTERS 1
#define NGL_VK_SCALE_CAS 3
#define NGL_VK_SCALE_FSR 4
void ngl_vk_set_window_sharpness(float cas_sharpness, float fsr_sharpness_reduction, int fsr_passes);

/* [rexglue-native thread2] 2026-12-01 winfit: where the finished target goes in the window. Player-chosen scaling:
 * stretch (default), fit or center (owner rule 2026-12-01); a player's display scaling is the one allowed exception to
 * "native never scales"). Applies to both window copies: ngl_vk's own
 * swapchain copy (ngl_vk_set_window) and ngl_vk_output into an image of another size. Outside the picture's place
 * is cleared to black on every present, so bars never show an older frame (with no bars there is nothing to clear).
 *  - NGL_VK_FIT_ASPECT: scaled uniformly, up or down, to the largest size that fits, centered on black bars.
 *  - NGL_VK_FIT_STRETCH: scaled to fill the whole window, each axis scaled on its own, as when a 4:3 picture is
 *    stretched over a wide screen (one non-uniform scale). No bars.
 *  - NGL_VK_FIT_CENTER: one target pixel to one window pixel, centered on black bars; a target larger than the
 *    window falls back to ASPECT (said once on stderr).
 * A target the same size as the window (or the output image) is copied as it is under every fit.
 * The filter (ngl_vk_set_window_scaling) is separate and applies on top, in ngl_vk's own window copy:
 *  - SMOOTH (linear) and SHARP (nearest) with every fit; they matter only when the picture is scaled.
 *  - CAS and FSR with ASPECT and STRETCH (CAS also sharpens a picture copied at its own size there, as before).
 *    Never with CENTER (owner's decision 12-01: CENTER means exactly the drawn pixels): CENTER shows the target
 *    nearest at 1:1, or linear in its ASPECT fallback, said once on stderr.
 *  - INTEGER with ASPECT: the largest whole multiple that fits, nearest (a target larger than the window is fitted,
 *    nearest). With CENTER: 1:1 is already a whole multiple (the fallback is nearest). With STRETCH: taken as SHARP,
 *    said once on stderr.
 * ngl_vk_output has no filter of its own to choose: it is always its pipeline's (linear, or the box mean when the
 * target is a whole multiple, NGL_VK_OUTPUT_BOX), at the place ngl_vk_window_rect gives.
 *
 * ngl_vk_set_window_fit: a setting, kept across ngl_vk_shutdown; called between frames, on the drawing thread, as
 * ngl_vk_set_target_size is (the next present uses it). An unknown value is taken as ASPECT. Once it has been
 * called its value always wins. Until then the fit is what each port had before this existed: CENTER for a port
 * that has called ngl_vk_set_target_size, ASPECT for one that hasn't.
 * ngl_vk_window_fit: the fit in effect now (that rule applied), one of the three.
 * ngl_vk_fit_rect: the place (x, y, w x h, in out's pixels) a src_w x src_h picture takes in an out_w x out_h image
 * under fit, nothing else. Pure arithmetic: any thread, no ngl_vk needed. CENTER falls back to ASPECT when src is
 * larger than out on either axis. A size of 0 gives 0,0 0 x 0.
 * ngl_vk_window_rect: the place ngl_vk really uses, the one source of truth for both window copies and for mapping
 * the mouse: ngl_vk_fit_rect with the fit in effect (ngl_vk_window_fit), and with the INTEGER filter under ASPECT
 * the largest whole multiple that fits (k = min(out_w / src_w, out_h / src_h) when src fits, k x src centered). It
 * reads the two settings, so it needs no ngl_vk running and may be called from any thread; called on another thread
 * while a setting changes it may give the previous frame's place. Pass the target's size (the size given to
 * ngl_vk_set_target_size, else the init's) and the window's drawable size (or ngl_vk_output's image size).
 * Mapping a window pixel (wx, wy) to a target pixel with that place:
 *   tx = (wx - x) * src_w / w, ty = (wy - y) * src_h / h; outside x <= wx < x + w, y <= wy < y + h it is on a bar
 *   (a click there is ignored). */
#define NGL_VK_WINDOW_FIT 1
enum { NGL_VK_FIT_ASPECT = 0, NGL_VK_FIT_STRETCH = 1, NGL_VK_FIT_CENTER = 2 };
void ngl_vk_set_window_fit(int fit);
int ngl_vk_window_fit(void);
void ngl_vk_fit_rect(int fit, uint32_t src_w, uint32_t src_h, uint32_t out_w, uint32_t out_h, int32_t *x,
                     int32_t *y, uint32_t *w, uint32_t *h);
void ngl_vk_window_rect(uint32_t src_w, uint32_t src_h, uint32_t out_w, uint32_t out_h, int32_t *x, int32_t *y,
                        uint32_t *w, uint32_t *h);

/* [rexglue-native thread2] 2026-12-01 winfit: something drawn over the window at the window's own resolution, after
 * the target has been placed in it (fitted, stretched or centered), so it is never scaled with the picture: the F2
 * settings window and any Dear ImGui overlay belong here. Ports should move their F2 / ImGui from ngl_vk_set_overlay
 * (ngl_vk_backend.h, which draws into the target: scaled with the picture, and in the host's read-back) to this one;
 * ngl_vk_set_overlay stays as it is for anything that should be part of the picture.
 *  - Only with ngl_vk's own window (ngl_vk_set_window). With ngl_vk_init_on_device there is no swapchain of ngl_vk's
 *    and fn is never called: the window's owner (Call of Duty 3's SDK presenter) draws its own UI.
 *  - fn(frame, user) is called once each shown frame, on the drawing thread, inside a render pass of ngl_vk's that
 *    has one color attachment, the swapchain image (frame->format), loaded with the placed picture and bars and
 *    stored; it ends in the layout the image is shown from. Record draws only: set your own viewport and scissor,
 *    bind your own pipeline (made for frame->render_pass, or any pass of the same format: they are compatible).
 *    Submitting from inside fn is allowed only on ngl_vk's own device, as ngl_vk_set_overlay allows it.
 *  - frame->render_pass is the same as long as the swapchain's format is; a new one means its pipelines must be made
 *    again (Dear ImGui: its Vulkan backend initialized again with that pass). image_count is the swapchain's images.
 *  - picture_* is the target's place in the window (ngl_vk_window_rect), for an overlay that wants to sit on it.
 *  - NULL: nothing (the default). A setting, kept across ngl_vk_shutdown. */
#define NGL_VK_WINDOW_OVERLAY 1
struct ngl_vk_window_overlay_frame {
    void *commands;             /* the frame's VkCommandBuffer, inside the render pass */
    uint64_t render_pass;       /* the VkRenderPass it is in (as a 64-bit value, like ngl_vk_output's handles) */
    uint32_t format;            /* the swapchain's VkFormat */
    uint32_t width, height;     /* the window's (swapchain's) size in pixels */
    uint32_t image_index;       /* the swapchain image drawn into, 0 .. image_count - 1 */
    uint32_t image_count;
    int32_t picture_x, picture_y;   /* the target's place in the window */
    uint32_t picture_width, picture_height;
};
typedef void (*ngl_vk_window_overlay_fn)(const struct ngl_vk_window_overlay_frame *frame, void *user);
void ngl_vk_set_window_overlay(ngl_vk_window_overlay_fn fn, void *user);

/* [rexglue-native thread2] 2026-12-01 winfit round 3: a debug read-back of the presented window picture, for proof
 * of what the player sees (the bars, the stretch, the centering, the window overlay). Off by default, and then it
 * costs nothing: no copy is recorded and the swapchain has no TRANSFER_SRC usage.
 *  - ngl_vk_set_window_readback(1): from the next frame, each shown swapchain image is copied out after the window
 *    overlay and before it is presented. Turning it on or off makes the swapchain again at the next frame (to add or
 *    drop TRANSFER_SRC usage); off also frees the copy. A setting, kept across ngl_vk_shutdown; call it between
 *    frames on the drawing thread. If the surface can't be copied from, it says so once on stderr and gives nothing.
 *  - ngl_vk_window_pixels: the last copied frame (it waits for that frame's GPU work, as ngl_vk_target_pixels does),
 *    rows packed (width x bytes per pixel, no padding), in the swapchain's format (*format, a VkFormat: usually
 *    VK_FORMAT_B8G8R8A8_UNORM, 44, so blue, green, red, alpha in memory). Valid until the next frame is drawn.
 *    NULL while off, before a frame was copied, when the surface can't be copied from, or with no window of
 *    ngl_vk's: on a borrowed device (ngl_vk_init_on_device: Call of Duty 3, where the SDK presenter owns the window)
 *    it is never active, said once. Drawing thread only. */
#define NGL_VK_WINDOW_READBACK 1
void ngl_vk_set_window_readback(int on);
const void *ngl_vk_window_pixels(uint32_t *width, uint32_t *height, uint32_t *format);

/* [acct2-ocr] 2026-11-13: a color table for what the window shows (Big Red One's gamma ramp: the game's brightness,
 * as the Xbox's display showed it). table is 256 words as ngl_vk_output's (red in the low byte, then green and blue:
 * a channel's value v becomes that channel of table[v]); it is copied, and each later draw shows the finished target
 * through it (drawn with ngl_vk_output's pipeline into an image of the target's size, then scaled into the window as
 * before). NULL, the default: the target as drawn. Only the window's picture changes: the target, its read-back
 * (ngl_vk_target_pixels) and ngl_vk_output stay as they were. NGL_VK_HAS_WINDOW_TABLE says it is there (acct2-fh's
 * ask, 17:47: Finest Hour builds against ngl_vk with or without it). */
#define NGL_VK_HAS_WINDOW_TABLE 1
void ngl_vk_set_window_table(const uint32_t *table);

/* 1 when draws are being shown in a window, 0 when they are offscreen. */
int ngl_vk_showing(void);

/* The GPU ngl_vk_init chose ("" before it). */
const char *ngl_vk_device_name(void);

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

/* How a mesh is lit (its draw's shading). */
enum {
    NGL_VK_SHADE_LIGHT,         /* one fixed light (the scene's lights come later) */
    NGL_VK_SHADE_LIGHTMAP,      /* its lightmap at the corners' second coordinates, doubled */
    NGL_VK_SHADE_VERTEX_COLOR,  /* its corners' colors, doubled */
    NGL_VK_SHADE_UNLIT,         /* its corners' colors as they are */
};

/* [rexglue-native] 2026-11-10 rn41q: a textured NGL_VK_SHADE_UNLIT draw's tint (its color is not used then) can carry
 * one of Call of Duty 3's unlit effects (the lanterns' glass, effect standard_7_1, and their flames, standard_10):
 * NGL_VK_TINT_EFFECT marks it; with NGL_VK_TINT_MAP_ALPHA its alpha is the texture's alone (not times the corners');
 * its low 4 bits are how many frames the texture holds side by side (0 or 1: it is one picture) and bits 4-7 the one
 * shown: read at u = (fract(u) + that frame) / frames, v = fract(v). */
enum {
    NGL_VK_TINT_EFFECT = 0x04000000,
    NGL_VK_TINT_MAP_ALPHA = 0x02000000,
    /* [rexglue-native] 2026-11-10 rn41x: a textured NGL_VK_SHADE_LIGHT draw with lit 1 (Call of Duty 3's SpeedTree
     * leaves, vertex shader 51732ACF1B6A87C5): its directional lights are times its corners' red (0 to 1, the leaf's
     * dimming) and not dimmed by the sun's shadow (the leaf pixel shader 6189945E43D7FBC8 reads none). */
    NGL_VK_TINT_LIGHT_DIMMED = 0x01000000,
    /* [rexglue-native] 2026-11-10 rn46c: a textured NGL_VK_SHADE_LIGHT draw with lit 1 and a lightmap texture set
     * (Call of Duty 3's SpeedTree branches and fronds, pixel shaders EA6B670C8ACDCED1 and F38DD169E44123DB): its
     * directional lights are times that texture's color at the corners' lightmap coordinates (the tree's
     * self-shadow map) and not dimmed by the sun's shadow; the ambient is not dimmed by it. Not with a normal map,
     * an environment map or two textures mixed (the lightmap's place is taken then).
     * [rexglue-native] 2026-11-10 21:40: moved from 0x00800000 to 0x02000000. Bit 23 is the top bit of the tint
     * color's red, so a textured lit draw that left a bright color in its tint was taken for a self-shadowed tree
     * (waw-decomp's 21:10 report: Call of Duty 2 handed 0x808080 with every draw). Now outside the color's 24 bits,
     * as the other flags are. The same number as NGL_VK_TINT_MAP_ALPHA: that one is read on textured
     * NGL_VK_SHADE_UNLIT draws with NGL_VK_TINT_EFFECT only, this one on NGL_VK_SHADE_LIGHT draws only. */
    NGL_VK_TINT_LIGHT_MAPPED = 0x02000000,
    /* [acct2-bro] 2026-11-13 rn67a: a textured NGL_VK_SHADE_LIGHT draw that is seen from one side only (Call of
     * Duty 3's old simple class, cdSimple: its draw sets the cull mode from its material, and an oak's leaf cards
     * show their front alone). No pipeline of ngl_vk culls, so mesh.frag drops the pixels of the faces that wind
     * clockwise on the screen (the game's D3DCULL_CW); with NGL_VK_TINT_OTHER_SIDE too, those that wind the other
     * way instead. The same number as NGL_VK_TINT_EFFECT: that one is read on textured NGL_VK_SHADE_UNLIT draws
     * only, this one on textured NGL_VK_SHADE_LIGHT draws only. NGL_VK_TINT_OTHER_SIDE is the tint color's lowest
     * bit (a textured draw's color is not used) and is read only with NGL_VK_TINT_ONE_SIDED. */
    NGL_VK_TINT_ONE_SIDED = 0x04000000,
    NGL_VK_TINT_OTHER_SIDE = 0x00000001,
};

/* How a mesh's pixels use its texture's alpha. */
enum {
    NGL_VK_ALPHA_OPAQUE,        /* not at all */
    NGL_VK_ALPHA_TEST,          /* a pixel is drawn only where alpha is above one half */
    NGL_VK_ALPHA_BLEND,         /* blended over what's behind it (drawn after the others, without writing depth) */
};

/* One mesh to draw. The matrices are Direct3D's (row-vector, 16 floats row by row): a corner at p lands at
 * p * world * view_projection, in Direct3D's clip space (z 0..1). Drawn with its texture, or in its tint's color,
 * lit as its shading says. */
struct ngl_vk_mesh_draw {
    uint32_t mesh;              /* from ngl_vk_mesh */
    uint32_t tint;              /* the color it is drawn in when it has no texture (28 bits are used) */
    uint32_t texture;           /* from ngl_vk_texture, or 0: no texture, the tint's color */
    uint32_t lightmap;          /* from ngl_vk_texture, for NGL_VK_SHADE_LIGHTMAP */
    uint32_t shading;           /* NGL_VK_SHADE_* */
    uint32_t alpha;             /* NGL_VK_ALPHA_* */
    uint32_t corners;           /* from ngl_vk_frame_corners, or 0: the mesh's own corners */
    float world[16];
    float view_projection[16];
    float fog[3];               /* start and end (distances from the eye) and the fog's amount at the end; end <= start:
                                 * no fog. [waw-decomp] 2026-11-10: a start below 0 asks for exponential fog instead
                                 * (Call of Duty 2's): the amount at the end x (1 - 2^(start x the distance)). */
    /* [waw-decomp] 2026-11-23: with a start below 0, the end is where the exponential fog begins: the amount at the
     * end x (1 - 2^(start x max(the distance - end, 0))). An end of 0 is the curve above (Call of Duty 2 passes 0);
     * an end below 0 is fog already at the eye (World at War's fog, kept = min(2^(c21.w - c21.y x c21.z x F x d), 1):
     * start -(c21.y x c21.z x F), end c21.w / (c21.y x c21.z x F)). NGL_VK_FOG_START says this header has it. */
#define NGL_VK_FOG_START 1
    uint32_t fog_color;         /* the fog's color, red, green, blue bytes, then the amount before the start (a byte) */
    /* NGL_VK_SHADE_LIGHT: when lit is 1, the scene's light for this mesh: the ambient color, plus one directional
     * light (light_direction is the way it travels, in world space; its color 0 for none, 0 to 4) and up to three
     * more (extra_light_count, below). When lit is 0, one fixed light from above. */
    uint32_t lit;
    float ambient[3];
    float light_direction[3];
    float light_color[3];
    /* Two textures mixed (Big Red One's cdWorldBlend): when blend_texture is set, the base texture and it are mixed by
     * the corners' alpha (it at the lightmap's coordinates), then multiplied by blend_light when that is set (at the
     * coordinates in the normal's place: its x and y), else not lit; shading and the normals aren't used then. Both
     * from ngl_vk_texture; 0 for none. blend_light without blend_texture (and not shiny): the draw is lit as its
     * shading says, then multiplied by it the same way (Big Red One's cdOcean foam, times the map over the sea). */
    uint32_t blend_texture;
    uint32_t blend_light;
    /* 1: NGL_VK_SHADE_LIGHTMAP's lightmap and NGL_VK_SHADE_VERTEX_COLOR's colors multiply once, as Big Red One's
     * pixel shaders do (cdWorld's 0x008A0280: t0 x t1); 0: doubled. */
    uint32_t light_once;
    /* For effects drawn as quads (Big Red One's particles): how many of the mesh's indices to draw, from its first
     * (0: all of them), and how an NGL_VK_ALPHA_BLEND draw goes onto what's behind it (NGL_VK_BLEND_*). */
    uint32_t index_count;
    uint32_t blend;
    /* A shiny surface (Call of Duty 3's guns): env_texture, an environment map, looked up as a sphere map by the
     * surface's normal turned toward the eye (0.5 + 0.5 x its x and y), times env_mask's color at the base texture's
     * coordinates (or as it is without one), and added to the lit color. Not with two textures mixed or a lightmap.
     * Both from ngl_vk_texture; 0 for none. */
    uint32_t env_texture;
    uint32_t env_mask;
    /* 1: two textures mixed by blend_texture's alpha times the corners' (Big Red One's cdOcean: its second layer by
     * its own alpha x the share the sea shows); 0: by the corners' alpha alone. */
    uint32_t blend_by_alpha;
    /* NGL_VK_SHADE_LIGHT with lit 1: up to three more directional lights beside the first (Call of Duty 3's vertex
     * shaders light by four: the normal against each one's direction, at least 0, times its color, plus the
     * ambient), each the way it travels in world space and its color (0 to 4); extra_light_count of them, 0 for none.
     * light_saturate 1: the ambient and the lights together are held to 1 before the texture, as those shaders'
     * saturated vertex color is; 0: not held. */
    uint32_t extra_light_count;
    float extra_light_direction[3][3];
    float extra_light_color[3][3];
    uint32_t light_saturate;
    /* The sun's shadow (ngl_vk_set_sun_shadow; Call of Duty 3's sun cascades). shadow_caster 1: drawn into the shadow
     * map too (depth only, alpha-tested as it is drawn; not when blended). sun_shadowed 1: its first light (or the
     * fixed light) is dimmed where the shadow map has something nearer the sun; its view_projection must be the
     * camera's given to ngl_vk_set_sun_shadow. Both 0: as before.
     * [rexglue-native thread2] 2026-11-24 split: with ngl_vk_set_sun_shadows (one map per split-screen view), a
     * value n from 1 to NGL_VK_SUN_SHADOWS names map n - 1: shadow_caster n is drawn into map n - 1 only, and
     * sun_shadowed n reads map n - 1 (its view_projection must then be that map's camera). So 1 keeps its old meaning
     * (map 0, the only map ngl_vk_set_sun_shadow sets). A value naming a map not set this frame: not drawn into any map,
     * not dimmed. Any other nonzero value (above NGL_VK_SUN_SHADOWS; the port's 0xFFFFFFFF "no rows yet" mark) is taken
     * as 1, as every nonzero value was before maps were counted. */
    uint32_t shadow_caster;
    uint32_t sun_shadowed;
    /* 1 (a blended draw; Call of Duty 3's particles): faded where it nears the opaque meshes behind it, its alpha times
     * saturate((their depth - its depth) x scale), each corner's scale in its lightmap u's place (1 / the depth a
     * soft distance farther on, less its own: the game's soft particles). 0: as before. [rexglue-native thread2]
     * 2026-11-24 rz: with ngl_vk_set_reversed_depth(1), saturate((its depth - theirs) x scale), the scale still
     * positive (1 / its own depth less the depth a soft distance farther on; a negative scale keeps its meaning, the
     * draw's own depth in the lightmap v, given 1 near to 0 far). */
    uint32_t soft_depth;
    /* Call of Duty 3's per-pixel lit models (the gun and arms: pixel shader CDBAC6026B525050), NGL_VK_SHADE_LIGHT
     * with lit 1 only, not shiny: normal_map bends the normal the ambient and the lights see (a DXT5 normal map: x
     * and y in alpha and green, 2t - 1, at the base texture's coordinates; its frame from the screen slopes of the
     * position and those coordinates); specular_map adds a highlight from the first light (power 30, toward the
     * eye) times its color. Both from ngl_vk_texture; 0 for none. */
    uint32_t normal_map;
    uint32_t specular_map;
    /* NGL_VK_SHADE_LIGHTMAP with lit 1, Call of Duty 3's lightmapped world (its pixel shaders 141294CDC7C97127,
     * E72CD0D5E1523920 and their kin): when lightmap_scale is above 0, the light is
     *     lightmap_scale x (the lightmap's color x (1 + lightmap_up x the normal's up part, world z)
     *                       + the first light's color x the lightmap's alpha x the normal against that light)
     * instead of the lightmap doubled (or once): the first light is the sun (its color is the game's
     * COD_SHADOW_PROJCOLOR), and the lightmap's alpha is how much of it reaches there, times the sun's shadow map
     * when sun_shadowed is 1 (the shaders with COD_SHADOW_DEPTHMAP). lightmap_scale is the lightmap's fetch exponent
     * as a factor (1: none). The ambient and extra lights aren't used. 0: as before. */
    float lightmap_scale;
    float lightmap_up;
    /* With lightmap_scale above 0, or with lit 1: up to two nearby point lights (the game's LIGHT_POSITION1/2,
     * LIGHT_COLOR1/2 and LIGHT_INVFAR1/2), each adding its color x saturate(1 - its distance x inverse range) x the
     * normal against it to the light (before lightmap_scale): x, y, z its place in world space (as world maps the
     * mesh), its inverse range (1 / the distance it reaches), then red, green, blue (0 up: a fire is about 10) and an
     * unused float. point_light_count 0: none. */
    uint32_t point_light_count;
    float point_light[2][8];
    /* With lit 1: Call of Duty 3's per-pixel lit models' light, as the game hands each of their draws (its lighting,
     * 0x82142360; their pixel shaders' IrradianceCoeffs_0..8): nine rows of red, green and blue against xx, yy, zz,
     * xy, yz, zx, x, y and z of the normal, in the mesh's own space (the caller turns them), taken in place of the
     * ambient when irradiance_rows is 9 (0: none). The rows hold the set's ambient and its other lights, so such a
     * draw takes no extra lights. */
    uint32_t irradiance_rows;
    float irradiance[9][3];
    /* 1: its alpha is its corners' alpha alone, not its base texture's (Call of Duty 3's lightmapped world's second
     * layer, DiffuseMapB: drawn again over the first, blended by the weight each corner carries, lit the same way, so
     * the two come out as the game's shader mixes them). 0: as before.
     * [waw-decomp] 2026-11-24 (proposal): 2 (NGL_VK_CORNER_TIMES_MAP): the corners' alpha times the base texture's
     * (World at War's second layers whose map has its own alpha; Call of Duty 2's grime). */
    uint32_t corner_alpha;
#define NGL_VK_CORNER_TIMES_MAP 2
    /* [rexglue-native] 2026-11-09: split screen (Call of Duty 3's 2 to 4 local players). When scissor_width is above
     * 0, the draw only touches the target's pixels from scissor_x, scissor_y (its top-left corner, as the picture is
     * shown) to scissor_x + scissor_width, scissor_y + scissor_height: each player's view (its view_projection already
     * puts it in its own part of the screen) stays in its part. 0: the whole target, as before. */
    int32_t scissor_x, scissor_y;
    uint32_t scissor_width, scissor_height;
    /* [rexglue-native] 2026-11-09: Call of Duty 3's uniforms (the soldiers' bodies and some heads: the game's fabric
     * pixel shader 3BA30872B3955C23). With normal_map and specular_map set and lit 1, and both of these set (from
     * ngl_vk_texture; 0: none, drawn as before):
     *   - fabric_mask (the material's Fabric_Mask) and normal_swatch (its Normal_Swatch, a woven detail normal map, DXT5
     *     like the normal map). The swatch is read at (the coordinates - 0.5) x fabric_swatch_repeat + 0.5, combined
     *     with the normal map's normal (n.x s.z + s.x n.z, n.y s.z + s.y n.z, n.z s.z), and blended into it per
     *     channel by the mask's red, green and blue;
     *   - the base texture becomes fabric_diffuse_scale x a mix of it and pow(it, fabric_sheen) (red, green, blue), by
     *     how grazing the eye's view of the surface is (t = saturate(1 - normal . toward the eye), t^2 (3 - 2t));
     *   - the specular map takes highlights of power fabric_specular_power from the first light (times the sun's
     *     shadow) and from the nearby point lights (times their falloff), each toward the eye.
     * The numbers are the shader's own literals: 28.717, 0.51, (0.50694, 0.583088, 0.71) and 30. Needs a device with
     * six descriptor sets (every desktop driver has eight or more); with fewer, these draws stay bumped as before. */
    uint32_t fabric_mask;
    uint32_t normal_swatch;
    float fabric_swatch_repeat;
    float fabric_diffuse_scale;
    float fabric_sheen[3];
    float fabric_specular_power;
    /* [rexglue-native] 2026-11-09 rn30: the soldiers' own uniforms (third person) are drawn by another pixel shader,
     * 21168F53BCF9D156 (3BA30872B3955C23 draws only the view model's sleeves). With fabric_shadow_floor above 0, the
     * first light's color becomes max(mix(its color x the sun's shadow, 1, saturate(fabric_shadow_fade x the view
     * depth)), fabric_shadow_floor), for its light and its highlights: the game's COD_SHADOW_GREYLEVEL (0.4 in The Mace)
     * and COD_SHADOW_FARZ (0.001). 0: as 3BA30872B3955C23 (memset draws, Big Red One's, stay as before). */
    float fabric_shadow_floor;
    float fabric_shadow_fade;
    /* [rexglue-native] 2026-11-09 rn32: Call of Duty 3's soldiers' skin (the heads: the game's pixel shader
     * 3949D29E09A78AA1). With normal_map and specular_map set and lit 1, noise_swatch set (the material's Noise_Swatch,
     * from ngl_vk_texture) and fabric_mask 0:
     *   - the normal map bends the normal as for any bumped draw (no swatch is folded in);
     *   - the base texture becomes it x mix(skin_edge_lift, 1, s), s = t^2 (3 - 2t), t = saturate(normal . toward the
     *     eye): skin_edge_lift times it where the surface is seen edge-on, itself where it faces the eye;
     *   - the highlights (power fabric_specular_power, from the first light and the nearby point lights) are taken by
     *     mix(skin_specular_scale x the specular map, the noise swatch, skin_noise_mix), the swatch read at (the
     *     coordinates - 0.5) x fabric_swatch_repeat + 0.5;
     *   - the first light as fabric_shadow_floor and fabric_shadow_fade say (the same as the soldiers' uniforms).
     * The shader's own literals: 1.215, 0.4, 0.38, 11.018 and 68.528. 0 (memset draws): as before.
     * rn40t: the soldiers' helmets (the game's 1D4725CEF0551EBB, the same form without a noise swatch) are drawn this
     * way with 1.737, 2.38486 and 13.662, their specular map in noise_swatch and skin_noise_mix 0 (it adds nothing). */
    uint32_t noise_swatch;
    float skin_edge_lift;
    float skin_specular_scale;
    float skin_noise_mix;
    /* [rexglue-native] 2026-11-10 rn40x: and with skin_swatch set (a woven Normal_Swatch, DXT5 like the normal map, from
     * ngl_vk_texture) and skin_swatch_repeat above 0, the swatch read at (the coordinates - 0.5) x skin_swatch_repeat +
     * 0.5 is folded into the normal map whole (as the uniforms' fabric_mask would with a mask of 1): the game's
     * ADC02DCE4FDC9253 (helmets and bodies with a woven swatch; 1.737, 3.641, 0.345, 23.783, 28.717, 13.662). 0 (memset
     * draws): no swatch. */
    uint32_t skin_swatch;
    float skin_swatch_repeat;
    /* [rexglue-native] 2026-11-10 rn40y: and with skin_terminator_scale above 0, the first light and the nearby point
     * lights are each also taken by s = t^2 (3 - 2t), t = saturate(skin_terminator_scale x (the vertex normal, not the
     * normal map's, . toward the light + skin_terminator_bias)): they fade out where the surface itself turns from
     * the light. The game's 2340DF59702A9AD4 (the Polish infantry's heads drawn without a specular map; 0.2 and 5,
     * its c254.y and c254.w). 0 (memset draws): none. */
    float skin_terminator_bias;
    float skin_terminator_scale;
    /* [rexglue-native] 2026-11-09 rn34: Call of Duty 3's gun metal (the Springfield, the BREN: the game's pixel shader
     * CFC45995D1294CCE). With normal_map and specular_map set and lit 1, metal_cube set (an environment cube, from
     * ngl_vk_texture_cube), and fabric_mask and noise_swatch 0:
     *   - the normal map bends the normal as for any bumped draw;
     *   - the base texture becomes metal_hue (red, green, blue) x it, and the light (the irradiance rows, the first light
     *     x the sun's shadow x N.L, the nearby point lights x their falloff x N.L) times metal_brightness;
     *   - the highlights: metal_brightness x (the first light x the shadow, and the nearby point lights x their falloff)
     *     x saturate(N.H)^metal_power, toward the eye's own place, without N.L; plus metal_reflection x the cube at the
     *     eye's reflection about the normal in world space, read as the game reads it: at (x, z, y) of that reflection
     *     plus metal_cube_bias on each part;
     *   - those times a mask: the specular map + metal_scratch's color (0 for none) + mix(the base texture as it was,
     *     metal_rim, s), s = t^2 (3 - 2t), t = saturate(metal_rim_scale x (metal_rim_edge - N.V)).
     * Out: the base x the light + the highlights x the mask. The material's numbers are the game's texture_brightness,
     * Reflection_Amt, SpecularPower and Metal_Hue (its c29-c32); the rest the shader's literals (0.337, 3.546, (0.294,
     * 0.316, 0.412)). Needs a device that binds seven descriptor sets; with fewer, drawn bumped as before. 0 (memset
     * draws): as before. */
    uint32_t metal_cube;
    uint32_t metal_scratch;
    float metal_hue[3];
    float metal_brightness;
    float metal_reflection;
    float metal_power;
    float metal_rim[3];
    float metal_rim_edge;
    float metal_rim_scale;
    float metal_cube_bias;
    /* [rexglue-native] 2026-11-09 rn36: Call of Duty 3's detail-mapped vehicle metal (The Mace's tank body: the game's
     * pixel shaders C90DF51FF5AAF4F8 in the sun's shadow range and 8E7F713B9E3C1FAD beyond it). With normal_map and
     * specular_map set and lit 1, detail_map set (the material's Detail map, a DXT5 normal map like the normal map, from
     * ngl_vk_texture), and fabric_mask, noise_swatch and metal_cube 0:
     *   - the detail map is read at the coordinates x detail_repeat and folded into the normal map's normal everywhere:
     *     (n.x d' + d.x n', n.y d' + d.y n', n.z d.z), n' = n.z x detail_normal_scale, d' = d.z x detail_scale;
     *   - highlights of power detail_specular_power from the first light and the nearby point lights, toward the eye's
     *     own place, without N.L, times the specular map;
     *   - the first light as fabric_shadow_floor and fabric_shadow_fade say (0 for both: as it is).
     * The numbers are the material's (the shaders' c31-c34 / c27-c30). Needs a device that binds six descriptor sets;
     * with fewer, drawn bumped as before. 0 (memset draws): as before. */
    uint32_t detail_map;
    float detail_repeat;
    float detail_scale;
    float detail_normal_scale;
    float detail_specular_power;
    /* [rexglue-native] 2026-11-10 rn39: Call of Duty 3's bumped vehicle parts with a specular map (The Mace's tank
     * treads and wheels: the game's pixel shaders B2E0DA0062DFF88D and 9A3D3175A6CAFE56, the treads, and
     * 7D4E7CAD9503762D, the wheels; beyond the sun's shadow range BA59B7419D390DB8 / E470EE60FDF3D47D and the treads'
     * unshadowed pass). With normal_map and specular_map set and lit 1, vehicle_bumped 1, and fabric_mask,
     * noise_swatch, metal_cube and detail_map 0:
     *   - the normal map's x and y are scaled by vehicle_normal_scale (its z from the unscaled ones);
     *   - highlights of power vehicle_specular_power from the first light and the nearby point lights, toward the
     *     eye's own place, without N.L, times the specular map;
     *   - the first light as fabric_shadow_floor and fabric_shadow_fade say (the same as the soldiers' uniforms; 0 for
     *     both, as all but B2E0DA00 have: as it is).
     * The numbers are the material's (B2E0DA00's c31.x and c32.x, c29 and c30 the fade and the floor). Needs a device
     * that binds six descriptor sets; with fewer, drawn bumped as before. 0 (memset draws): as before. */
    uint32_t vehicle_bumped;
    float vehicle_normal_scale;
    float vehicle_specular_power;
    /* [rexglue-native] 2026-11-10 rn40: Call of Duty 3's glass with an environment cube (the soldiers' goggle lenses:
     * the game's per-pixel lit models' pixel shader FC767C09DBD34C2A with a cube in its tf1, drawn blended by alpha).
     * With lens_cube a cube texture, a color map, lit 1 and shading NGL_VK_SHADE_LIGHT, no normal map, environment map
     * or second texture, and the draw blended (NGL_VK_ALPHA_BLEND):
     *   color = the color map x its alpha x (the irradiance rows + lens_sun_color x N.L + the nearby point lights)
     *           + (highlights of power lens_power from that sun and the nearby point lights, toward the eye's own place,
     *              + the cube along the eye's reflection about the normal) x (1 - the alpha) x lens_reflection,
     *   alpha = the color map's alpha;
     * the sun at lens_sun_place (in the world, as the point lights), no shadow (that shader reads none), and
     * lens_cube_bias added to each part of the cube's direction. The numbers are the pass's (c31.x, c30, c29 and c16.x;
     * the power its literal c255.w, 300). Needs a device that binds six descriptor sets; with fewer, or lens_cube 0
     * (memset draws): as before.
     * rn40e: with lens_opaque 1, the soldiers' eyes (the game's pixel shader 5931940F174EA055; rn40e-rn40m took them
     * for the helmets, which are drawn as the skin, noise_swatch) the same way, but opaque and without the alpha's
     * parts:
     *   color = the color map x (the irradiance rows + sun x N.L + the nearby point lights)
     *           + (highlights of power lens_power + the cube x lens_reflection) x lens_tint,
     *   sun = max(mix(lens_sun_color x the sun's shadow, 1, saturate(lens_shadow_fade x the view depth)),
     *             lens_shadow_floor) when lens_shadow_floor > 0, else lens_sun_color (the glass reads no shadow).
     * The glass's lens_tint is 1 1 1. */
    uint32_t lens_cube;
    float lens_reflection;
    float lens_power;
    float lens_cube_bias;
    float lens_sun_place[3];
    float lens_sun_color[3];
    uint32_t lens_opaque;
    float lens_tint[3];
    float lens_shadow_floor;
    float lens_shadow_fade;
    /* [rexglue-native] 2026-11-10 rn40m: a check of the eyes' parts (ngl_side's cod3_debug_ngl_side_eyes_show):
     * 0 (memset draws) the whole as above; 1 only their light (the color map as white, no highlights or cube); 2 only
     * the color map (lit by 1, no highlights or cube); 3 magenta. */
    uint32_t lens_show;
    /* [waw-decomp] 2026-11-10: Call of Duty 2's water (the game's water.hlsl; on the Xbox 360 its pixel shader
     * DD12484223A211FC). With water_cube a cube texture (from ngl_vk_texture_cube), texture the water's height map (its
     * red, read repeating and blended between its four nearest texels), no second texture, environment map, normal
     * map, metal_cube or lens_cube, on a device that binds six descriptor sets, the draw is water. The mesh's own
     * space is taken for the world's, z up. Per pixel, with e the unit way from the eye to the pixel and uv its
     * texture coordinates:
     *   - uv moves by (0.5 - the height at uv / 2) x e.xy x 1.5 / 64;
     *   - the ripples' height there is three octaves of the map (the height at uv, + 0.6 x that at 3.7 uv, + 0.36 x
     *     that at 13.69 uv); from it at uv, at uv + (0.5 / 128, 0) and at uv + (0, 0.5 / 128) the normal
     *     n = normalize(across - here, along - here, 1);
     *   - m = e mirrored about n; the cube is read at (m.x, m.y, |m.z|);
     *   - color = mix(water_color x n.z, the cube's color, the cube's alpha)
     *             + max(m . water_sun_toward, 0)^64 x water_sun_color;
     *   - its alpha is its corners' alone; it is fogged as other draws (not with NGL_VK_SHADE_UNLIT).
     * water_sun_toward is the unit way toward the sun in the mesh's own space. water_cube 0 (memset draws): not
     * water, everything as before. */
    uint32_t water_cube;
    float water_color[3];
    float water_sun_toward[3];
    float water_sun_color[3];
    /* [rexglue-native] 2026-11-10: Call of Duty 3's effect layer. The game draws its smoke, dust and fire into a
     * target of half the picture's width and height, tested against the picture's depth at every second pixel, and
     * blends that target back over the picture with a filter of its own (its pixel shader 8E6F505DEE7CDF9E: an even
     * pixel takes its own layer pixel, an odd one the mean of those it lies between, or one of them whole at a depth
     * edge). effect_layer 1 on an NGL_VK_ALPHA_BLEND draw: drawn into that layer, in the order given among the
     * layer's draws, with the blending its `blend` asks for (NGL_VK_BLEND_ALPHA or NGL_VK_BLEND_ADD); the layer goes
     * over the picture after the other blended draws and before the depth of field and the tint. A soft draw
     * (soft_depth) fades by the layer's own depth. 0 (memset draws), or a device where the layer couldn't be made:
     * drawn straight into the picture, as before. */
    uint32_t effect_layer;
    /* [waw-decomp] 2026-11-10: Call of Duty 2's models with a specular map (its "_s" model shaders: the soldiers'
     * lprobe_s_pfog, on the Xbox 360 pixel shader 98A77B2DFA1049B4; the PC copy's lightprobe.hlsl). With normal_map
     * and specular_map set and lit 1 (the bumped path), specular_lookup a texture, and none of fabric_mask,
     * noise_swatch, metal_cube, detail_map, vehicle_bumped, blend_light, on a device that binds six descriptor sets:
     *   - the normal map's x and y (read as the bumped path reads them: alpha and green, each 2t - 1) bend the
     *     normal as N + x T + y B, made unit length, T and B the frame's unit ways along rising u and rising v (from
     *     the screen's slopes); the map gives no z;
     *   - the light is the bumped path's (the irradiance rows or the ambient, and the lights) at that normal;
     *   - the highlight, added to the lit color: the specular map's color x specular_lookup_color x the lookup
     *     texture read at (the specular map's alpha, N . H) x mix(specular_lookup_shadowed, 1, how much of the sun
     *     reaches the pixel), H halfway between the ways to the first light and to the eye's own place;
     *   - the color map is multiplied by the corners' color (18:23; the game's instruction 38).
     * The lookup texture is the game's own picture of a highlight's strength (sharpness across, N . H down); it is
     * read clamped, its top level only. specular_lookup 0 (memset draws): everything as before.
     * [waw-decomp] 2026-11-10 21:40, its second half: the same three fields and specular_map on a lightmapped draw
     * with a sun (NGL_VK_SHADE_LIGHTMAP, lit 1, lightmap_scale above 0; Call of Duty 2's world, its lmap_s shaders,
     * 6C7F0E21C61DF68F's instructions 14, 17, 29 to 31 and 39), no second texture or blend_light: added to the lit
     * color, the specular map's color x specular_lookup_color x the lookup read at (the specular map's alpha, N . H) x
     * mix(specular_lookup_shadowed, 1, the lightmap's alpha (the sun's share) x how much of the sun reaches the
     * pixel); N the corners' normal (the lightmap sits where a normal map would), H halfway between the ways to the
     * first light and to the eye. The specular map is read at the color map's coordinates. Before this such a draw
     * ignored the four fields. */
    uint32_t specular_lookup;
    float specular_lookup_color[3];
    float specular_lookup_shadowed;
    /* [waw-decomp] 2026-11-10: one third-degree term more for the irradiance rows (irradiance_rows 9), added to
     * their light: irradiance_cubic x (a . n)(b . n)(c . n), n the normal and a, b, c the three rows of
     * irradiance_cubic_axes, all in the mesh's own space. Call of Duty 2's light grid needs it: its eight weights
     * are (1 +- a)(1 +- b)(1 +- c) / 8 along three axes of its own, and the nine rows hold all of that but the
     * product of the three. Not for fabric, glass or water draws (their own numbers lie where it goes in the
     * draw's slot). The axes' first row all 0 (memset draws): none, everything as before. */
    float irradiance_cubic[3];
    float irradiance_cubic_axes[3][3];
    /* [waw-decomp] 2026-11-10: Call of Duty 2's light grid for a lit model (lit 1; not a fabric, glass or water
     * draw, no other cube), read as the game's lprobe pixel shaders read it. grid_cube is a cube texture
     * (ngl_vk_texture_cube) of four weights by direction. The light at a normal n of the mesh's own space, turned to
     * the world by grid_turn's three rows (the world's part k is n . grid_turn[k]), is for each color c (0 red,
     * 1 green, 2 blue)
     *     the cube at that direction . grid_colors[2c] + the cube at the opposite direction . grid_colors[2c + 1],
     * the cube's red, green, blue and alpha against the four numbers. It takes the place of the ambient and of the
     * irradiance rows, which stay the light where the device binds four descriptor sets only; the lights are added
     * as before. grid_cube 0 (memset draws): everything as before. */
    uint32_t grid_cube;
    float grid_colors[6][4];
    float grid_turn[3][3];
    /* [waw-decomp] 2026-11-10: Call of Duty 2's detail map (its pixel shaders with "_dtl" in their names; the PC
     * copy's shade.hlsl: sample.rgb += tex2D(detailMapSampler, texCoords * detailScale.xy).rgb - 0.5; on the Xbox
     * 360 lmap_s_dtl_pfog 6C7F0E21C61DF68F, instructions 19, 27 and 33). With detail_add_map a 2D texture, on a draw
     * that is not a fabric, glass or water draw and on a device that binds six descriptor sets, the color map's
     * color becomes itself + the detail map's at the texture coordinates x detail_add_repeat (wrapped) +
     * detail_add_offset (the game's: -0.5), not below 0, before the corners' color and the light multiply it.
     * detail_add_map 0 (memset draws): everything as before. */
    uint32_t detail_add_map;
    float detail_add_repeat[2];
    float detail_add_offset;
    /* [waw-decomp] 2026-11-11: Call of Duty 2's world by its normal map (its lmap shaders, such as 6C7F0E21C61DF68F:
     * instructions 4 and 9 to 13 make the normal N + (2x - 1) V + (2y - 1) W, of unit length, x and y the normal
     * map's, V and W the corners' two vectors; 35 to 37 and 14 use it for the sun and for the highlight). On a
     * lightmapped draw with a sun (NGL_VK_SHADE_LIGHTMAP, lit 1, lightmap_scale above 0) that is not of the fabric's,
     * the glass's or the water's kinds, on a device that binds the fabric's sets, with world_normal_map a 2D texture
     * laid out as the bumped path's normal_map (the bend along rising u in alpha, along rising v in green, each
     * 2t - 1; read at the texture coordinates, wrapped):
     *   - the normal the sun's part of the light and the highlight (specular_lookup's second half) see is the
     *     corners' normal + the two bends along the screen slopes' frame (each way of unit length), made unit
     *     length; the lightmap's own color is as before;
     *   - the map rides in set 4, where a world surface's highlights' lookup rode, so on such a draw the lookup is
     *     read from world_tables instead: a cube from ngl_vk_texture_cube whose +z face holds it (across: the
     *     specular map's alpha; down: N . H), read inside the face, its top level only. A draw with a
     *     specular_lookup and a world_normal_map but no world_tables is drawn as before, without the normal map; a
     *     draw without a highlight needs no world_tables.
     * world_normal_map 0 (memset draws): everything as before. NGL_VK_WORLD_NORMAL_MAP tells a caller that this
     * header has the two fields. */
#define NGL_VK_WORLD_NORMAL_MAP 1
    uint32_t world_normal_map;
    uint32_t world_tables;
    /* [rexglue-native] 2026-11-10 rn46m: Call of Duty 3's props with an overlay map (crates and boxes: effect
     * "standard_18", the game's pixel shader 9960D40B0F3CECA1, lit as the bumped vehicle parts are). On a
     * vehicle_bumped draw (see there) with overlay_map set (from ngl_vk_texture, not a cube) and overlay_scale above 0,
     * the base texture's color is darkened by the overlay before the light:
     *   - the overlay is read at (0.94 + a cos(angle) + b sin(angle), 0.5 - a sin(angle) + b cos(angle)), with
     *     a = (u - 0.5) x overlay_scale - 0.44 and b = (v - 0.5) x overlay_scale (angle 0: about the map's middle);
     *   - t = clamp((overlay - overlay_key) / (0.059 - overlay_key), 0, 1) for each of red, green and blue, and the
     *     color x t x t x (3 - 2 t): as it is where the overlay is dark, black where the overlay reaches the key.
     * overlay_angle is in radians (the game's constant is in turns: 2 pi x fract(turns + 0.5) - pi). Needs a device
     * that binds six descriptor sets (the map rides in set 4, which a vehicle_bumped draw leaves empty); with fewer,
     * no overlay. overlay_map 0 (memset draws): everything as before. */
    uint32_t overlay_map;
    float overlay_scale;
    float overlay_angle;
    float overlay_key[3];
    /* [rexglue-native-world] 2026-11-11 w1: Call of Duty 3's SpeedTree leaves (the game's leaf vertex shader
     * 51732ACF1B6A87C5 turns each leaf card to face the camera). billboard 1: each corner's lightmap u and v (such a
     * draw has no lightmap) are its offset from its position across and up the view, in the mesh's own units; the
     * corner is drawn at its position + u x the view's right + v x the view's up, both unit ways in the mesh's own
     * space (from the view-projection: in the sun's shadow map, the light's). 0 (memset draws): as before.
     * NGL_VK_BILLBOARD tells a caller that this header has the field. */
#define NGL_VK_BILLBOARD 1
    uint32_t billboard;
    /* [rexglue-native-guns] 2026-11-11: the gun metal's reflection blurred as Call of Duty 3's metal shaders blur
     * it (CFC45995D1294CCE's instructions 59-90 and its kin's: the cube read with register gradients,
     * setGradientH/V). On a metal_cube draw with metal_cube_blur above 0, the cube is read at the reflection R
     * (world space, z up; read at R.x, R.z, R.y as before) with the gradients metal_cube_blur x (0, -R.y / |R.z|,
     * sign R.z) and metal_cube_blur / |R.z| x (R.y^2 + R.z^2, -R.x R.z, -R.x R.y), in the cube's own axes.
     * metal_cube_blur 0 (memset draws): the cube read at the level the screen gives, as before.
     * NGL_VK_METAL_CUBE_BLUR tells a caller that this header has it. */
#define NGL_VK_METAL_CUBE_BLUR 1
    float metal_cube_blur;
    /* [acct2-bro] 2026-11-11: the gun metal's mask with a grey floor, as Call of Duty 3's 687855C9BA600FC3 (the
     * Thompson) has it (its instructions 76-90 and 132). On a metal_cube draw with metal_mask_floor above 0 the mask
     * is the specular map + metal_scratch's color + metal_mask_floor + s x metal_rim (the rim added to a grey), in
     * place of the specular map + the scratch + mix(the base texture, metal_rim, s); s as above.
     * metal_mask_floor 0 (memset draws): as before. NGL_VK_METAL_MASK_FLOOR tells a caller that this header has it. */
#define NGL_VK_METAL_MASK_FLOOR 1
    float metal_mask_floor;
    /* [acct2-bro] 2026-11-12: the gun metal's Normal_Map_Depth, as Call of Duty 3's 687855C9BA600FC3 (the Thompson,
     * instructions 21-26: c36.x) and CC31EB0C3D04DBEF / 35841B3D12A90CA4 (the M1 Garand: c29.x) have it. On a
     * metal_cube draw with metal_normal_depth above 0 the normal map's x and y are multiplied by it; its z stays the
     * one from the unscaled x and y. metal_normal_depth 0 (memset draws): the map as it is, as before.
     * NGL_VK_METAL_NORMAL_DEPTH tells a caller that this header has it. */
#define NGL_VK_METAL_NORMAL_DEPTH 1
    float metal_normal_depth;
    /* [acct2-bro] 2026-11-12: Call of Duty 3's bumped world, step 1: its normal (the game's pixel shaders
     * 141294CDC7C97127, 3CC8661DDBB318D9, 6D703BD4597C9D00 and kin, read whole: the first one's instructions 17-41;
     * dev/agents/rexglue-native/RENDER-NOTES.md has the formulas). On a draw world_normal_map applies to (above)
     * that has no specular_lookup, world_bump_scale not 0 says the map is read that game's way, not Call of Duty 2's:
     *   - x and y are the map's alpha and green, each 2t - 1, and z = sqrt(1 - x^2 - y^2);
     *   - with world_detail_normal_map a 2D texture packed the same way and world_detail_repeat above 0, the detail
     *     map is read at the texture coordinates x world_detail_repeat (wrapped) and the two are mixed as the
     *     shader mixes them: (x, y) = world_bump_scale x the map's (x, y) x the detail's z + world_detail_scale x
     *     the detail's (x, y) x the map's z, and z = the two z's multiplied; without one, (x, y) =
     *     world_bump_scale x the map's (x, y) and z stays the map's;
     *   - the normal is x along the frame's first way + y along its second + z along the corner's normal, made
     *     unit length; the frame is world_normal_map's (from the screen slopes of the position and the texture
     *     coordinates, each way of unit length). world_bump_frame turns it about, for tests: bit 0 x the other
     *     way, bit 1 y the other way, bit 2 x and y changed over.
     * The lightmap's up term, the sun's part and the nearby lights see that normal. world_bump_scale 0 (memset
     * draws): as before. NGL_VK_WORLD_BUMP tells a caller that this header has the fields. */
#define NGL_VK_WORLD_BUMP 1
    float world_bump_scale;
    uint32_t world_detail_normal_map;
    float world_detail_scale;
    float world_detail_repeat;
    uint32_t world_bump_frame;
    /* [acct2-bro] 2026-11-12 rn60a: a skin draw's own tint. With skin_tint not all 0, a draw taken as the soldiers'
     * skin (noise_swatch, above) has its base texture also multiplied by it (red, green, blue). The game's pixel
     * shader D2B5785887F9C326 (a soldier's simpler body: the model of three surfaces the game draws from some way
     * off) multiplies its color map by a color compiled into it (c255: 1.11383 1.115 1.04475) and has no sheen and
     * no highlights; it is drawn as the skin with every extra off and this. 0 0 0 (memset draws): as before.
     * NGL_VK_SKIN_TINT tells a caller that this header has the field. */
#define NGL_VK_SKIN_TINT 1
    float skin_tint[3];
    /* [acct2-bro] 2026-11-13 rn69a: the faces the game's own state drops for this draw (its cull mode):
     * NGL_VK_CULL_NONE (0; memset draws: drawn from both sides, as before), NGL_VK_CULL_CW the faces that wind
     * clockwise on the screen (D3DCULL_CW), NGL_VK_CULL_CCW the others (D3DCULL_CCW, the usual back faces). For
     * opaque draws (alpha NGL_VK_ALPHA_NONE or NGL_VK_ALPHA_TEST) only; a blended draw is drawn from both sides as
     * before. NGL_VK_CULL tells a caller that this header has the field. */
#define NGL_VK_CULL 1
    uint32_t cull;
    /* [acct2-bro] 2026-11-13 rn86a: Call of Duty 3's water (its pixel shader 99861CE203379D5B: the island's sea and
     * puddles, and Saint-Lo's, Hostage's, Laison's, The Mace's water). With cod3_water 1 on a draw that is drawn as
     * Call of Duty 2's water (water_cube a cube, the base texture a 2D texture, none of the kinds that rules out),
     * the base texture is the water's ripple normal map, not a height map (x in its alpha, y in its green, as the
     * bumped world's), and the draw keeps its shading and lightmap (NGL_VK_SHADE_LIGHTMAP: lit as the world is).
     * Per pixel, with uv its texture coordinates and e the unit way from the eye to the pixel (the mesh's own space):
     *   - the map is read twice, at uv x cod3_water_ripple[k][0] + (cod3_water_ripple[k][1], cod3_water_ripple[k][2])
     *     for k 0 and 1 (the caller moves the offsets with the time), each read's x and y 2t - 1, and the normal is
     *     n = normalize(the corner's normal + (the two x's added, the two y's added, 0) x cod3_water_bump);
     *   - the light is the draw's own at n (its lightmap's, as the world's); m = e mirrored about n;
     *   - f = cod3_water_fresnel[0] + cod3_water_fresnel[1] x (1 - |e . n|)^cod3_water_fresnel[2], held to 0..1;
     *   - the sky is the cube at m (read at its x, z, y, as the gun metal's), its level of detail biased by
     *     cod3_water_cube_bias;
     *   - color = cod3_water_color x the light x (1 - f) + (the sky x f + max(m . the first light's way, 0) ^
     *     cod3_water_power x the first light's color x how much of the sun reaches) x cod3_water_reflection,
     *     the sun's reach as the world's (the lightmap's alpha x the sun's shadow);
     *   - alpha = 1 - (1 - cod3_water_opacity) x f, the game's form (nearly opaque looking down, the opacity at a
     *     grazing look; [acct2-bro] 2026-11-13 rn86e); a negative cod3_water_opacity o asks for |o| + (1 - |o|) x f
     *     instead (rn86a's form, for a debug comparison).
     * cod3_water 0 (memset draws): Call of Duty 2's water, as before. NGL_VK_COD3_WATER tells a caller that this
     * header has the fields. */
#define NGL_VK_COD3_WATER 1
    uint32_t cod3_water;
    float cod3_water_ripple[2][3];
    float cod3_water_bump;
    float cod3_water_color[3];
    float cod3_water_reflection[3];
    float cod3_water_opacity;
    float cod3_water_fresnel[3];
    float cod3_water_power;
    float cod3_water_cube_bias;
    /* [acct2-bro] 2026-11-15 rn99a: Call of Duty 3's K98 shader (its pixel shader BDA4BB849BDF0C39: the Kar98k, the
     * BAR's wood). With k98 1 on a vehicle_bumped draw (see there; vehicle_normal_scale 1, vehicle_specular_power
     * the shader's power), with E the unit way to the eye's own place and N the bent normal:
     *   - the base texture is multiplied by mix(k98_tint, 1, s), s = t x t x (3 - 2t), t = clamp((N . E - 0.29) x
     *     -4.1841, 0, 1) (the shader's literals): k98_tint where the surface faces the eye, 1 seen edge-on;
     *   - the specular map is multiplied by k98_specular (red, green, blue) before it scales the highlights;
     *   - the light (the rows, the first light's and the point lights' N.L) and the highlights are multiplied by
     *     k98_light_scale, and the light isn't held to 1 for a HELD draw (the shader doesn't hold it).
     * Needs a device that binds six descriptor sets (as vehicle_bumped). k98 0 (memset draws): as before.
     * NGL_VK_K98 tells a caller that this header has the fields. */
#define NGL_VK_K98 1
    uint32_t k98;
    float k98_tint[3];
    float k98_specular[3];
    float k98_light_scale;
    /* [rexglue-native stlo 2026-11-16] with blend NGL_VK_BLEND_DECAL (below): how the draw's pixels use its texture's alpha
     * (NGL_VK_ALPHA_OPAQUE or NGL_VK_ALPHA_TEST), as an opaque draw's `alpha` says. 0 (memset draws): opaque. */
    uint32_t decal_alpha;
    /* [acct2-bro] 2026-11-21 rn101: the normal map's frame on a bumped draw with the nine irradiance rows
     * (irradiance_rows 9), as Call of Duty 3's per-pixel model shaders build it. 0 (memset draws): the two
     * cotangents from the screen slopes, as before (along the slopes of u and of v). 1: the game's (its pixel
     * shader CDBAC6026B525050's instructions 28-52 and its kin; the guns' metal and the K98 the same way from the
     * corners' tangent): T along dP/du (the coordinates' slopes' determinant's sign keeps it along rising u),
     * made square to the normal, and B = T x N, both of unit length, in the mesh's own space (where the game's
     * shaders work). Where the coordinates aren't mirrored B runs along falling v, so the map's green bends the
     * other way from the cotangent pair's. NGL_VK_GAME_BUMP_FRAME tells a caller that this header has the
     * field. */
#define NGL_VK_GAME_BUMP_FRAME 1
    uint32_t game_bump_frame;
    /* [acct2-bro] 2026-11-21 rn102: a metal_cube draw's reflection read with the gradients Call of Duty 3's metal
     * shaders set (CFC45995D1294CCE's instructions 12-15 and 58-90, read whole; 687855C9BA600FC3, 5CA91BD2CD3CBA09,
     * 565BDF8642BC64BC, D680A2FF7F96DC2E and CC31EB0C3D04DBEF the same). 0 (memset draws): metal_cube_blur's shape
     * as before. 1 (with metal_cube_blur above 0): with d the way the cube is read at (R.x, R.z, R.y),
     * L = sqrt(d.y^2 + d.z^2), A = (0, -d.z, d.y) / L and B = (L, -d.x d.y / L, -d.x d.z / L) (both square to d),
     * the horizontal gradient is (du/dx, dv/dx, 0) + s metal_cube_blur A and the vertical (du/dy, dv/dy, 0) +
     * t metal_cube_blur B, u and v the base coordinates, s and t the signs of A and B against those slopes.
     * [acct2-bro] 2026-11-21 rn104: 1 reads the cube at d over its longest part (the direction the emulator
     * makes of the game's face coordinates, so the gradients span what they span there), s and t +1 where the
     * dot is 0 (the game's sgt - sgt of it plus 1e-16).
     * NGL_VK_METAL_CUBE_GAME_GRADIENTS tells a caller that this header has the field. */
#define NGL_VK_METAL_CUBE_GAME_GRADIENTS 1
    uint32_t metal_cube_game_gradients;
    /* [acct2-bro] 2026-11-22 rn111: a shiny draw's strength and tint (env_texture above, without a normal map), as
     * Call of Duty 3's B0D2C2278FE3586C has them (the bullets on a belt, the shotgun's shells; its last lines read):
     *   color = (light x base + env_strength x environment x mask) x env_tint
     * env_strength 0 (memset draws): the environment times the mask added as it is and nothing tinted, as before.
     * Above 0, env_tint is used as given (set it to 1 1 1 for none). Only on draws with env_texture and no
     * normal_map, blend_texture or lightmap that are none of the kinds with numbers of their own in the slot (the
     * fabric's, the glass, the waters, the lookups, the light grid, the detail map); the two ride in the draw's
     * slot (its last vec4), which such a draw then always has. NGL_VK_ENV_STRENGTH tells a caller that this header
     * has them. */
#define NGL_VK_ENV_STRENGTH 1
    float env_strength;
    float env_tint[3];
    /* [acct2-bro] 2026-11-22 rn115a: an alpha-tested draw's own test (alpha NGL_VK_ALPHA_TEST): its pixels are drawn
     * where the texture's alpha is at or above alpha_cut (0 to 1; k / 255 keeps the texels of k and up, the test of
     * the games' shaders), in the picture and in the sun's shadow map alike. Call of Duty 3's SpeedTree leaves cut
     * each level so (84 of 255 fully in, up to 255 as a level fades out for the next). 0 (memset draws): above one
     * half, as before. Taken on draws with fewer than four lights only (not lit, or extra_light_count under 3: it
     * rides in the fourth light's place in the push constants); with four, above one half. NGL_VK_ALPHA_CUT tells a
     * caller that this header has the field. */
#define NGL_VK_ALPHA_CUT 1
    float alpha_cut;
    /* [acct2-bro] 2026-11-22 SP lane, defect E: the multiplayer scopes' tinted glass (the Springfield's and the scoped
     * Kar98k's lens: Call of Duty 3's pixel shader D464FD2ECA69C5E4, effect "standard_12", over its vertex shader
     * 136BEC0F23AFBC5A, which lights it). A draw of rn40's glass (lens_cube a cube, a color map, lit 1, shading
     * NGL_VK_SHADE_LIGHT, no normal map, environment map or second texture) with lens_opaque 2 is drawn so:
     *   light = the irradiance rows + lens_sun_color x N.L + the nearby point lights (as the glass's, unshadowed)
     *   highlights = of power lens_power from that sun and the nearby point lights (as the glass's)
     *   color = (the color map x lens_color_scale x light
     *            + the tint map x lens_tint x (the cube x lens_reflection + highlights)) x lens_out_scale,
     *   alpha = the color map's alpha x lens_color_scale (at most 1);
     * the cube along the eye's reflection about the normal plus lens_cube_bias, as the glass's. lens_tint_map is the
     * tint map (a 2D texture from ngl_vk_texture, read at the color map's coordinates; 0: white). lens_shadow_floor
     * and lens_shadow_fade are not read for it, nor lens_show. The shader's numbers: lens_color_scale c252.x (1.519),
     * lens_tint c255.xyz (0.161504 0.291734 0.392), lens_reflection c255.w (4), lens_out_scale c254.zyx (0.42
     * 0.410837 0.4053); the vertex shader's power c255.z (200). Blended or not as the draw's alpha and blend say (the
 * scopes': NGL_VK_BLEND_PREMULTIPLIED, below). Where the
     * device binds fewer than six descriptor sets, as before (not the glass). lens_opaque 0 or 1 (memset draws): as
     * before. NGL_VK_LENS_TINTED tells a caller that this header has the fields. */
#define NGL_VK_LENS_TINTED 1
    uint32_t lens_tint_map;
    float lens_color_scale;
    float lens_out_scale[3];
    /* [acct2-bro] 2026-11-22 Camo lane (CAMO-PACK-PLAN.md: the player's own camo pack on the first-person guns): an
     * opaque draw (alpha NGL_VK_ALPHA_OPAQUE) with camo_texture set (a 2D texture from ngl_vk_texture or
     * ngl_vk_texture_levels) is drawn as before and then once more by the camo pass (src/ngl_vk.c draw_camo, its own
     * pipeline; nothing else's is changed): what the draw left is multiplied by mix(1, the camo's color / its mean
     * color, strength), so the gun keeps its own light, highlights and shadow and takes the pattern's colors. The
     * camo is read at the base texture's coordinates x scale + (offset u, offset v), wrapped. camo_params: scale
     * (above 0, at most 64), offset u, offset v, strength (0 to 1), the mean red, green and blue (0 to 1), unused.
     * Drawn where its pipeline was made (and its multisampled twin with MSAA), else not at all. camo_texture 0
     * (memset draws): as before, nothing more is drawn. NGL_VK_CAMO tells a caller that this header has the fields
     * and ngl_vk_camo_count. */
#define NGL_VK_CAMO 1
    uint32_t camo_texture;
    float camo_params[8];
    /* [acct2-bro] 2026-11-28 proven1128: two marks a port may set on its world's draws, read only while the frame's
     * matching choice below is on (ngl_vk_set_far_fade, ngl_vk_set_world_depth_floor); 0 (memset draws, and every
     * draw of a port that never makes those choices): as before. far_fade 1: dissolved before the far plane.
     * world_band 1: drawn through a viewport whose depth starts at the world's floor. NGL_VK_PROVEN1128 tells a
     * caller that this header has the fields and the calls below. */
#define NGL_VK_PROVEN1128 1
    uint32_t far_fade;
    uint32_t world_band;
    /* [acct2-bro] 2026-11-28 bro1128 F5: the draw's own texture filter for its base texture and the 2D textures in
     * sets 1 and 2 (the lightmap, the second and the third texture): NGL_VK_FILTER_POINT (the nearest texel of the
     * nearest level: Direct3D's POINT / POINT / POINT) or NGL_VK_FILTER_BILINEAR (linear inside the nearest level:
     * LINEAR / LINEAR / POINT, Big Red One's nglSetTextureAddressMode flag 2, which every mesh class and the particles
     * set). Any other value (0, memset draws): as before (linear between levels, or the anisotropic sampler). Not
     * while ngl_vk_set_anisotropy's sampler is in use (the player's choice stays), not for cubes. The tags keep a draw
     * that never set the field (left uninitialized) from being read as filtered. NGL_VK_DRAW_FILTER: the field. */
#define NGL_VK_DRAW_FILTER 1
#define NGL_VK_FILTER_POINT 0x464C0001u
#define NGL_VK_FILTER_BILINEAR 0x464C0002u
    uint32_t filter;
    /* [acct2-bro] 2026-11-28 bro1128 F4: with decal_slope_set NGL_VK_DECAL_SLOPE_SET, an NGL_VK_BLEND_DECAL,
     * _DECAL_ALPHA or _DECAL_DEPTH draw's slope factor is decal_slope instead of ngl_vk_set_decal_depth_bias's (the
     * constant stays that one's). Any other decal_slope_set (0, memset draws): as before. */
#define NGL_VK_DRAW_DECAL_SLOPE 1
#define NGL_VK_DECAL_SLOPE_SET 0x44530001u
    uint32_t decal_slope_set;
    float decal_slope;
    /* [acct2-bro] 2026-11-28 rz-on-popv: decal_slope is in the caller's depth convention, as
     * ngl_vk_set_decal_depth_bias's (rz): toward the eye negative in standard Z, positive with
     * ngl_vk_set_reversed_depth(1). ngl_vk hands both to vkCmdSetDepthBias as given (no flip inside), so the constant
     * and a draw's own slope always meet in one convention. */
    /* [acct2-bro] 2026-11-28 bro1128 F3: an alpha test on a blended draw's final alpha (the texture's times the
     * corners', as the NV2A tests its combiners' output; ALPHA_TEST draws test the texture's alone, alpha_cut): with
     * fewer than four lights, final_cut NGL_VK_FINAL_CUT | k (k 1 to 255) keeps the pixels whose final alpha is k / 255
     * or more (Direct3D's ALPHAFUNC GREATER with ALPHAREF k - 1). It rides where alpha_cut rides (as minus the cut), so
     * alpha_cut isn't read then. Any other value (0, memset draws): no such test. */
#define NGL_VK_FINAL_ALPHA_CUT 1
#define NGL_VK_FINAL_CUT 0x46430000u
    uint32_t final_cut;
    /* [acct2-bro] 2026-11-29 audit C11: how the draw's 2D textures are read past their edges, as the game's own
     * sampler states say (Direct3D's AddressU/V). address: NGL_VK_ADDRESS_TAG in its top 16 bits, then two bits for
     * each texture field at its NGL_VK_ADDRESS_AT_* shift, one of NGL_VK_ADDRESS_*:
     *   AS_BEFORE (0): the sampler clamps at the edge and mesh.frag repeats the coordinates past it, as before;
     *   WRAP (1): repeated, the edge texels blended with the other side's as Direct3D's WRAP blends them (a repeating
     *     sampler; mesh.frag's repeat then changes nothing);
     *   CLAMP (2): the edge texels past the edge (CLAMP); the base texture only, any other field as before;
     *   BORDER (3): transparent black past the edge (BORDER, border color 0, so an alpha test cuts it away); the base
     *     texture only, any other field as before.
     * A field's code counts for the set it fills (sets 0 to 2: the base texture, then the second texture, the
     * environment map, the normal map or the lightmap, then the third, the mask or the specular map). Any other
     * address (0, memset draws, left uninitialized): every field as before. Cubes are never changed. A draw with its
     * own filter (NGL_VK_FILTER_*) keeps the filter's sets. */
#define NGL_VK_DRAW_ADDRESS 1
#define NGL_VK_ADDRESS_TAG 0xADD50000u
#define NGL_VK_ADDRESS_AS_BEFORE 0u
#define NGL_VK_ADDRESS_WRAP 1u
#define NGL_VK_ADDRESS_CLAMP 2u
#define NGL_VK_ADDRESS_BORDER 3u
#define NGL_VK_ADDRESS_AT_TEXTURE 0
#define NGL_VK_ADDRESS_AT_BLEND_TEXTURE 2
#define NGL_VK_ADDRESS_AT_LIGHTMAP 4
#define NGL_VK_ADDRESS_AT_ENV_TEXTURE 6
#define NGL_VK_ADDRESS_AT_NORMAL_MAP 8
#define NGL_VK_ADDRESS_AT_BLEND_LIGHT 10
#define NGL_VK_ADDRESS_AT_ENV_MASK 12
#define NGL_VK_ADDRESS_AT_SPECULAR_MAP 14
    uint32_t address;
};
/* [acct2-bro] 2026-11-22 Camo lane: how many camo passes have been drawn since ngl_vk started (for logs and tests) */
uint32_t ngl_vk_camo_count(void);
/* [acct2-bro] 2026-11-28 proven1128: four choices for the frames to come, each 0 until a port makes it, and 0 is
 * exactly the picture before them (so the other games, which never call these, draw as before).
 *  - ngl_vk_set_sun_shadow_fade(share): the sun's shadow fades out over the outer `share` of each map's half width
 *    (by the map's own coordinates: q = the larger of |x| and |y| in the map's clip space, the shadow taken by
 *    saturate((1 - q) / share)); 0 to 0.5, 0: it ends at the map's edge, as before. Read when the maps are set.
 *  - ngl_vk_set_far_fade(far_depth, band): the draws marked far_fade are dissolved by a fixed 4 x 4 pattern of the
 *    target's pixels (no frame or time in it) over the last `band` units of view depth (clip w) before far_depth: a
 *    pixel is kept where saturate((far_depth - depth) / band) is above its pattern step, so at far_depth nothing is
 *    left, as the far plane's cut leaves nothing past it. far_depth 0 (or band 0): none.
 *  - ngl_vk_set_msaa_layers(on): with MSAA, the blended draws with corner_alpha 1 and NGL_VK_BLEND_ALPHA (a world's
 *    second layer mixed in by its corners) are drawn inside the multisampled first half, in the list's order, so each
 *    of their samples meets its first layer's sample at the same place (as one pass of the game's mixes); without
 *    MSAA, or without their pipeline, in the blended half as before. ngl_vk_msaa_layer_count: such draws drawn so in
 *    the last frame.
 *  - ngl_vk_set_world_depth_floor(depth_floor): the draws marked world_band are drawn through the meshes' viewport
 *    with its depth from depth_floor to 1 instead of 0 to 1 (depth = depth_floor + (1 - depth_floor) x z / w, the clip
 *    planes unchanged), so such a world leaves [0, depth_floor) to the scenes squeezed in front of it; 0 to 0.25,
 *    0: none. */
void ngl_vk_set_sun_shadow_fade(float share);
void ngl_vk_set_far_fade(float far_depth, float band);
void ngl_vk_set_msaa_layers(int on);
uint32_t ngl_vk_msaa_layer_count(void);
void ngl_vk_set_world_depth_floor(float depth_floor);
/* [acct2-bro] 2026-11-13 rn69a: ngl_vk_mesh_draw's cull */
enum {
    NGL_VK_CULL_NONE = 0,
    NGL_VK_CULL_CW = 1,
    NGL_VK_CULL_CCW = 2,
};

/* How a blended mesh draw goes onto what's behind it. */
enum {
    NGL_VK_BLEND_ALPHA,         /* by its alpha: color x alpha + behind x (1 - alpha) */
    NGL_VK_BLEND_ADD,           /* added: behind + color x alpha */
    NGL_VK_BLEND_SUBTRACT,      /* taken away: behind - color x alpha */
    NGL_VK_BLEND_MULTIPLY,      /* [waw-decomp] 2026-11-10: multiplied: behind x color + behind x (1 - alpha), so
                                 * behind x lerp(1, color, alpha) when the color is already times its alpha (decals);
                                 * pulled a little toward the eye (depth bias -1, no slope part) to stay on its surface;
                                 * [rexglue-native thread2] 2026-11-24 rz: +1 with ngl_vk_set_reversed_depth(1) */
};

/* The meshes the next ngl_vk_draw_quads draws first, depth-tested, under the quads (the list is copied; at most 16384
 * a frame). */
void ngl_vk_set_meshes(const struct ngl_vk_mesh_draw *draws, uint32_t count);

/* The sun's shadow for the next ngl_vk_draw_quads (one frame): light_view_projection takes world space to the light's
 * clip space (Direct3D row vectors, orthographic: x and y -1 to 1 across the map, z 0 nearest the sun to 1), and
 * camera_view_projection is the view_projection of the draws marked sun_shadowed. The shadow casters are drawn into a
 * 2048 x 2048 depth map first. Null for no shadow this frame (sun_shadowed draws are then lit as before). */
void ngl_vk_set_sun_shadow(const float light_view_projection[16], const float camera_view_projection[16]);

/* [rexglue-native thread2] 2026-11-24 split: the sun's shadow for each split-screen view, for the next
 * ngl_vk_draw_quads (one frame). count maps (0 to NGL_VK_SUN_SHADOWS; more are cut to NGL_VK_SUN_SHADOWS), map i
 * through light_view_projection[i] for the draws whose view_projection is camera_view_projection[i] (each as
 * ngl_vk_set_sun_shadow's pair). Each map is its own 2048 x 2048 depth map; a draw picks its map by its shadow_caster
 * and sun_shadowed numbers (ngl_vk_mesh_draw: n is map n - 1). A map whose camera can't be inverted is not set (its
 * draws are lit as with no shadow); the others still are. count 0 or a null array: no shadow this frame.
 * ngl_vk_set_sun_shadow(light, camera) is exactly this with count 1 and that pair as map 0 (either null: count 0).
 * The maps past the ones set cost nothing per frame. */
#define NGL_VK_SUN_SHADOWS 4
#define NGL_VK_SET_SUN_SHADOWS 1   /* [rexglue-native thread2] 2026-11-24: ngl_vk_set_sun_shadows is here (feature test) */
void ngl_vk_set_sun_shadows(uint32_t count, const float light_view_projection[][16],
                            const float camera_view_projection[][16]);

/* Depth of field and blur for the next ngl_vk_draw_quads (one frame; Call of Duty 3's: aiming down the sights, and
 * the whole world blurred behind its menus): after the meshes and before the quads, the picture is mixed with a
 * blurred copy of itself (a quarter of its size, blurred) by the opaque meshes' depth (their clip-space z, 0 near to
 * 1 far): not at all nearer than near_depth, fully from far_depth on, in between by how far along it is, and at least
 * by blanket (0 to 1) everywhere; never where the depth is under keep_depth (a scene drawn in front of the world,
 * squeezed into its nearest depths, stays sharp). With a blanket the blur is wider (two rounds). Only in a frame with
 * meshes. near_depth and far_depth above 1: no depth of field, the blanket alone. [rexglue-native thread2]
 * 2026-11-24 rz: with ngl_vk_set_reversed_depth(1) every depth here is 1 near to 0 far, "under" means nearer (larger)
 * and "no depth of field" is near_depth below 0. */
void ngl_vk_set_depth_of_field(float near_depth, float far_depth, float keep_depth, float blanket);
/* [rexglue-native thread2] 2026-11-24: the menus' blur in split screen. Call of Duty 3's post effect 10 blurs only the
 * view being drawn, one call per view (cod3mp FUN_821627b0: the view's rectangle at [0x82A8C134] + 0x380). Up to
 * NGL_VK_BLANKET_RECTS rectangles, each x0, y0, x1, y1 as fractions of the 16:9 screen (0 to 1 from the top-left), with
 * its own blanket (0 to 1) and darkening of the blurred picture (dims, 1 none; 0 counts as 1). Needs
 * ngl_vk_set_depth_of_field the same frame (its depths and keep depth are used; its blanket is for the whole picture).
 * count 0: none. Kept for one frame, as the depth of field. */
#define NGL_VK_BLANKET_RECTS 4
void ngl_vk_set_blanket_rects(uint32_t count, const float rects[][4], const float amounts[], const float dims[]);

/* [acct2-bro] 2026-11-13 rn64a: the same for one frame, mixed in two bands as Call of Duty 3's own shader does it
 * (its pixel shader 257C1107399A3162): the picture stays sharp between near_depth and far_depth and is blurred
 * outside them, by scale times how far the depth lies outside (so all of it from 1 / scale of the depth range on);
 * where the depth is under front_depth the amount is front_amount (0 to 1) instead. keep_depth and blanket as above.
 * scale must be above 0. The blurred copy is that game's as well then (rn64c): the quarter-size picture blurred once
 * with 13 taps (the texels where |x| + |y| <= 2, weighted exp(-(x^2 + y^2) / 2) over their sum), unless a blanket
 * asks for the wider blur. NGL_VK_DOF_BANDS says the header has it. */
#define NGL_VK_DOF_BANDS 1
void ngl_vk_set_depth_of_field_bands(float near_depth, float far_depth, float keep_depth, float blanket, float scale,
                                     float front_depth, float front_amount);

/* A color tint for the next ngl_vk_draw_quads (one frame; Call of Duty 3's post effect 1): after the meshes and the depth
 * of field, before the quads, each pixel moves toward its brightness (its red, green and blue times weights, summed)
 * times color, by amount; not where the opaque depth is under keep_depth (as ngl_vk_set_depth_of_field). Only in a
 * frame with meshes. */
void ngl_vk_set_tint(float amount, const float weights[3], const float color[3], float keep_depth);

/* A color look-up for the next ngl_vk_draw_quads (one frame; Call of Duty 3's post effect 3, shader_8B289D78B550EBBD):
 * in the tint's pass, after the brightness, each pixel's red and green taken from the table texture at (red, green)
 * and its blue at (blue, red), alpha kept; not where the opaque depth is under keep_depth (as ngl_vk_set_tint).
 * table: from ngl_vk_texture. Only in a frame with meshes. */
void ngl_vk_set_color_lookup(uint32_t table, float keep_depth);

/* A brightness for the next ngl_vk_draw_quads (one frame; Call of Duty 3's post effect 2, its pixel shader
 * shader_377AC015A488B262: (color x brightness) to the power, alpha kept), in the tint's pass, after the tint; not where
 * the opaque depth is under keep_depth (as ngl_vk_set_tint). Only in a frame with meshes. */
void ngl_vk_set_brightness(float brightness, float power, float keep_depth);

/* [waw-decomp] 2026-11-11: a film tweak for the next ngl_vk_draw_quads (one frame; Call of Duty 4's and World at War's
 * film, their PC copies' postfx_color.hlsl): in the tint's pass, in place of the tint, the brightness and the color
 * look-up, each pixel's brightness lum (its red, green and blue times 0.299, 0.587 and 0.114, summed) gives
 * bias + (base + delta x lum) x (color x bias[3] + lum) for red, green and blue, alpha kept; not where the opaque
 * depth is under keep_depth (as ngl_vk_set_tint). bias, base and delta are the game's colorBias, colorTintBase and
 * colorTintDelta as they are. Only in a frame with meshes. */
void ngl_vk_set_film_tweak(const float bias[4], const float base[3], const float delta[3], float keep_depth);

/* The color the 3D picture starts from, red, green and blue from 0 to 1 (a scene's clear color), for the frames drawn
 * after this; black until set. */
void ngl_vk_set_clear_color(const float rgb[3]);

/* A motion blur for the next ngl_vk_draw_quads (one frame; Call of Duty 3's post effect 4, its pixel shader
 * shader_1A3598F9A2CE3A59: this frame x (1 - amount) + the last frame's picture x amount). [rexglue-native] 2026-11-10
 * rn41g: a draw of its own with the tint's pipeline after the tint's, over the whole 3D, the scenes in front included
 * (the game's concussion blurs its gun), before post effect 7; keep_depth: the tint pass's (as ngl_vk_set_tint's). The
 * last frame's picture is the whole one, quads included, kept after them (the game's compass trails in a concussion),
 * and only in frames with a motion blur, so the first frame of one blends nothing. Only in a frame with meshes. */
void ngl_vk_set_motion_blur(float amount, float keep_depth);

/* [rexglue-native] 2026-11-11 rn47g: Call of Duty 3's post effect 4 as the game draws it, for the next
 * ngl_vk_draw_quads (one frame; in place of ngl_vk_set_motion_blur, which blends the last finished frame instead): an
 * afterimage that streams outward. ngl_vk keeps a picture of its own for it, from one call's frame to the next's,
 * however many frames lie between (the game's kept picture is as old; the very first time it starts as this frame's).
 * Two draws with the tint's pipeline after the tint's and the sky glow, before post effect 7 and the quads, over the
 * whole 3D, the scenes in front included, as the game's pixel shader does it (ps_3_0, out = fac1 x Diffuse_Map + fac2
 * x Diffuse2_Map with fac1 = (1 - share) and fac2 = share):
 *   kept  = (1 - share) x the picture so far + share x kept, both read `inset` of the picture's width and height in
 *           from every edge (so the kept picture grows outward a little each frame);
 *   shown = (1 - share) x the picture so far + share x kept.
 * keep_depth: the tint pass's (as ngl_vk_set_tint's; the afterimage itself keeps nothing out). share 0 or less: none.
 * Only in a frame with meshes. A caller that never calls this gets what it got before. */
void ngl_vk_set_afterimage(float share, float inset, float keep_depth);

/* [rexglue-native] 2026-11-11 rn48b: the afterimage's kept picture (ngl_vk_set_afterimage) at a quarter of the picture's width and height
 * (on), as Call of Duty 3 keeps it (320 x 180 for its 1280 x 720): the first draw's picture shrunk to that and
 * stretched back, both filtered (rn48c), so its trails are as soft as the game's; or at full size (off, the default,
 * as before). Stays as set until changed. */
void ngl_vk_set_afterimage_small(int on);

/* [rexglue-native] 2026-11-11 rn47i: for the next ngl_vk_draw_quads (one frame): its first vertex_count vertices (whole
 * triangles; any number at or above the quads' count: all of them) are drawn before the afterimage's and post effect
 * 7's draws instead of after them, in a frame that has one of the two (in any other frame this changes nothing). Call
 * of Duty 3 asks for its post effects after it has drawn everything its list holds, the HUD included (rn47h: no draw
 * of the game's follows them), so a concussion smears and doubles its compass and crosshair, and its hurt screen's
 * dark red lies under the concussion's gray, not over it. The rest of the quads are drawn after, as before. */
void ngl_vk_set_quads_under_effects(uint32_t vertex_count);

/* [rexglue-native] 2026-11-11 rn47n: the last finished frame as a quad's texture. Call of Duty 3 draws its screen
 * back over itself in a concussion: a whole-screen quad whose texture is the screen buffer shown last (its two screen
 * textures take turns), a little to the side, blended by a share that fades: an echo of the last picture, HUD and
 * all, fed back frame after frame. ngl_vk_keep_last_frame() asks that this frame's finished picture (the quads
 * included) be kept for the next frame, and returns 1 when the last frame's is held now: then a quad of the next
 * ngl_vk_draw_quads may name NGL_VK_LAST_FRAME as its texture (the whole target, 0..1 across it; alpha taken as its
 * `textured` says). When it returns 0 (the frame before was not kept) such a quad would get the frame's picture
 * instead: leave it out. One frame; a caller that never calls this gets what it got before. */
#define NGL_VK_LAST_FRAME 0xFFFFFFFFu
int ngl_vk_keep_last_frame(void);

/* [rexglue-native] 2026-11-11 rn47o: this frame's picture so far as a quad's texture: a quad of ngl_vk_draw_quads that
 * names NGL_VK_THIS_FRAME is drawn with the target as it stands when the quad's turn comes (the 3D, the post effects
 * and the quads before it), the whole target, 0..1 across it. Call of Duty 3's concussion quad is this, not the last
 * frame (rn47n): the game copies its screen into a texture at the end of every scene and the quad, in a later scene
 * of the same frame, reads that copy. ngl_vk copies the target for it when it meets the quad (one copy a run of such
 * quads). Only in a frame with meshes; in any other frame the quad gets the frame's picture, as an unknown number
 * does. */
#define NGL_VK_THIS_FRAME 0xFFFFFFFEu

/* [rexglue-native] 2026-11-10 rn41b: the blur, grain and gray of a concussion for the next ngl_vk_draw_quads (one
 * frame; Call of Duty 3's post effect 7, drawn by the game as two passes over its screen copy after its other post
 * effects: pixel shaders 470878A4FB9D8A6F and D7B45AAE96CFCD55), a draw of its own with the tint's pipeline after the
 * motion blur's, over the whole 3D, the scenes in front included (the game's concussion blurs its gun; its crosshair
 * stays sharp, so the quads come after). First: five
 * taps of the picture at hashed places up to first[0] / 2 apart (in picture widths and heights), each mixed with a
 * hashed grain by first[1], averaged, then moved by first[2] toward the brightness of (that x scale) times gray;
 * first[3] is its time (the hashes' seed). Then that mixed with itself at a place moved by move (wrapped), by
 * moved_share. keep_depth: the tint pass's (as ngl_vk_set_tint's; post effect 7 itself keeps nothing out). scale 0:
 * none. Only in a frame with meshes and the tint pass. */
void ngl_vk_set_film(const float first[4], const float gray[3], float scale, const float move[2], float moved_share,
                     float keep_depth);

/* [rexglue-native] 2026-11-10: the sky's glow for the next ngl_vk_draw_quads (one frame; Call of Duty 3 draws it every
 * frame after its tint: its sky bleeds light over the roofs and trees before it). The picture where nothing is drawn
 * (the opaque depth at its far end) shrunk to 256 x 256 with everything else black, blurred `passes` times (at most
 * 8; pass k: the mean of four taps times gain, the taps in a plus k x tap of the small target's pixels from the
 * middle), then added over the game's screen times strength; after the tint's draw, before the motion blur, post
 * effect 7 and the quads. lean (0..1) moves each blur's taps from the plus onto the line from the pixel to `toward`
 * (a point in the screen's 0..1, x across, y down; it may lie outside): 0, 1, 4 and 8 times k x tap / 256 of the way
 * there (the game's shafts of light toward the sun). tap 0: no blur (the sky alone, softened by its small size).
 * strength 0 or less: none. Only in a frame with meshes. */
void ngl_vk_set_glow(float tap, float gain, uint32_t passes, float strength, float lean, const float toward[2]);

/* [cod2-native] 2026-11-24: the IW engine's bloom (Call of Duty 2's r_glow; World at War and Call of Duty 4 have the
 * same passes) for the next ngl_vk_draw_quads (one frame), drawn where ngl_vk_set_glow's sky glow is and in its place
 * (it uses the sky glow's two small targets and its adding; a frame has one or the other). As the game draws it:
 * glow_setup (the picture shrunk into a small target, each tap kept where its brightness reaches setup[0], as
 * 1 + (rgb - 1) x setup[1], where something is drawn, the four averaged, then drawn toward their grey by setup[3]),
 * then `blurs` passes of filter_symmetric (at most 4; pass k: taps[32k .. 32k + 31], eight tap pairs as the game's
 * pixel constants c8-c15 hold them: x, y their place in the small target's 0..1, z unused, w the weight, each pair
 * at plus and minus its place; weight 0: none), then glow_apply_bloom: the last blur added over the game's screen
 * times intensity. intensity 0 or less: none. Only in a frame with meshes.
 * sky_bleed (g4): glow_apply_sky_bleed's strength: the screen drawn toward the sky's color where the blurred sky share
 * reaches it, by saturate(2 x share) x sky_bleed (the sky color here is the picture's own sky, blurred by the same
 * passes, not the game's sky cube); 0: none. Either may be 0. */
void ngl_vk_set_bloom(const float setup[4], const float *taps, uint32_t blurs, float intensity, float sky_bleed);

/* [rexglue-native-fx] 2026-11-11 fx1: Call of Duty 3's heat haze (its "cdheathaze": the picture shimmers over fires,
 * engines and gun barrels). A blended mesh draw (NGL_VK_ALPHA_BLEND, effect_layer 1) whose `blend` is
 * NGL_VK_BLEND_HEAT_MASK is drawn into the effect layer's heat mask instead of the picture (built up as "over" builds
 * alpha; left out where there is no effect layer); the screen warp then shows where that mask lies. Kept apart from the
 * NGL_VK_BLEND_* list's numbers. */
#define NGL_VK_BLEND_HEAT_MASK 16u                          /* [rexglue-native-fx] 2026-11-11 fx1 */
/* [rexglue-native stlo 2026-11-16] Call of Duty 3's scene decal list (scene +0x34C: the surfaces that lie on others, as
 * Saint-Lo's papers on a crate and the barbed wire along its hedges). A blended mesh draw (NGL_VK_ALPHA_BLEND) whose
 * `blend` is NGL_VK_BLEND_DECAL is drawn in the blended part in the order given, as the game's scene render draws
 * that list: not blended (cut out where decal_alpha is NGL_VK_ALPHA_TEST), not writing depth, pulled toward the eye
 * (the decal depth bias, NGL_VK_DECAL_DEPTH_BIAS below), writing red, green and blue only. Kept apart from the
 * NGL_VK_BLEND_* list's numbers. */
#define NGL_VK_BLEND_DECAL 17u
/* [rexglue-native stlo 2026-11-16] A blended mesh draw whose `blend` is NGL_VK_BLEND_DECAL_ALPHA is blended as NGL_VK_BLEND_ALPHA, red,
 * green and blue only, not writing depth and pulled toward the eye as NGL_VK_BLEND_DECAL: the scene decal list's
 * blended surfaces (SRC_ALPHA / 1-SRC_ALPHA at their game draws: wall blasts, scorch marks, craters), which lie on
 * another surface. Without its pipeline, as NGL_VK_BLEND_ALPHA. */
#define NGL_VK_BLEND_DECAL_ALPHA 18u
/* [rexglue-native stlo 2026-11-17] A blended mesh draw whose `blend` is NGL_VK_BLEND_DECAL_DEPTH is drawn as NGL_VK_BLEND_DECAL (in
 * the blended part in the order given, not blended, cut out where decal_alpha is NGL_VK_ALPHA_TEST, red, green and blue
 * only, with the decal depth bias) but writing depth: the scene decal list's surfaces whose game pass writes depth
 * (Call of Duty 3's RB_DEPTHCONTROL 0x766 at their draws: Saint-Lo's barbed wire strands, bushline and camo net).
 * Without its pipeline, as NGL_VK_BLEND_DECAL. */
#define NGL_VK_BLEND_DECAL_DEPTH 19u
/* [acct2-bro] 2026-11-22 SP lane, defect E: a blended mesh draw whose `blend` is NGL_VK_BLEND_PREMULTIPLIED goes onto
 * what's behind it as color + behind x (1 - alpha): its color not times its alpha (the game's ONE / INV_SRC_ALPHA,
 * RB_BLENDCONTROL0's color part 0x0701, as Call of Duty 3 draws its scopes' glass), not writing depth, in the blended
 * part in the order given. Without its pipeline, as NGL_VK_BLEND_ALPHA. */
#define NGL_VK_BLEND_PREMULTIPLIED 20u
/* [rexglue-native stlo 2026-11-17] The depth bias of the NGL_VK_BLEND_DECAL, _DECAL_ALPHA and _DECAL_DEPTH draws, as Vulkan's (the constant in
 * steps of the depth format, the slope as Direct3D 9's SlopeScaleDepthBias), set as their pipelines are bound. 0 and 0
 * until set. [rexglue-native thread2] 2026-11-24 rz: in the caller's depth convention: toward the eye is negative in
 * standard Z, positive with ngl_vk_set_reversed_depth(1). */
#define NGL_VK_DECAL_DEPTH_BIAS 1
void ngl_vk_set_decal_depth_bias(float constant_factor, float slope_factor);
#define NGL_VK_WARP_MOST_CORNERS 4096u                      /* [rexglue-native-fx] 2026-11-11 fx1 */
/* [rexglue-native-fx] 2026-11-11 fx1: the screen warp for the next ngl_vk_draw_quads: one triangle strip of `count`
 * corners (at most NGL_VK_WARP_MOST_CORNERS; past that it is dropped), four floats each: where the corner goes on the
 * game's screen (x, y from -1 to 1, y down) and where it reads the picture (u, v from 0 to 1 across the game's screen).
 * After the effect layer is back over the picture, the picture is copied and drawn back through the strip, blended by
 * the heat mask. A frame with no NGL_VK_BLEND_HEAT_MASK draws draws no warp. */
void ngl_vk_set_screen_warp(const float *corners, uint32_t count);  /* [rexglue-native-fx] 2026-11-11 fx1 */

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
void ngl_vk_add_grass(const float *constants, uint32_t bend, uint32_t blade_texture,
                      const struct ngl_vk_grass_patch *patches, uint32_t count, int32_t scissor_x, int32_t scissor_y,
                      uint32_t scissor_width, uint32_t scissor_height);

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

/* [rexglue-native thread2] 2026-11-24: depth probes, for a game that tells whether a point is hidden by one texel of
 * the scene's depth (Call of Duty 3's light coronas: the Xbox 360 read its resolved depth at each corona's screen
 * point; natively there is no resolve, and the ray that stood in can't see static models or vehicles, so a lamp
 * glowed through The Mace's tank). ngl_vk_probe_depth(points, count), before the next ngl_vk_draw_quads: up to
 * NGL_VK_DEPTH_PROBES points of that draw's 3D in Direct3D's normalized device coordinates (x right, y up, -1 to 1:
 * a corner's clip position through the draw's view_projection, over its w), which ngl_vk places on the target
 * through the same viewport its meshes are drawn through (the game's screen scaled to fit and centered), so a point
 * and the meshes around it land on the same pixel. After the opaque half (the depth the soft effects read: the
 * opaque meshes, cut-outs and grass; with MSAA each pixel's first sample, as the depth resolve leaves it) the texel
 * under each point is copied into a small buffer the host reads, two slots in turn; nothing waits for it. Only that
 * draw takes the points (a draw without meshes takes none, and they are dropped). Returns the frame number its
 * results will carry (0: no points taken).
 * ngl_vk_probe_results: the depths of the newest frame whose GPU work is done (the fence finish_frame waits for has
 * signalled), in the order given: 0 near to 1 far as the meshes' depth (D32_SFLOAT; the cleared 1 where nothing
 * was drawn; [rexglue-native thread2] 2026-11-24 rz: with ngl_vk_set_reversed_depth(1), 1 near to 0 far and the
 * cleared 0), -1 for a point off the target. Up to max of them; returns how many (0: none yet) and
 * that frame's number in *frame (unless NULL). Never waits for the GPU. Both on the thread that draws. Nothing is
 * made or recorded until points are given. NGL_VK_DEPTH_PROBE tells a caller that this header has them. */
#define NGL_VK_DEPTH_PROBE 1
#define NGL_VK_DEPTH_PROBES 64u
uint64_t ngl_vk_probe_depth(const float (*points)[2], uint32_t count);
uint32_t ngl_vk_probe_results(float *depths, uint32_t max, uint64_t *frame);

/* Frees everything ngl_vk_init (or ngl_vk_init_on_device) made. */
void ngl_vk_shutdown(void);

#ifdef __cplusplus
}  /* extern "C" */
#endif
