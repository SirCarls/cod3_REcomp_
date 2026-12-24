/* Part of ngl_vk.c (included there, in order; lines 9357-10061 of the one-file version): image layout changes, and copying the picture to the window. */

static void image_barrier(VkImage image, VkImageLayout from, VkImageLayout to, VkAccessFlags from_access,
                          VkAccessFlags to_access, VkPipelineStageFlags from_stage, VkPipelineStageFlags to_stage)
{
    levels_barrier(image, 1, from, to, from_access, to_access, from_stage, to_stage);
}

/* The same for an image's first `levels` levels. */
static void levels_barrier(VkImage image, uint32_t levels, VkImageLayout from, VkImageLayout to,
                           VkAccessFlags from_access, VkAccessFlags to_access, VkPipelineStageFlags from_stage,
                           VkPipelineStageFlags to_stage)
{
    layers_barrier(image, levels, 1, from, to, from_access, to_access, from_stage, to_stage);
}

/* [rexglue-native] rn34: the same for the first `layers` layers too (a cube's six) */
static void layers_barrier(VkImage image, uint32_t levels, uint32_t layers, VkImageLayout from, VkImageLayout to,
                           VkAccessFlags from_access, VkAccessFlags to_access, VkPipelineStageFlags from_stage,
                           VkPipelineStageFlags to_stage)
{
    VkImageMemoryBarrier barrier = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER };

    barrier.srcAccessMask = from_access;
    barrier.dstAccessMask = to_access;
    barrier.oldLayout = from;
    barrier.newLayout = to;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = image;
    barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    barrier.subresourceRange.levelCount = levels;
    barrier.subresourceRange.layerCount = layers;
    vkCmdPipelineBarrier(vk.commands, from_stage, to_stage, 0, 0, NULL, 0, NULL, 1, &barrier);
}

/* One pass: the picture in, then either the picture scaled to fit (vertices NULL) or the quads, in a viewport that
 * fits the game's screen (screen_width x screen_height) to the target. */
/* The swapchain image this draw shows in, acquired before recording (making the swapchain again first when the
 * window changed). Returns 1 with *index set, 0 when nothing is shown this time (offscreen, minimized, or the window
 * just changed). */
static int acquire_window_image(uint32_t *index)
{
    VkResult result;

    if (!vk.surface)
        return 0;
    if ((vk.swap_stale || !vk.swapchain) && make_swapchain()) {
        fprintf(stderr, "[ngl_vk] the window's swapchain couldn't be made again: drawing offscreen\n");
        drop_window();
        return 0;
    }
    if (!vk.swapchain)
        return 0;
    result = vkAcquireNextImageKHR(vk.device, vk.swapchain, WAIT_NS, vk.swap_ready, VK_NULL_HANDLE, index);
    if (result == VK_SUBOPTIMAL_KHR)
        vk.swap_stale = 1;                          /* shown this time, made again for the next */
    else if (result == VK_ERROR_OUT_OF_DATE_KHR) {
        vk.swap_stale = 1;
        return 0;
    } else if (result != VK_SUCCESS) {
        fprintf(stderr, "[ngl_vk] vkAcquireNextImageKHR failed (%d): drawing offscreen\n", (int)result);
        drop_window();
        return 0;
    }
    return *index < vk.swap_count;
}

/* [acct2-ocr] 2026-11-13: the window through a color table (ngl_vk_set_window_table: Big Red One's gamma ramp, the
 * game's brightness as the Xbox's display showed it). The finished target is drawn through the table with
 * ngl_vk_output's pipeline into an image of the target's own size, and record_window_copy blits that instead. */
static struct {
    int on;                         /* a table is set */
    uint32_t table[256];            /* red in the low byte, then green and blue */
    VkImage image;                  /* the target through the table: vk.width x vk.height, TARGET_FORMAT */
    VkDeviceMemory memory;
    VkImageView view;
    VkFramebuffer framebuffer;      /* image, for vk.output_pass */
    VkRenderPass pass;              /* the vk.output_pass the framebuffer was made for */
    uint32_t width, height;         /* image's size */
    int failed;                     /* its parts couldn't be made: the plain blit from then on */
} window_ramp;                      /* [acct2-ocr] */

static int window_ramp_record(void);   /* [acct2-ocr] below ngl_vk_output: 0 when window_ramp.image holds the frame */

void ngl_vk_set_window_table(const uint32_t *table)    /* [acct2-ocr] 2026-11-13 */
{
    window_ramp.on = table != NULL;
    if (table)
        memcpy(window_ramp.table, table, sizeof window_ramp.table);
}

/* [acct2-fh] 2026-11-14 How the finished target is scaled into the window (ngl_vk.h ngl_vk_set_window_scaling): a
 * setting, kept across ngl_vk_shutdown. NGL_VK_SCALE_SMOOTH, the default, is the window copy as it always was. */
