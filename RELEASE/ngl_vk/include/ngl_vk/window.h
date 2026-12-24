/* Part of ngl_vk.h: the renderer's own window: present mode, scaling, sharpening, fit, overlay, reading it back. Include ngl_vk.h, not this file (lines 241-402 of the one-file header). */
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

