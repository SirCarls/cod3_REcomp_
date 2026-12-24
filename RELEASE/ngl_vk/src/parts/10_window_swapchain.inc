/* Part of ngl_vk.c (included there, in order; lines 2266-2544 of the one-file version): the window: its surface, swapchain and present mode. */

/* The window's swapchain goes (the GPU is idle first). The surface stays. */
/* [rexglue-native thread2] 2026-12-01 winfit: the window overlay (ngl_vk.h ngl_vk_set_window_overlay), drawn into
 * the swapchain image after the target is placed, at the window's resolution (the F2 window, never scaled with the
 * picture). Its render pass is kept while the swapchain's format is the same (the caller's pipelines are made for
 * it); the image views and framebuffers belong to one swapchain and are made again with each new one. */
static struct {
    ngl_vk_window_overlay_fn fn;    /* NULL: no overlay (a setting, kept across ngl_vk_shutdown) */
    void *user;
    VkRenderPass pass;              /* one color attachment of format: loaded, stored, left ready to be shown */
    VkFormat format;
    VkImageView views[MAX_SWAP_IMAGES];
    VkFramebuffer framebuffers[MAX_SWAP_IMAGES];
    uint32_t count;                 /* views and framebuffers made for the swapchain in use (0: none yet) */
    int usable;                     /* the swapchain in use was made with COLOR_ATTACHMENT usage */
    int failed;                     /* couldn't be made for this swapchain: no overlay until the next, said once */
} window_overlay;

/* [rexglue-native thread2] 2026-12-01 winfit round 3: the debug read-back of the presented window picture (ngl_vk.h
 * ngl_vk_set_window_readback, for proof of the bars, the stretch and the centering). Off by default; while off
 * nothing is recorded and the swapchain has no TRANSFER_SRC usage, so it costs nothing. */
static struct {
    int wanted;                     /* ngl_vk_set_window_readback (a setting, kept across ngl_vk_shutdown) */
    int usable;                     /* the swapchain in use was made with TRANSFER_SRC usage */
    int unusable_said, borrowed_said, format_said, failed_said;     /* each one-line note said once */
    VkBuffer buffer;                /* host-visible, cached: the last copied frame, rows packed */
    VkDeviceMemory memory;
    void *pixels;
    VkDeviceSize size;
    uint32_t width, height;         /* the copied frame's size and format (the swapchain's) */
    VkFormat format;
    int copied;                     /* a frame has been copied into buffer (readable once that frame is done) */
} window_readback;

/* The views and framebuffers of the swapchain they were made for, once the GPU is done with them (the callers have
 * waited for the device: free_swapchain, make_swapchain). */
static void window_overlay_free_views(void)
{
    uint32_t i;

    if (!vk.device)
        return;
    for (i = 0; i < window_overlay.count; i++) {
        vkDestroyFramebuffer(vk.device, window_overlay.framebuffers[i], NULL);
        vkDestroyImageView(vk.device, window_overlay.views[i], NULL);
        window_overlay.framebuffers[i] = VK_NULL_HANDLE;
        window_overlay.views[i] = VK_NULL_HANDLE;
    }
    window_overlay.count = 0;
    window_overlay.failed = 0;      /* tried again with the next swapchain */
}

/* Everything of the window overlay's but its setting (ngl_vk_shutdown). */
static void window_overlay_free(void)
{
    window_overlay_free_views();
    if (vk.device && window_overlay.pass)
        vkDestroyRenderPass(vk.device, window_overlay.pass, NULL);
    window_overlay.pass = VK_NULL_HANDLE;
}

static void free_swapchain(void)
{
    uint32_t i;

    if (!vk.device)
        return;
    vkDeviceWaitIdle(vk.device);
    window_overlay_free_views();    /* [rexglue-native thread2] 2026-12-01 winfit: they point at its images */
    for (i = 0; i < MAX_SWAP_IMAGES; i++) {
        if (vk.swap_shown[i])
            vkDestroySemaphore(vk.device, vk.swap_shown[i], NULL);
        vk.swap_shown[i] = VK_NULL_HANDLE;
    }
    if (vk.swap_ready)
        vkDestroySemaphore(vk.device, vk.swap_ready, NULL);
    vk.swap_ready = VK_NULL_HANDLE;
    if (vk.swapchain)
        vkDestroySwapchainKHR(vk.device, vk.swapchain, NULL);
    vk.swapchain = VK_NULL_HANDLE;
    vk.swap_count = 0;
}

/* A swapchain for the window's surface at its current size: 8-bit color without sRGB conversion (the target's colors
 * go out as they are, as the host's copy has them), images the target can be blitted into. Returns 0 when there is one
 * (or the window is minimized, with none), -1 when the window can't be used. */
