/* Part of ngl_vk.c (included there, in order; lines 9054-9356 of the one-file version): starting the renderer on its own device or a borrowed one. */

static int make_drawing(void)
{
    reversed_depth_built = reversed_depth_wanted;   /* [rexglue-native thread2] 2026-11-24 rz: made as asked */
    loose_positions_built = loose_positions_wanted; /* [rexglue-native thread2] 2026-12-01 weapon-p1: the same */
    zprobe_built = 0;   /* (the probe needs its buffer: turned on by apply_reversed_depth at the first draw) */
    /* [rexglue-native thread2] 2026-12-01 vkstart: one step line before each part (the calls and their order as before) */
    renderer.startup_log.step("the drawing setup: the target");
    if (make_target())
        return -1;
    renderer.startup_log.step("the drawing setup: the picture's pipeline");
    if (make_pipeline())
        return -1;
    renderer.startup_log.step("the drawing setup: the quads' pipelines");
    if (make_quad_pipeline())
        return -1;
    renderer.startup_log.step("the drawing setup: the shadow");
    if (make_shadow())
        return -1;
    renderer.startup_log.step("the drawing setup: the meshes' pipelines");
    if (make_mesh_pipeline())
        return -1;
    if (vk.fabric_sets) {      /* [rexglue-native] rn34 */
        renderer.startup_log.step("the drawing setup: the empty cube (a submit and its fence)");
        if (make_empty_cube())
            return -1;
    }
    renderer.startup_log.step("the drawing setup: the grass pipeline");
    if (make_grass_pipeline())
        fprintf(stderr, "[ngl_vk] no grass pipeline: the grass is left out\n");
    renderer.startup_log.step("the drawing setup: depth of field");
    if (make_dof())
        fprintf(stderr, "[ngl_vk] no depth of field pipeline: drawn without it\n");
    renderer.startup_log.step("the drawing setup: the tint");
    if (make_tint())
        fprintf(stderr, "[ngl_vk] no tint pipeline: drawn without it\n");
    renderer.startup_log.step("the drawing setup: the effect layer");
    if (make_effect_layer())    /* [rexglue-native] 2026-11-10 */
        fprintf(stderr, "[ngl_vk] no effect layer: its draws go straight into the picture\n");
    renderer.startup_log.step("the drawing setup: the screen warp");
    if (make_heat())            /* [rexglue-native-fx] 2026-11-11 fx1 */
        fprintf(stderr, "[ngl_vk] no screen warp: no heat haze\n");
    renderer.startup_log.step("the drawing setup: the sky glow");
    if (make_glow())            /* [rexglue-native] 2026-11-10 */
        fprintf(stderr, "[ngl_vk] no sky glow: drawn without it\n");
    renderer.startup_log.step("the drawing setup: MSAA, the effect count, camo");
    msaa_finish();          /* [acct2-bro] 2026-11-22 rn113: every twin made, or MSAA let go */
    make_effect_count();    /* [acct2-bro] 2026-11-22 rn114: the effect layer's samples, when asked */
    make_camo();            /* [acct2-bro] 2026-11-22 Camo lane: after msaa_finish (its twins need MSAA kept) */
    return 0;
}

/* [win-builds] 2026-11-30 res-fix rev 3.2 (the CoD3 thread: "don't rely on ngl_vk_init's own handling"): the
 * largest target this GPU makes, min(maxImageDimension2D, maxFramebufferWidth/Height) */
/* [rexglue-native thread2] 2026-12-01 first frame: the rule itself, from a GPU's properties however they were read
 * (device_target_limit: ngl_vk's device; ngl_vk_query_target_limit: a temporary instance's) */
static void target_limit_of(const VkPhysicalDeviceProperties *properties, uint32_t *most_width, uint32_t *most_height)
{
    *most_width = properties->limits.maxImageDimension2D < properties->limits.maxFramebufferWidth
                      ? properties->limits.maxImageDimension2D
                      : properties->limits.maxFramebufferWidth;
    *most_height = properties->limits.maxImageDimension2D < properties->limits.maxFramebufferHeight
                       ? properties->limits.maxImageDimension2D
                       : properties->limits.maxFramebufferHeight;
}

static void device_target_limit(VkPhysicalDevice gpu, uint32_t *most_width, uint32_t *most_height)
{
    VkPhysicalDeviceProperties properties;

    vkGetPhysicalDeviceProperties(gpu, &properties);
    target_limit_of(&properties, most_width, most_height);
}

/* rev 3.2: the first target is chosen against the GPU's limit before any of it is made. Until now ngl_vk_init and
 * ngl_vk_init_on_device took the asked size as it was: make_drawing made images larger than the device allows (a
 * Vulkan valid-usage error; vkCreateImage fails or the driver misbehaves), then ngl_vk_shutdown and -1, so the native
 * renderer didn't start at all. Now a size over the limit is made smaller with its shape kept, said on stderr; the
 * port reads the size it got with ngl_vk_target_size. Always 0 (it can't fail). */