static int window_scaling = NGL_VK_SCALE_SMOOTH;
static struct {
    uint32_t from_width, from_height;
    int32_t x, y, width, height;
    int scaling, passes, ramp;
    uint32_t window_width, window_height;   /* [rexglue-native thread2] 2026-11-24: the swapchain's size */
    int fit;                                /* [rexglue-native thread2] 2026-12-01 winfit: the fit in effect */
} window_copy_said;

/* [rexglue-native thread2] 2026-12-01 winfit: the window fit (ngl_vk.h ngl_vk_set_window_fit). window_fit_chosen is
 * the caller's value and window_fit_set whether it has been given at all: a flag of its own, not a magic enum value,
 * because until it is given the fit in effect depends on target_size_asked (CENTER for a port that sizes its target,
 * ASPECT for one that doesn't, which is what each had before), and once given it always wins. Both are settings,
 * kept across ngl_vk_shutdown, as the scaling is. */
static int window_fit_chosen = NGL_VK_FIT_ASPECT;
static int window_fit_set = 0;
/* the one-line notes, each said once until the case goes away: CENTER fell back to ASPECT in the window copy and in
 * ngl_vk_output (a target larger than its place), INTEGER was taken as SHARP under STRETCH, and CAS / FSR were left
 * out under CENTER */
static int window_center_fallback_said, output_center_fallback_said, window_integer_stretch_said;
static int window_center_filter_said;

void ngl_vk_set_window_scaling(int scaling)
{
    window_scaling = scaling == NGL_VK_SCALE_SHARP || scaling == NGL_VK_SCALE_INTEGER || scaling == NGL_VK_SCALE_CAS ||
                     scaling == NGL_VK_SCALE_FSR ? scaling : NGL_VK_SCALE_SMOOTH;
}

void ngl_vk_set_window_fit(int fit)     /* [rexglue-native thread2] 2026-12-01 winfit */
{
    window_fit_chosen = fit == NGL_VK_FIT_STRETCH || fit == NGL_VK_FIT_CENTER ? fit : NGL_VK_FIT_ASPECT;
    window_fit_set = 1;
}

int ngl_vk_window_fit(void)             /* [rexglue-native thread2] 2026-12-01 winfit: the fit in effect */
{
    if (window_fit_set)
        return window_fit_chosen;
    return target_size_asked ? NGL_VK_FIT_CENTER : NGL_VK_FIT_ASPECT;
}

/* [rexglue-native thread2] 2026-12-01 winfit: the place of a src_w x src_h picture in an out_w x out_h image, in
 * whole pixels and integer arithmetic only, so both window copies and a caller mapping the mouse get exactly the same
 * numbers on every platform. ASPECT's rounding is the window copy's since 2026-11-24 (nearest, halves up), so a
 * picture whose fitted size is its own size is found exactly (1440 x 1080 into 1920 x 1080: 240,0 1440 x 1080). */
void ngl_vk_fit_rect(int fit, uint32_t src_w, uint32_t src_h, uint32_t out_w, uint32_t out_h, int32_t *x,
                     int32_t *y, uint32_t *w, uint32_t *h)
{
    uint32_t place_w, place_h;

    if (!src_w || !src_h || !out_w || !out_h) {     /* nothing to place, or nowhere to put it */
        *x = *y = 0;
        *w = *h = 0;
        return;
    }
    if (fit == NGL_VK_FIT_STRETCH) {
        place_w = out_w;
        place_h = out_h;
    } else if (fit == NGL_VK_FIT_CENTER && src_w <= out_w && src_h <= out_h) {
        place_w = src_w;
        place_h = src_h;
    } else if ((uint64_t)out_w * src_h <= (uint64_t)out_h * src_w) {    /* ASPECT (or CENTER's fallback): the width */
        place_w = out_w;                                                /* limits, the height rounded to nearest */
        place_h = (uint32_t)(((uint64_t)src_h * out_w * 2u + src_w) / (2u * (uint64_t)src_w));
    } else {                                                            /* the height limits */
        place_h = out_h;
        place_w = (uint32_t)(((uint64_t)src_w * out_h * 2u + src_h) / (2u * (uint64_t)src_h));
    }
    *w = place_w;
    *h = place_h;
    *x = (int32_t)((out_w - place_w) / 2u);   /* place_w <= out_w in every branch, so no wrap */
    *y = (int32_t)((out_h - place_h) / 2u);
}

/* [rexglue-native thread2] 2026-12-01 winfit: the place ngl_vk really uses (ngl_vk.h), the one source of truth for
 * both window copies and the ports' mouse mapping: the fit in effect, and INTEGER's whole multiple under ASPECT (the
 * multiple is worked out here only, so no caller derives it again). Under CENTER INTEGER changes nothing (1:1 is a
 * whole multiple; the fallback is ASPECT's place, shown nearest), under STRETCH it is SHARP (record_window_copy). */