static int make_swapchain(void)
{
    VkSurfaceCapabilitiesKHR caps;
    VkSurfaceFormatKHR formats[64];
    VkPresentModeKHR modes[16];
    VkFormatProperties target_features, swap_features;
    VkSwapchainCreateInfoKHR info = { VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR };
    VkSemaphoreCreateInfo semaphore_info = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
    VkSwapchainKHR old = vk.swapchain;
    uint32_t format_count = 64, mode_count = 16, i, image_count;
    VkResult result;

    vk.swap_stale = 0;
    CHECK(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(vk.gpu, vk.surface, &caps));
    result = vkGetPhysicalDeviceSurfaceFormatsKHR(vk.gpu, vk.surface, &format_count, formats);
    if ((result != VK_SUCCESS && result != VK_INCOMPLETE) || !format_count) {
        fprintf(stderr, "[ngl_vk] the window's surface has no formats (%d)\n", (int)result);
        return -1;
    }
    result = vkGetPhysicalDeviceSurfacePresentModesKHR(vk.gpu, vk.surface, &mode_count, modes);
    if (result != VK_SUCCESS && result != VK_INCOMPLETE)
        mode_count = 0;
    if (!(caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT)) {
        fprintf(stderr, "[ngl_vk] the window's images can't be copied into\n");
        return -1;
    }

    info.imageFormat = formats[0].format;
    info.imageColorSpace = formats[0].colorSpace;
    for (i = 0; i < format_count; i++) {
        if ((formats[i].format == VK_FORMAT_B8G8R8A8_UNORM || formats[i].format == VK_FORMAT_R8G8B8A8_UNORM) &&
            formats[i].colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
            info.imageFormat = formats[i].format;
            info.imageColorSpace = formats[i].colorSpace;
            break;
        }
    }
    if (info.imageFormat == VK_FORMAT_UNDEFINED)    /* any format: the surface takes what is asked */
        info.imageFormat = VK_FORMAT_B8G8R8A8_UNORM;
    vkGetPhysicalDeviceFormatProperties(vk.gpu, TARGET_FORMAT, &target_features);
    vkGetPhysicalDeviceFormatProperties(vk.gpu, info.imageFormat, &swap_features);
    if (!(target_features.optimalTilingFeatures & VK_FORMAT_FEATURE_BLIT_SRC_BIT) ||
        !(swap_features.optimalTilingFeatures & VK_FORMAT_FEATURE_BLIT_DST_BIT)) {
        fprintf(stderr, "[ngl_vk] the target can't be blitted into the window's format %d\n", (int)info.imageFormat);
        return -1;
    }

    info.imageExtent = caps.currentExtent;
    if (caps.currentExtent.width == 0xFFFFFFFFu) {  /* the surface takes its size from the swapchain */
        info.imageExtent.width = window.width;
        info.imageExtent.height = window.height;
        if (info.imageExtent.width < caps.minImageExtent.width)
            info.imageExtent.width = caps.minImageExtent.width;
        if (info.imageExtent.width > caps.maxImageExtent.width)
            info.imageExtent.width = caps.maxImageExtent.width;
        if (info.imageExtent.height < caps.minImageExtent.height)
            info.imageExtent.height = caps.minImageExtent.height;
        if (info.imageExtent.height > caps.maxImageExtent.height)
            info.imageExtent.height = caps.maxImageExtent.height;
    }
    if (!info.imageExtent.width || !info.imageExtent.height || !window.width || !window.height) {
        free_swapchain();                           /* minimized: nothing to show until it is back */
        return 0;
    }

    image_count = caps.minImageCount + 1;
    if (caps.maxImageCount && image_count > caps.maxImageCount)
        image_count = caps.maxImageCount;
    if (image_count > MAX_SWAP_IMAGES)
        image_count = MAX_SWAP_IMAGES;
    info.presentMode = VK_PRESENT_MODE_FIFO_KHR;    /* every surface has it */
    for (i = 0; window.present_mode == 1 && i < mode_count; i++)
        if (modes[i] == VK_PRESENT_MODE_MAILBOX_KHR)
            info.presentMode = VK_PRESENT_MODE_MAILBOX_KHR;
    /* side221 (acct2-bro-game's find): without MAILBOX (X11 on NVIDIA offers FIFO, IMMEDIATE and FIFO_RELAXED), the
     * picture is shown at once (it may tear) rather than held to the display's refresh, which capped every window */
    for (i = 0; window.present_mode == 1 && info.presentMode == VK_PRESENT_MODE_FIFO_KHR && i < mode_count; i++)
        if (modes[i] == VK_PRESENT_MODE_IMMEDIATE_KHR)
            info.presentMode = VK_PRESENT_MODE_IMMEDIATE_KHR;
    /* [acct2-fh] 2026-11-14 present_mode 2: each frame shown the moment it is done (IMMEDIATE, it may tear), else
     * MAILBOX; 0 and 1 as before (Big Red One and Call of Duty 3 never ask for 2) */
    for (i = 0; window.present_mode == 2 && i < mode_count; i++)
        if (modes[i] == VK_PRESENT_MODE_IMMEDIATE_KHR)
            info.presentMode = VK_PRESENT_MODE_IMMEDIATE_KHR;
    for (i = 0; window.present_mode == 2 && info.presentMode == VK_PRESENT_MODE_FIFO_KHR && i < mode_count; i++)
        if (modes[i] == VK_PRESENT_MODE_MAILBOX_KHR)
            info.presentMode = VK_PRESENT_MODE_MAILBOX_KHR;
    info.surface = vk.surface;
    info.minImageCount = image_count;
    info.imageArrayLayers = 1;
    info.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    /* [rexglue-native thread2] 2026-12-01 winfit: and drawn into, for the window overlay (ngl_vk_set_window_overlay;
     * Vulkan requires every surface to have COLOR_ATTACHMENT in supportedUsageFlags; without it, no overlay) */
    window_overlay.usable = (caps.supportedUsageFlags & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT) != 0;
    if (window_overlay.usable)
        info.imageUsage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    /* [rexglue-native thread2] 2026-12-01 winfit round 3: and copied out, only while the window read-back is on
     * (ngl_vk_set_window_readback makes the swapchain again when it changes) */
    window_readback.usable = 0;
    if (window_readback.wanted && (caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT)) {
        info.imageUsage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        window_readback.usable = 1;
    } else if (window_readback.wanted) {
        if (!window_readback.unusable_said)
            fprintf(stderr, "[ngl_vk] the window's images can't be copied out: no window read-back\n");
        window_readback.unusable_said = 1;
    }
    info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    info.preTransform = (caps.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR)
                        ? VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR : caps.currentTransform;
    info.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    if (!(caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR)) {
        uint32_t bit;

        for (bit = 1; bit && !(caps.supportedCompositeAlpha & bit); bit <<= 1)
            ;
        info.compositeAlpha = (VkCompositeAlphaFlagBitsKHR)bit;
    }
    info.clipped = VK_TRUE;
    info.oldSwapchain = old;
    /* [rexglue-native thread2] 2026-12-01 vkstart (no time limit) */
    renderer.startup_log.step("the swapchain: the device's idle wait");
    vkDeviceWaitIdle(vk.device);
    window_overlay_free_views();    /* [rexglue-native thread2] 2026-12-01 winfit: made again for the new images */
    renderer.startup_log.step("the swapchain: vkCreateSwapchainKHR");
    CHECK(vkCreateSwapchainKHR(vk.device, &info, NULL, &vk.swapchain));
    renderer.startup_log.step("the swapchain made; its images");
    if (old)
        vkDestroySwapchainKHR(vk.device, old, NULL);
    vk.swap_format = info.imageFormat;
    vk.swap_extent = info.imageExtent;
    vk.swap_count = MAX_SWAP_IMAGES;
    result = vkGetSwapchainImagesKHR(vk.device, vk.swapchain, &vk.swap_count, vk.swap_images);
    if (result != VK_SUCCESS && result != VK_INCOMPLETE) {     /* more than MAX_SWAP_IMAGES: the first ones serve */
        fprintf(stderr, "[ngl_vk] vkGetSwapchainImagesKHR failed (%d)\n", (int)result);
        return -1;
    }
    if (!vk.swap_ready)
        CHECK(vkCreateSemaphore(vk.device, &semaphore_info, NULL, &vk.swap_ready));
    for (i = 0; i < vk.swap_count; i++)
        if (!vk.swap_shown[i])
            CHECK(vkCreateSemaphore(vk.device, &semaphore_info, NULL, &vk.swap_shown[i]));
    fprintf(stderr, "[ngl_vk] showing in the window: %u x %u, %u images, format %d, %s\n", vk.swap_extent.width,
            vk.swap_extent.height, vk.swap_count, (int)vk.swap_format,
            info.presentMode == VK_PRESENT_MODE_MAILBOX_KHR     ? "mailbox"
            : info.presentMode == VK_PRESENT_MODE_IMMEDIATE_KHR ? "immediate (may tear)"
                                                                : "in step with the display");
    return 0;
}