static int fit_first_target(void)
{
    uint32_t most_width, most_height;
    double shrink;

    device_target_limit(vk.gpu, &most_width, &most_height);
    if (vk.width <= most_width && vk.height <= most_height)
        return 0;
    shrink = (double)most_width / vk.width < (double)most_height / vk.height ? (double)most_width / vk.width
                                                                           : (double)most_height / vk.height;
    fprintf(stderr, "[ngl_vk] a %u x %u first target is more than this device makes (%u x %u): made %u x %u, its "
            "shape kept\n", vk.width, vk.height, most_width, most_height,
            (uint32_t)(vk.width * shrink) ? (uint32_t)(vk.width * shrink) : 1u,
            (uint32_t)(vk.height * shrink) ? (uint32_t)(vk.height * shrink) : 1u);
    vk.width = (uint32_t)(vk.width * shrink) ? (uint32_t)(vk.width * shrink) : 1u;
    vk.height = (uint32_t)(vk.height * shrink) ? (uint32_t)(vk.height * shrink) : 1u;
    return 0;
}

/* [rexglue-native thread2] 2026-12-01 vkstart: ngl_vk_init's body as it was, with the step lines (ngl_vk_init, after it, logs its start
 * and its end, so every way out of here, CHECK's too, ends the start log) */
static int start_own_device(uint32_t width, uint32_t height)
{
    VkApplicationInfo app = { VK_STRUCTURE_TYPE_APPLICATION_INFO };
    VkInstanceCreateInfo info = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO };

    if (vk.device)
        return 0;
    if (!width || !height)
        return -1;
    if (ngl_vk_open_loader())   /* [rexglue-native] 2026-11-09: no Vulkan on this PC (said on stderr) */
        return -1;
    renderer.startup_log.step("the loader opened; vkCreateInstance");
    vk.width = width;
    vk.height = height;
    app.pApplicationName = "ngl_vk";
    app.pEngineName = "ngl_vk";
    app.apiVersion = VK_API_VERSION_1_0;
    info.pApplicationInfo = &app;
    f1_instance(&info, &app, NULL, 0);     /* [thread2] tr7 F1: the layer (none without it) */
    if (window.make_surface) {      /* with the window system's extensions, then without them if that fails */
        f1_instance(&info, &app, window.extensions, window.extension_count);   /* (the window's alone without it) */
        if (vkCreateInstance(&info, NULL, &vk.instance) != VK_SUCCESS) {
            fprintf(stderr, "[ngl_vk] no instance with the window's extensions: drawing offscreen\n");
            vk.instance = VK_NULL_HANDLE;
            f1_instance(&info, &app, NULL, 0);     /* (none, as before, without it) */
            renderer.startup_log.step("vkCreateInstance again, without the window's extensions");
        } else {
            renderer.startup_log.step("the instance made; the window's surface");
            if (window.make_surface(vk.instance, &vk.surface, window.user) || !vk.surface) {
                fprintf(stderr, "[ngl_vk] the window gave no surface: drawing offscreen\n");
                vk.surface = VK_NULL_HANDLE;
            }
        }
    }
    if (!vk.instance)
        CHECK(vkCreateInstance(&info, NULL, &vk.instance));
    f1_after_instance();        /* [thread2] tr7 F1: "layer loaded", the messenger */
    /* [rexglue-native] 2026-11-09: the instance's functions first */
    /* ([rexglue-native thread2] 2026-12-01 vkstart: the same calls in the same order, one step line before each) */
    renderer.startup_log.step("the instance's functions");
    if (ngl_vk_load_instance(vk.instance)) {
        ngl_vk_shutdown();
        return -1;
    }
    /* vkEnumeratePhysicalDevices, the queue families, the surface's support */
    renderer.startup_log.step("choosing the GPU");
    if (choose_gpu()) {
        ngl_vk_shutdown();
        return -1;
    }
    renderer.startup_log.step("making the device");    /* vkCreateDevice */
    if (make_device() || fit_first_target()) {     /* rev 3.2: fit_first_target */
        ngl_vk_shutdown();
        return -1;
    }
    renderer.startup_log.step("the pipeline cache");  /* [rexglue-native thread2] 2026-12-07 vkcache */
    renderer.pipeline_cache.begin(vk.gpu, vk.device, vk.borrowed != 0);
    renderer.startup_log.step("the drawing setup (pipelines, targets)");
    if (make_drawing()) {
        ngl_vk_shutdown();
        return -1;
    }
    /* [rexglue-native] 2026-11-09: (the swapchain's functions are there: the device was made with the extension) */
    if (vk.surface)
        renderer.startup_log.step("the swapchain");
    if (vk.surface && (!vkCreateSwapchainKHR || make_swapchain())) {
        fprintf(stderr, "[ngl_vk] no swapchain for the window: drawing offscreen\n");
        drop_window();
    }
    return 0;
}

int ngl_vk_init(uint32_t width, uint32_t height)
{
    int result;

    if (vk.device)      /* (start_own_device's own first check: an already started ngl_vk logs no start) */
        return 0;
    renderer.startup_log.begin("ngl_vk_init", width, height);
    result = start_own_device(width, height);
    /* [rexglue-native thread2] 2026-12-07 vkcache: a shutdown after this saves */
    renderer.pipeline_cache.start_finished(result == 0);
    renderer.startup_log.end(result);
    return result;
}

