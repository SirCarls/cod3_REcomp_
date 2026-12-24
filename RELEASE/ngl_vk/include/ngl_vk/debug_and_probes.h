/* Part of ngl_vk.h: proof-only switches and the probes that read depth back. Include ngl_vk.h, not this file (lines 1960-2063 of the one-file header). */
/* [rexglue-native thread2] 2026-12-01 weapon-p1, PROOF ONLY (removed at landing, with the shaders' loose builds):
 * ngl_vk_debug_loose_positions(1) draws the meshes, the grass and the camo with the vertex shaders built without
 * `invariant gl_Position` (as before weapon-p1), 0 (the default) with it; ngl_vk_debug_camo_bias(1) pulls the camo
 * pass one depth step toward the eye (as before), 0 (the default) draws it at its draw's own depth. The positions
 * take effect at the next draw (its pipelines are made again, as ngl_vk_set_reversed_depth's are), the bias at once.
 * NGL_VK_WEAPON_P1_PROOF tells a caller that this header has them. */
#define NGL_VK_WEAPON_P1_PROOF 1
void ngl_vk_debug_loose_positions(int on);
void ngl_vk_debug_camo_bias(int on);
/* [rexglue-native thread2] 2026-12-01 tr8, PROOF ONLY (flicker1130/PATTERNS.md P13b F1-F3; removed at landing):
 * ngl_vk_debug_grass_plain_multiply(1) draws the grass with grass.vert's three multiplies after an IEEE rsq/rcp (the
 * game's 32, 33 and 42) as plain IEEE products, as before tr8; 0 (the default) as Xenos multiplies (zero times
 * anything is zero). At the next draw, as the loose positions. NGL_VK_GRASS_PLAIN_MULTIPLY tells a caller it is
 * here. */
#define NGL_VK_GRASS_PLAIN_MULTIPLY 1
void ngl_vk_debug_grass_plain_multiply(int on);
/* [rexglue-native thread2] 2026-12-01 weapon-p1, PROOF ONLY (FOLIAGE.md F4c): 1 (the default) the sun's shadow casters
 * read their base texture as the picture does (the draw's address field and sampling); 0: wrapped through the
 * texture's own set, as before. At once. */
void ngl_vk_debug_shadow_addressing(int on);

/* [rexglue-native thread2] 2026-12-01 weapon-p1: the one-pixel depth probe (debug; helpers/weapon/WEAPON.md 1.3).
 * ngl_vk_debug_zprobe(on, x, y, device_stores): with on, from the next draw every mesh, MSAA and camo fragment that
 * lands on target pixel (x, y) is noted by the pipelines' probe builds (made again, as for reversed depth; off makes
 * the everyday ones again), up to NGL_VK_ZPROBE_RECORDS a frame. device_stores: a borrowed device has
 * fragmentStoresAndAtomics on (ngl_vk's own device turns it on when the GPU has it once this was called with on
 * before ngl_vk_init); without it the probe stays off (said once on stderr). ngl_vk_zprobe_results: the records of
 * the newest frame whose GPU work is done (read in finish_frame, which waits for that frame's fence anyway), in the
 * order the GPU noted them, each: kind (0 a one-sample mesh pipeline, 1 a multisampled one, 2 the camo pass), the
 * samples covered (bit i: sample i), the draw's push flags and tint words (0 for the camo), the fragment's depth and
 * 1/w as the rasterizer gave them (gl_FragCoord.z, .w), and its place in the mesh's own space (the camo: its u, v).
 * Returns how many are copied (up to max); *total (unless NULL) is how many fragments the GPU counted, more than
 * NGL_VK_ZPROBE_RECORDS when some weren't kept; *frame that frame's number (as ngl_vk_probe_results numbers them).
 * NGL_VK_ZPROBE tells a caller that this header has them. */
#define NGL_VK_ZPROBE 1
#define NGL_VK_ZPROBE_RECORDS 4096u
struct ngl_vk_zprobe_record {
    uint32_t kind, samples, flags, tint;
    float depth, inverse_w;
    float where[3];
};
void ngl_vk_debug_zprobe(int on, uint32_t x, uint32_t y, int device_stores);
uint32_t ngl_vk_zprobe_results(struct ngl_vk_zprobe_record *records, uint32_t max, uint32_t *total,
                               uint64_t *frame);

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

/* [rexglue-native thread2] 2026-12-01 tr7 F1 probe (PRIVATE, not for landing; FOLIAGE.md section 13): what made the
 * multisampled grass twin of rn113a/b lose the device (x243-x246), named by one probe build. ngl_vk_set_f1_probe(
 * switches, grass_draw_limit), before ngl_vk_init or ngl_vk_init_on_device; 0 (never called: every other game) leaves
 * every instance, device, pipeline and frame exactly as before. Each NGL_VK_F1_* bit is one switch:
 *  - VALIDATION: ngl_vk's own instance names VK_LAYER_KHRONOS_validation when the system has it (vkCreateInstance
 *    then fails rather than run without it, so a made instance has it) and the layer's messages go to stderr
 *    ("[ngl_vk] validation: ..."); stderr says "layer loaded: 1" or why 0. On a borrowed device (the window's) the
 *    instance is its owner's: stderr says so and what the system has (the SDK's vulkan_validation_enabled loads it).
 *  - GPU_ASSISTED: with VALIDATION, VK_EXT_validation_features' GPU-assisted checks (the instance at Vulkan 1.1).
 *  - DEVICE_FAULT: ngl_vk's own device with VK_EXT_device_fault when the GPU has it; at a device loss, its report
 *    (vkGetDeviceFaultInfoEXT) on stderr.
 *  - CHECKPOINTS: ngl_vk's own device with VK_NV_device_diagnostic_checkpoints when the GPU has it: a marker at the
 *    multisampled half's start, at each grass twin draw and after the last; at a device loss, the last ones the GPU
 *    reached, on stderr.
 *  - GRASS_TWIN: x246's stage 4: with MSAA, the grass drawn inside the multisampled opaque pass with a multisampled
 *    twin of its pipeline (the same state, its samples and that pass), instead of with one sample after the resolve.
 *    The switches below change that twin only:
 *  - FINITE (candidate 1): grass.vert's PROBE_FINITE: no infinite or NaN position.
 *  - NO_VERTEX_TEXTURES (2): grass.vert's PROBE_NO_VERTEX_TEXTURES: no texture read in the vertex stage.
 *  - GRASS_LIST (3): the blades as a triangle list from the strips, no primitive restart.
 *  - PASS_CHECK (5): before each twin draw, the twin's render pass and samples checked against the pass it is
 *    drawn in (the multisampled pass and samples now); a mismatch said once and the twin left out.
 * grass_draw_limit (candidate 4): with GRASS_TWIN, at most that many patch draws a view (0: all), to tell the cost of
 * up to 500 small draws from a fault in one. NGL_VK_F1_PROBE tells a caller that this header has it. */
#define NGL_VK_F1_PROBE 1
#define NGL_VK_F1_VALIDATION 0x001u
#define NGL_VK_F1_GPU_ASSISTED 0x002u
#define NGL_VK_F1_DEVICE_FAULT 0x004u
#define NGL_VK_F1_CHECKPOINTS 0x008u
#define NGL_VK_F1_GRASS_TWIN 0x010u
#define NGL_VK_F1_FINITE 0x020u
#define NGL_VK_F1_NO_VERTEX_TEXTURES 0x040u
#define NGL_VK_F1_GRASS_LIST 0x080u
#define NGL_VK_F1_PASS_CHECK 0x100u
void ngl_vk_set_f1_probe(uint32_t switches, uint32_t grass_draw_limit);