/* The window can't be shown in: draws go on offscreen. */
static void drop_window(void)
{
    free_swapchain();
    if (vk.surface)
        vkDestroySurfaceKHR(vk.instance, vk.surface, NULL);
    vk.surface = VK_NULL_HANDLE;
}

void ngl_vk_set_window(const char *const *instance_extensions, uint32_t extension_count,
                       ngl_vk_surface_maker make_surface, void *user, uint32_t width, uint32_t height,
                       int present_mode)
{
    window.extensions = instance_extensions;
    window.extension_count = instance_extensions ? extension_count : 0;
    window.make_surface = make_surface;
    window.user = user;
    window.width = width;
    window.height = height;
    window.present_mode = present_mode;
}

/* [acct2-fh] 2026-11-14 (ngl_vk.h): a new present mode, taken when the swapchain is made again at the next frame */
void ngl_vk_set_present_mode(int present_mode)
{
    if (present_mode < 0 || present_mode > 2)
        present_mode = 0;
    if (present_mode != window.present_mode)
        vk.swap_stale = 1;
    window.present_mode = present_mode;
}

void ngl_vk_window_resized(uint32_t width, uint32_t height)
{
    if (width != window.width || height != window.height)
        vk.swap_stale = 1;
    window.width = width;
    window.height = height;
}

int ngl_vk_showing(void)
{
    return vk.swapchain != VK_NULL_HANDLE;
}
