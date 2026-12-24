/* Part of ngl_vk.h: the target picture: handing it to the host, its size, MSAA, depth direction, effect counting, block-compressed textures. Include ngl_vk.h, not this file (lines 69-240 of the one-file header). */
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
 *    most that fit, and rests when not even 2 fit; a smaller size later brings back the samples asked for at the start; the count it settles on is said on stderr once per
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

/* 2026-12-23 (owner: "We use to have a slider that would adjust it, but it's done with going native."): the size the 3D
 * scene is drawn at, in percent of the target each way (100, the default: the target's own size, every command and pixel
 * as without this call). The target keeps its size, and what is drawn flat over the scene (ngl_vk_draw_quads: the HUD,
 * menus, text) keeps the target's every pixel; a frame without meshes is drawn at the target's size as a whole.
 *  - Below 100 the scene is scaled up with AMD FSR 1, above 100 averaged down (200: four pixels drawn for each shown).
 *  - Everything the caller gives or gets in pixels of the scene is in the scene's own size, which ngl_vk_scene_size
 *    gives: a mesh draw's scissor, the grass scissor, the one-pixel depth probe. ngl_vk_target_size,
 *    ngl_vk_target_pixels, ngl_vk_output and the window stay the target's.
 *  - The scene is made smaller, its shape kept, when the device draws none that large. MSAA takes as many of its samples
 *    as fit the scene's size (ngl_vk_set_target_size), and gets them back when the scene is smaller again.
 *  - The scale stays across ngl_vk_set_target_size; ngl_vk_shutdown ends it.
 *  - Quads under the effects (ngl_vk_set_quads_under_effects) belong to the scene and are drawn at its size, and so are
 *    the pictures NGL_VK_LAST_FRAME and NGL_VK_THIS_FRAME stand for.
 *  - Called as ngl_vk_set_target_size is: on the drawing thread between two frames, after the start. 0; nonzero when it
 *    can't be done (no start yet, out of range, no memory, ngl_vk_set_overlay in use), and then all stays as it was. */
#define NGL_VK_SCENE_SCALE 1
#define NGL_VK_SCENE_SCALE_LEAST 25u
#define NGL_VK_SCENE_SCALE_MOST 200u
int ngl_vk_set_scene_scale(uint32_t percent);
int ngl_vk_scene_size(uint32_t *width, uint32_t *height);  /* 0, or -1 before the start */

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
 * meshes' and grass's test is GREATER_OR_EQUAL (not LESS_OR_EQUAL); the multiplied decals'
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
 * depth-dependent pipelines again (the meshes', their MSAA twins, the grass, a camo's and five full-screen passes).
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
 * width >> i) x max(1, height >> i) texels as ceil(w / 4) x ceil(h / 4) blocks (8 bytes each for BC1, 16 for the
 * others), rows of blocks packed
 * (exactly that many bytes are read from each); level_count of them, stopping early at a NULL one, at most a full
 * chain. Returns its number (1 and up; ngl_vk_forget frees it like any other), or 0 when it can't be made (no block
 * textures, an unknown format, a format this GPU can't sample): the caller then makes it from decoded pixels.
 * The formats, all UNORM: NGL_VK_BLOCKS_BC7, and since 2026-12-22 NGL_VK_BLOCKS_BC1 (DXT1, with its one-bit alpha),
 * NGL_VK_BLOCKS_BC2 (DXT3) and NGL_VK_BLOCKS_BC3 (DXT5). A caller asks "#if defined(NGL_VK_BLOCKS_BC1)" to know
 * that this header has the three older ones. BC7 decodes to the same pixels on every GPU; the older three are allowed
 * a small tolerance by their definition, so their colours can differ by a hair between GPU makes.
 * NGL_VK_BLOCK_TEXTURES tells a caller that this header has ngl_vk_texture_blocks. */
#define NGL_VK_BLOCK_TEXTURES 1
#define NGL_VK_BLOCKS_BC1 1u
#define NGL_VK_BLOCKS_BC2 2u
#define NGL_VK_BLOCKS_BC3 3u
#define NGL_VK_BLOCKS_BC7 7u
void ngl_vk_set_block_textures(int on, int borrowed_device_has_it);
int ngl_vk_block_textures(void);
uint32_t ngl_vk_texture_blocks(uint32_t format, const void *const *levels, uint32_t level_count, uint32_t width,
                               uint32_t height);