/* [rexglue-native thread2] 2026-12-01 vkstart: ngl_vk_init_on_device's body as it was, with the step lines (the owner made the instance,
 * the surface, the device and the swapchain before this: their steps are the owner's to log) */
static int start_on_device(uint32_t width, uint32_t height, void *instance, void *gpu, void *device,
                           uint32_t queue_family, uint32_t queue_index, ngl_vk_queue_lock lock,
                           ngl_vk_queue_unlock unlock, void *user)
{
    VkPhysicalDeviceProperties properties;

    if (vk.device)
        return 0;
    if (!width || !height || !instance || !gpu || !device || !lock || !unlock)
        return -1;
    /* [rexglue-native] 2026-11-09: the owner's instance and device functions, from the loader the owner uses too */
    if (ngl_vk_open_loader())
        return -1;
    renderer.startup_log.step("the loader opened; the owner's instance and device functions");
    if (ngl_vk_load_instance((VkInstance)instance) || ngl_vk_load_device((VkDevice)device))
        return -1;
    vk.width = width;
    vk.height = height;
    vk.borrowed = 1;
    f1_on_borrowed();           /* [thread2] tr7 F1 */
    vk.instance = (VkInstance)instance;
    vk.gpu = (VkPhysicalDevice)gpu;
    vk.device = (VkDevice)device;
    vk.queue_family = queue_family;
    vk.queue_lock = lock;
    vk.queue_unlock = unlock;
    vk.queue_user = user;
    vk.anisotropy_feature = anisotropy_on_borrowed_device;     /* [acct2-bro] 2026-11-12: as its owner made it */
    vk.effect_query_flags = effect_precise_on_borrowed_device ? VK_QUERY_CONTROL_PRECISE_BIT : 0;  /* rn114 */
    /* [acct2-bro] 2026-11-23 c3camo v2: block textures on a borrowed device only when asked for and its owner turned
     * textureCompressionBC on (ngl_vk_set_block_textures), and the GPU samples BC7 */
    vk.block_textures = block_textures_asked && block_textures_on_borrowed_device &&
                        block_format_sampled(VK_FORMAT_BC7_UNORM_BLOCK);
    vkGetDeviceQueue(vk.device, queue_family, queue_index, &vk.queue);
    vkGetPhysicalDeviceProperties(vk.gpu, &properties);
    snprintf(device_name, sizeof device_name, "%s", properties.deviceName);
    fit_first_target();     /* [win-builds] 2026-11-30 res-fix rev 3.2: before any of the target is made */
    renderer.startup_log.step("the commands (pool, buffer, fence)");
    if (make_commands()) {
        ngl_vk_shutdown();
        return -1;
    }
    renderer.startup_log.step("the pipeline cache");  /* [rexglue-native thread2] 2026-12-07 vkcache */
    renderer.pipeline_cache.begin(vk.gpu, vk.device, vk.borrowed != 0);
    renderer.startup_log.step("the drawing setup (pipelines, targets)");
    if (make_drawing()) {
        ngl_vk_shutdown();
        return -1;
    }
    return 0;
}

int ngl_vk_init_on_device(uint32_t width, uint32_t height, void *instance, void *gpu, void *device,
                          uint32_t queue_family, uint32_t queue_index, ngl_vk_queue_lock lock,
                          ngl_vk_queue_unlock unlock, void *user)
{
    int result;

    if (vk.device)      /* (start_on_device's own first check) */
        return 0;
    renderer.startup_log.begin("ngl_vk_init_on_device", width, height);
    result = start_on_device(width, height, instance, gpu, device, queue_family, queue_index, lock, unlock, user);
    renderer.pipeline_cache.start_finished(result == 0);    /* [rexglue-native thread2] 2026-12-07 vkcache */
    renderer.startup_log.end(result);
    return result;
}

void ngl_vk_set_readback(int on)
{
    vk.no_readback = !on;
}

/* [rexglue-native thread2] 2026-12-07 vkcache (ngl_vk.h) */
int ngl_vk_set_pipeline_cache_name(const char *name, const char *folder)
{
    return renderer.pipeline_cache.set_name(name, folder);
}

void ngl_vk_set_pipeline_cache_feedback(int device_has_it)
{
    renderer.pipeline_cache.set_feedback(device_has_it != 0);
}

int ngl_vk_save_pipeline_cache(void)
{
    int saved;

    if (!vk.device)
        return -1;
    saved = renderer.pipeline_cache.save();
    if (saved != 1)
        renderer.pipeline_cache.summary(saved == 0 ? "saved when asked" : "a save asked for failed");
    return saved < 0 ? -1 : 0;
}

const char *ngl_vk_device_name(void)
{
    return device_name;
}

/* [rexglue-native] 2026-11-09 */
const char *ngl_vk_loader(void)
{
    return ngl_vk_open_loader() == 0 ? NGL_VK_LOADER_FILE : NULL;
}