void ngl_vk_window_rect(uint32_t src_w, uint32_t src_h, uint32_t out_w, uint32_t out_h, int32_t *x, int32_t *y,
                        uint32_t *w, uint32_t *h)
{
    const int fit = ngl_vk_window_fit();

    if (window_scaling == NGL_VK_SCALE_INTEGER && fit == NGL_VK_FIT_ASPECT && src_w && src_h && src_w <= out_w &&
        src_h <= out_h) {
        uint32_t times_x = out_w / src_w, times_y = out_h / src_h;     /* both at least 1: src fits */
        uint32_t times = times_x < times_y ? times_x : times_y;

        *w = src_w * times;
        *h = src_h * times;
        *x = (int32_t)((out_w - *w) / 2u);
        *y = (int32_t)((out_h - *h) / 2u);
        return;
    }
    ngl_vk_fit_rect(fit, src_w, src_h, out_w, out_h, x, y, w, h);
}

/* [rexglue-native thread2] 2026-12-01 winfit: CENTER asked but the target is larger than its place: ASPECT is used
 * (ngl_vk_fit_rect does that itself); this says so once per episode, for whichever copy (*said is that copy's flag). */
static void say_center_fallback(int fit, const char *copy, uint32_t out_w, uint32_t out_h, int *said)
{
    int falls_back = fit == NGL_VK_FIT_CENTER && (vk.width > out_w || vk.height > out_h);

    if (falls_back && !*said)
        fprintf(stderr, "[ngl_vk] the target (%u x %u) is larger than %s (%u x %u): CENTER shows it fitted "
                "(ASPECT) until it fits\n", vk.width, vk.height, copy, out_w, out_h);
    *said = falls_back;
}

/* [acct2-fh] 2026-11-14 The window through AMD FidelityFX CAS or FSR 1 (ngl_vk.h NGL_VK_SCALE_CAS / NGL_VK_SCALE_FSR;
 * shaders/window_cas.frag, window_easu.frag, window_rcas.frag): drawn into one of two images the size of the
 * picture's place in the window, which record_window_copy then copies in one to one. The pass, its pipelines and sets
 * are made the first time they are used, the images again when that size changes; all freed by ngl_vk_shutdown (the
 * three settings stay). With a color table (ngl_vk_set_window_table) the table is drawn first, into window_ramp's
 * image, and CAS / FSR 1 read that (11-14 stage 5c). */
static struct {
    float cas_sharpness;            /* 0..1, CAS's sharpness (ngl_vk_set_window_sharpness) */
    float fsr_reduction;            /* 0..2, the stops FSR's RCAS is less sharp by */
    int fsr_passes;                 /* 1..8, FSR's EASU passes at most, each up to twice the size */
    VkRenderPass pass;              /* one TARGET_FORMAT image, in and out in COLOR_ATTACHMENT_OPTIMAL */
    VkPipelineLayout layout;        /* set 0 the picture read, 16 bytes of push constants */
    VkPipeline cas, easu, rcas;
    VkDescriptorSet target_set;     /* vk.target_view (target_view: the view written into it) */
    VkImageView target_view;
    VkDescriptorSet ramp_set;       /* window_ramp.view, the picture through the window's color table (ramp_view) */
    VkImageView ramp_view;
    VkDescriptorSet image_set[2];   /* image[i] read */
    VkImage image[2];
    VkDeviceMemory memory[2];
    VkImageView view[2];
    VkFramebuffer framebuffer[2];
    uint32_t width, height;         /* both images' size */
    int failed;                     /* couldn't be made: smooth from then on, until ngl_vk_shutdown */
} window_fx = { 0.0f, 0.2f, 1 };

void ngl_vk_set_window_sharpness(float cas_sharpness, float fsr_sharpness_reduction, int fsr_passes)
{
    window_fx.cas_sharpness = !(cas_sharpness > 0.0f) ? 0.0f : cas_sharpness > 1.0f ? 1.0f : cas_sharpness;
    window_fx.fsr_reduction = !(fsr_sharpness_reduction > 0.0f) ? 0.0f
                              : fsr_sharpness_reduction > 2.0f   ? 2.0f
                                                                 : fsr_sharpness_reduction;
    window_fx.fsr_passes = fsr_passes < 1 ? 1 : fsr_passes > 8 ? 8 : fsr_passes;   /* 8: 256 times, 64 to 16384 */
}

/* below window_ramp_record: the picture through CAS (passes 0) or FSR 1 (that many EASU passes, then RCAS) into one
 * of window_fx's images at width x height; returns which (left in TRANSFER_SRC_OPTIMAL), or -1 */
static int window_fx_record(uint32_t width, uint32_t height, int passes, int from_ramp);

/* [rexglue-native thread2] 2026-12-01 winfit: a non-dispatchable Vulkan handle as the 64-bit value ngl_vk.h passes
 * it as (HANDLE_FROM_BITS's other way) */
#if UINTPTR_MAX > 0xFFFFFFFFu
#define HANDLE_TO_BITS(handle) ((uint64_t)(uintptr_t)(handle))
#else
#define HANDLE_TO_BITS(handle) ((uint64_t)(handle))
#endif

void ngl_vk_set_window_overlay(ngl_vk_window_overlay_fn fn, void *user)    /* [rexglue-native thread2] winfit */
{
    window_overlay.fn = fn;
    window_overlay.user = user;
}

/* [rexglue-native thread2] 2026-12-01 winfit: the window overlay's render pass for the swapchain's format, and a view
 * and framebuffer for each of its images. Returns 0 when they are there; -1 (said once per swapchain) when they can't
 * be: the frame is then shown without the overlay. */
static int window_overlay_make(void)
{
    VkAttachmentDescription attachment = { 0 };
    VkAttachmentReference color = { 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
    VkSubpassDescription subpass = { 0 };
    VkSubpassDependency after_copy = { 0 };
    VkRenderPassCreateInfo pass_info = { VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO };
    VkImageViewCreateInfo view_info = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
    VkFramebufferCreateInfo framebuffer_info = { VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO };
    const char *what = NULL;

    if (window_overlay.failed || !window_overlay.usable) {
        if (!window_overlay.failed)
            fprintf(stderr, "[ngl_vk] the window's images can't be drawn into: no window overlay\n");
        window_overlay.failed = 1;
        return -1;
    }
    if (window_overlay.count == vk.swap_count && window_overlay.pass && window_overlay.format == vk.swap_format)
        return 0;
    if (window_overlay.pass && window_overlay.format != vk.swap_format) {  /* a new format: a new pass (the */
        window_overlay_free_views();                                         /* views were freed with the old */
        vkDestroyRenderPass(vk.device, window_overlay.pass, NULL);           /* swapchain, nothing uses it) */
        window_overlay.pass = VK_NULL_HANDLE;
    }
    if (!window_overlay.pass) {
        attachment.format = vk.swap_format;
        attachment.samples = VK_SAMPLE_COUNT_1_BIT;
        attachment.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;         /* the placed picture and its bars */
        attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachment.initialLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        attachment.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;    /* shown straight after */
        subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        subpass.colorAttachmentCount = 1;
        subpass.pColorAttachments = &color;
        /* the window copy's blit (a transfer, made visible by window_image_done's barrier) before the draws */
        after_copy.srcSubpass = VK_SUBPASS_EXTERNAL;
        after_copy.dstSubpass = 0;
        after_copy.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        after_copy.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        after_copy.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        pass_info.attachmentCount = 1;
        pass_info.pAttachments = &attachment;
        pass_info.subpassCount = 1;
        pass_info.pSubpasses = &subpass;
        pass_info.dependencyCount = 1;
        pass_info.pDependencies = &after_copy;
        if (vkCreateRenderPass(vk.device, &pass_info, NULL, &window_overlay.pass) != VK_SUCCESS) {
            window_overlay.pass = VK_NULL_HANDLE;
            what = "its render pass";
        }
        window_overlay.format = vk.swap_format;
    }
    while (!what && window_overlay.count < vk.swap_count) {
        uint32_t i = window_overlay.count;

        view_info.image = vk.swap_images[i];
        view_info.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view_info.format = vk.swap_format;
        view_info.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        view_info.subresourceRange.levelCount = 1;
        view_info.subresourceRange.layerCount = 1;
        if (vkCreateImageView(vk.device, &view_info, NULL, &window_overlay.views[i]) != VK_SUCCESS) {
            window_overlay.views[i] = VK_NULL_HANDLE;
            what = "an image view";
            break;
        }
        framebuffer_info.renderPass = window_overlay.pass;
        framebuffer_info.attachmentCount = 1;
        framebuffer_info.pAttachments = &window_overlay.views[i];
        framebuffer_info.width = vk.swap_extent.width;
        framebuffer_info.height = vk.swap_extent.height;
        framebuffer_info.layers = 1;
        if (vkCreateFramebuffer(vk.device, &framebuffer_info, NULL, &window_overlay.framebuffers[i]) != VK_SUCCESS) {
            vkDestroyImageView(vk.device, window_overlay.views[i], NULL);
            window_overlay.views[i] = VK_NULL_HANDLE;
            window_overlay.framebuffers[i] = VK_NULL_HANDLE;
            what = "a framebuffer";
            break;
        }
        window_overlay.count++;
    }
    if (what) {
        fprintf(stderr, "[ngl_vk] the window overlay's %s couldn't be made: frames are shown without it\n", what);
        window_overlay.failed = 1;      /* (what was made is freed with the swapchain) */
        return -1;
    }
    return 0;
}

/* [rexglue-native thread2] 2026-12-01 winfit round 3: the window read-back's buffer freed (the GPU done with it). */
static void window_readback_free(void)
{
    if (!vk.device)
        return;
    finish_frame();     /* a frame in flight may still be copying into it */
    if (window_readback.memory)
        vkUnmapMemory(vk.device, window_readback.memory);
    vkDestroyBuffer(vk.device, window_readback.buffer, NULL);
    vkFreeMemory(vk.device, window_readback.memory, NULL);
    window_readback.buffer = VK_NULL_HANDLE;
    window_readback.memory = VK_NULL_HANDLE;
    window_readback.pixels = NULL;
    window_readback.size = 0;
    window_readback.copied = 0;
}

void ngl_vk_set_window_readback(int on)     /* [rexglue-native thread2] 2026-12-01 winfit round 3 */
{
    on = on != 0;
    if (on == window_readback.wanted)
        return;
    window_readback.wanted = on;
    if (vk.swapchain)
        vk.swap_stale = 1;      /* made again at the next frame, with or without TRANSFER_SRC */
    if (!on)
        window_readback_free(); /* nothing kept while off */
}

const void *ngl_vk_window_pixels(uint32_t *width, uint32_t *height, uint32_t *format)
{
    if (!window_readback.wanted)
        return NULL;
    if (vk.borrowed || !vk.surface) {   /* no window of ngl_vk's: its owner presents (CoD3: the SDK presenter) */
        if (!window_readback.borrowed_said)
            fprintf(stderr, "[ngl_vk] the window read-back has no window of ngl_vk's to read (a borrowed device or "
                    "none): nothing to give\n");
        window_readback.borrowed_said = 1;
        return NULL;
    }
    if (!window_readback.usable || !window_readback.copied)     /* (an unusable surface was said once already) */
        return NULL;
    finish_frame();     /* the copy out is done */
    *width = window_readback.width;
    *height = window_readback.height;
    *format = (uint32_t)window_readback.format;
    return window_readback.pixels;
}

/* [rexglue-native thread2] 2026-12-01 winfit round 3: the bytes of one pixel of a swapchain format ngl_vk may get
 * (make_swapchain asks for 8-bit, but takes the surface's first format otherwise); 0 for one it doesn't copy. */
static uint32_t window_format_bytes(VkFormat format)
{
    switch (format) {
    case VK_FORMAT_B8G8R8A8_UNORM:
    case VK_FORMAT_B8G8R8A8_SRGB:
    case VK_FORMAT_R8G8B8A8_UNORM:
    case VK_FORMAT_R8G8B8A8_SRGB:
    case VK_FORMAT_A8B8G8R8_UNORM_PACK32:
    case VK_FORMAT_A2B10G10R10_UNORM_PACK32:
    case VK_FORMAT_A2R10G10B10_UNORM_PACK32:
        return 4;
    case VK_FORMAT_R16G16B16A16_SFLOAT:
        return 8;
    default:
        return 0;
    }
}

/* [rexglue-native thread2] 2026-12-01 winfit round 3: with the read-back on, the swapchain image index (in
 * PRESENT_SRC_KHR, the window overlay drawn) copied into window_readback.buffer before it is shown, and left in
 * PRESENT_SRC_KHR again. Nothing at all while it is off. */
static void window_readback_record(uint32_t index)
{
    VkImage image = vk.swap_images[index];
    VkBufferImageCopy copy = { 0 };
    VkBufferMemoryBarrier to_host = { VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER };
    const uint32_t bytes = window_format_bytes(vk.swap_format);
    VkDeviceSize size;

    if (!window_readback.wanted || !window_readback.usable)
        return;
    if (!bytes) {
        if (!window_readback.format_said)
            fprintf(stderr, "[ngl_vk] the window read-back can't copy the window's format %d\n", (int)vk.swap_format);
        window_readback.format_said = 1;
        return;
    }
    size = (VkDeviceSize)vk.swap_extent.width * vk.swap_extent.height * bytes;
    if (size != window_readback.size) {         /* a new swapchain size: a new buffer (the last frame is done) */
        window_readback_free();
        if (make_host_buffer_cached(size, VK_BUFFER_USAGE_TRANSFER_DST_BIT, 1, &window_readback.buffer,
                                    &window_readback.memory, &window_readback.pixels)) {
            if (!window_readback.failed_said)
                fprintf(stderr, "[ngl_vk] the window read-back's buffer (%llu bytes) couldn't be made\n",
                        (unsigned long long)size);
            window_readback.failed_said = 1;
            window_readback_free();
            return;
        }
        window_readback.size = size;
    }
    image_barrier(image, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                  VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT,
                  VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                  VK_PIPELINE_STAGE_TRANSFER_BIT);
    copy.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    copy.imageSubresource.layerCount = 1;
    copy.imageExtent.width = vk.swap_extent.width;
    copy.imageExtent.height = vk.swap_extent.height;
    copy.imageExtent.depth = 1;
    vkCmdCopyImageToBuffer(vk.commands, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, window_readback.buffer, 1, &copy);
    image_barrier(image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, 0, 0,
                  VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
    to_host.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    to_host.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
    to_host.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    to_host.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    to_host.buffer = window_readback.buffer;
    to_host.size = VK_WHOLE_SIZE;
    vkCmdPipelineBarrier(vk.commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 0, NULL, 1,
                         &to_host, 0, NULL);
    window_readback.width = vk.swap_extent.width;
    window_readback.height = vk.swap_extent.height;
    window_readback.format = vk.swap_format;
    window_readback.copied = 1;
}

/* [rexglue-native thread2] 2026-12-01 winfit: the end of the window copy (the swapchain image index in
 * TRANSFER_DST_OPTIMAL, its picture at x, y, width x height): the window overlay drawn over it at the window's
 * resolution when there is one, and the image left ready to be shown either way. */
static void window_image_done(uint32_t index, int32_t x, int32_t y, int32_t width, int32_t height)
{
    VkImage image = vk.swap_images[index];
    VkRenderPassBeginInfo pass = { VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO };
    struct ngl_vk_window_overlay_frame frame;

    if (!window_overlay.fn || window_overlay_make() != 0) {     /* as before: straight to the screen */
        image_barrier(image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
                      VK_ACCESS_TRANSFER_WRITE_BIT, 0, VK_PIPELINE_STAGE_TRANSFER_BIT,
                      VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
        window_readback_record(index);  /* [rexglue-native thread2] round 3: the picture as shown (when on) */
        return;
    }
    image_barrier(image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                  VK_ACCESS_TRANSFER_WRITE_BIT,
                  VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                  VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
    pass.renderPass = window_overlay.pass;
    pass.framebuffer = window_overlay.framebuffers[index];
    pass.renderArea.extent = vk.swap_extent;
    vkCmdBeginRenderPass(vk.commands, &pass, VK_SUBPASS_CONTENTS_INLINE);
    frame.commands = (void *)vk.commands;
    frame.render_pass = HANDLE_TO_BITS(window_overlay.pass);
    frame.format = (uint32_t)vk.swap_format;
    frame.width = vk.swap_extent.width;
    frame.height = vk.swap_extent.height;
    frame.image_index = index;
    frame.image_count = vk.swap_count;
    frame.picture_x = x;
    frame.picture_y = y;
    frame.picture_width = width > 0 ? (uint32_t)width : 0u;
    frame.picture_height = height > 0 ? (uint32_t)height : 0u;
    window_overlay.fn(&frame, window_overlay.user);
    vkCmdEndRenderPass(vk.commands);    /* the pass leaves the image in PRESENT_SRC_KHR */
    window_readback_record(index);      /* [rexglue-native thread2] round 3: with the overlay, as shown (when on) */
}

/* The finished target (in TRANSFER_SRC_OPTIMAL) into the acquired image: black, then the target at its place, then
 * ready to be shown. [rexglue-native thread2] 2026-12-01 winfit: the place is the window fit's (ngl_vk_window_rect, the
 * same numbers the ports map the mouse with): ASPECT fitted with bars, STRETCH over the whole image (one non-uniform
 * blit), CENTER 1:1 with bars, or fitted when the target is larger. The transitional crop of 2026-11-24 is gone: a
 * larger target always takes the fit. A place the target's own size is the same-size path under every fit (a nearest
 * blit of equal extents: each pixel as it is). [acct2-fh] The filter stays separate: with NGL_VK_SCALE_INTEGER the
 * scale is the largest whole number that fits (ASPECT; CENTER is already 1:1; a target bigger than the window is still
 * shrunk to fit, sharp; under STRETCH INTEGER is SHARP); SHARP and INTEGER copy each pixel as it is; CAS and FSR draw
 * the picture at its place's size first (window_fx_record) and that is copied in as it is (never under CENTER: exactly
 * the drawn pixels). FSR scales up only: a picture not smaller than its place goes through CAS. Then the window
 * overlay, if any (window_image_done). */
static void record_window_copy(uint32_t index)
{
    VkImage image = vk.swap_images[index];
    VkClearColorValue black = { { 0.0f, 0.0f, 0.0f, 1.0f } };
    VkImageSubresourceRange range = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
    VkImageBlit blit = { { 0 } };
    const uint32_t window_width = vk.swap_extent.width, window_height = vk.swap_extent.height;
    const int fit = ngl_vk_window_fit();        /* [rexglue-native thread2] 2026-12-01 winfit */
    int scaling = window_scaling;               /* the filter as used this frame (INTEGER under STRETCH: SHARP) */
    int32_t width, height, x, y;
    uint32_t place_width, place_height;
    int same_size, filtered, passes = 0, fx = -1;
    VkFilter filter;

    /* [rexglue-native thread2] 2026-12-01 winfit: INTEGER keeps whole multiples, which a non-uniform stretch can't
     * have, so under STRETCH it is SHARP (nearest), said once while that lasts */
    if (scaling == NGL_VK_SCALE_INTEGER && fit == NGL_VK_FIT_STRETCH) {
        if (!window_integer_stretch_said)
            fprintf(stderr, "[ngl_vk] whole-multiple scaling (INTEGER) with the STRETCH fit: shown sharp "
                    "(as SHARP), stretched\n");
        window_integer_stretch_said = 1;
        scaling = NGL_VK_SCALE_SHARP;
    } else {
        window_integer_stretch_said = 0;
    }
    /* [rexglue-native thread2] 2026-12-01 winfit (owner's decision 12-01): CENTER means exactly the drawn pixels, so
     * CAS and FSR, which change them, are left out under CENTER: 1:1 is a plain copy, the ASPECT fallback linear */
    if ((scaling == NGL_VK_SCALE_CAS || scaling == NGL_VK_SCALE_FSR) && fit == NGL_VK_FIT_CENTER) {
        if (!window_center_filter_said)
            fprintf(stderr, "[ngl_vk] AMD %s is not used with the CENTER fit (the drawn pixels exactly)\n",
                    scaling == NGL_VK_SCALE_CAS ? "CAS" : "FSR 1");
        window_center_filter_said = 1;
        scaling = NGL_VK_SCALE_SMOOTH;
    } else {
        window_center_filter_said = 0;
    }
    say_center_fallback(fit, "the window", window_width, window_height, &window_center_fallback_said);
    /* the place, INTEGER's whole multiple included: the one function the ports map the mouse with too */
    ngl_vk_window_rect(vk.width, vk.height, window_width, window_height, &x, &y, &place_width, &place_height);
    width = (int32_t)place_width;
    height = (int32_t)place_height;
    same_size = width == (int32_t)vk.width && height == (int32_t)vk.height;
    filter = same_size || scaling == NGL_VK_SCALE_SHARP || scaling == NGL_VK_SCALE_INTEGER ? VK_FILTER_NEAREST
                                                                                         : VK_FILTER_LINEAR;
    /* [acct2-fh] CAS or FSR 1 (window_fx): FSR when the picture is scaled up, with an EASU pass for each doubling
     * (at most fsr_passes); passes 0 is CAS. With a color table on (window_ramp) the table comes first, at the
     * picture's size, and CAS / FSR 1 work from its image (11-14 stage 5c; before, a table meant smooth). Under
     * STRETCH the place's two axes scale differently; EASU and RCAS take each axis's size on its own. */
    filtered = (scaling == NGL_VK_SCALE_CAS || scaling == NGL_VK_SCALE_FSR) && !window_fx.failed && width > 0 &&
               height > 0;
    if (filtered && scaling == NGL_VK_SCALE_FSR)
        while (passes < window_fx.fsr_passes &&
               ((vk.width << passes) < (uint32_t)width || (vk.height << passes) < (uint32_t)height))
            passes++;
    if (vk.width != window_copy_said.from_width || vk.height != window_copy_said.from_height ||
        x != window_copy_said.x || y != window_copy_said.y || width != window_copy_said.width ||
        height != window_copy_said.height || scaling != window_copy_said.scaling ||
        passes != window_copy_said.passes || window_ramp.on != window_copy_said.ramp ||
        window_width != window_copy_said.window_width || window_height != window_copy_said.window_height ||
        fit != window_copy_said.fit) {
        /* [acct2-fh] 2026-11-14 said once for each new placement, so a run's log shows where the picture went */
        static const char *const fit_names[] = { "fitted", "stretched", "centered" };
        char how[96];

        if (passes)
            snprintf(how, sizeof how, "AMD FSR 1 (%d EASU pass%s, then RCAS)%s", passes, passes > 1 ? "es" : "",
                     window_ramp.on ? ", after the color table" : "");
        else if (filtered && window_ramp.on)
            snprintf(how, sizeof how, "%s, after the color table",
                     scaling == NGL_VK_SCALE_CAS ? "AMD CAS" : "AMD FSR 1 asked, not scaled up: AMD CAS");
        else
            snprintf(how, sizeof how, "%s",
                     same_size && !filtered ? "same size, exact (nearest)"   /* [rexglue-native thread2] */
                     : scaling == NGL_VK_SCALE_SHARP   ? "sharp"
                     : scaling == NGL_VK_SCALE_INTEGER ? "whole multiples, sharp"
                     : scaling == NGL_VK_SCALE_CAS && filtered ? "AMD CAS"
                     : scaling == NGL_VK_SCALE_FSR && filtered ? "AMD FSR 1 asked, not scaled up: AMD CAS"
                                                               : "smooth");
        fprintf(stderr, "[ngl_vk] the picture (%u x %u) shown %s at %d,%d as %d x %d in the window's %u x %u, %s\n",
                vk.width, vk.height, fit_names[fit], (int)x, (int)y, (int)width, (int)height, vk.swap_extent.width,
                vk.swap_extent.height, how);
        window_copy_said.from_width = vk.width;
        window_copy_said.from_height = vk.height;
        window_copy_said.x = x;
        window_copy_said.y = y;
        window_copy_said.width = width;
        window_copy_said.height = height;
        window_copy_said.scaling = scaling;
        window_copy_said.passes = passes;
        window_copy_said.ramp = window_ramp.on;
        window_copy_said.window_width = window_width;      /* [rexglue-native thread2]: and again after a */
        window_copy_said.window_height = window_height;    /* new swapchain */
        window_copy_said.fit = fit;                        /* [rexglue-native thread2] 2026-12-01 winfit */
    }
    image_barrier(image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
                  VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
    /* [rexglue-native thread2] 2026-12-01 winfit: with bars, the whole image black every present first, so a bar
     * never shows an older frame (vkCmdClearColorImage clears whole images only; one clear is a fast clear on most
     * GPUs, cheaper than up to four rectangles drawn). With none (STRETCH, or a place the window's size) the blit
     * writes every pixel and the clear is left out. */
    if (x > 0 || y > 0 || width < (int32_t)window_width || height < (int32_t)window_height) {
        vkCmdClearColorImage(vk.commands, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &range);
        image_barrier(image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                      VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                      VK_PIPELINE_STAGE_TRANSFER_BIT);
    }
    if (filtered)                                                                  /* [acct2-fh] 2026-11-14 */
        fx = window_fx_record((uint32_t)width, (uint32_t)height, passes,
                              window_ramp.on && !window_ramp.failed && window_ramp_record() == 0);
    if (fx >= 0) {                                                                 /* [acct2-fh] as it is */
        blit.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        blit.srcSubresource.layerCount = 1;
        blit.srcOffsets[1].x = width;
        blit.srcOffsets[1].y = height;
        blit.srcOffsets[1].z = 1;
        blit.dstSubresource = blit.srcSubresource;
        blit.dstOffsets[0].x = x;
        blit.dstOffsets[0].y = y;
        blit.dstOffsets[1].x = x + width;
        blit.dstOffsets[1].y = y + height;
        blit.dstOffsets[1].z = 1;
        vkCmdBlitImage(vk.commands, window_fx.image[fx], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, image,
                       VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_NEAREST);
        window_image_done(index, x, y, width, height);   /* [rexglue-native thread2] 2026-12-01 winfit */
        return;
    }
    if (window_ramp.on && !window_ramp.failed && window_ramp_record() == 0) {     /* [acct2-ocr] 2026-11-13 */
        blit.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;                /* [acct2-ocr] as below, from */
        blit.srcSubresource.layerCount = 1;                                        /* the target through the */
        blit.srcOffsets[1].x = (int32_t)vk.width;                                  /* window's color table */
        blit.srcOffsets[1].y = (int32_t)vk.height;
        blit.srcOffsets[1].z = 1;
        blit.dstSubresource = blit.srcSubresource;
        blit.dstOffsets[0].x = x;
        blit.dstOffsets[0].y = y;
        blit.dstOffsets[1].x = x + width;
        blit.dstOffsets[1].y = y + height;
        blit.dstOffsets[1].z = 1;
        vkCmdBlitImage(vk.commands, window_ramp.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, image,
                       VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, filter);     /* [acct2-fh] was LINEAR */
        window_image_done(index, x, y, width, height);   /* [rexglue-native thread2] 2026-12-01 winfit */
        return;                                                                    /* [acct2-ocr] */
    }
    blit.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    blit.srcSubresource.layerCount = 1;
    blit.srcOffsets[1].x = (int32_t)vk.width;   /* [rexglue-native thread2] 2026-12-01 winfit: the whole target */
    blit.srcOffsets[1].y = (int32_t)vk.height;  /* (no crop any more), to the fit's place */
    blit.srcOffsets[1].z = 1;
    blit.dstSubresource = blit.srcSubresource;
    blit.dstOffsets[0].x = x;
    blit.dstOffsets[0].y = y;
    blit.dstOffsets[1].x = x + width;
    blit.dstOffsets[1].y = y + height;
    blit.dstOffsets[1].z = 1;
    vkCmdBlitImage(vk.commands, vk.target, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, image,
                   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, filter);             /* [acct2-fh] was LINEAR */
    window_image_done(index, x, y, width, height);       /* [rexglue-native thread2] 2026-12-01 winfit */
}

/* A depth image's layout change. */
static void depth_barrier(VkImage image, VkImageLayout from, VkImageLayout to, VkAccessFlags from_access,
                          VkAccessFlags to_access, VkPipelineStageFlags from_stage, VkPipelineStageFlags to_stage)
{
    VkImageMemoryBarrier barrier = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER };

    barrier.srcAccessMask = from_access;
    barrier.dstAccessMask = to_access;
    barrier.oldLayout = from;
    barrier.newLayout = to;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = image;
    barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
    barrier.subresourceRange.levelCount = 1;
    barrier.subresourceRange.layerCount = 1;
    vkCmdPipelineBarrier(vk.commands, from_stage, to_stage, 0, 0, NULL, 0, NULL, 1, &barrier);
}
