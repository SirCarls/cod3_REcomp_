/* Part of ngl_vk.c (included there, in order; lines 13710-14147 of the one-file version): changing the picture's size while running. */

/* ---------------------------------------------------------------------------------------------------------------
 * [rexglue-native thread2] 2026-11-24: ngl_vk_set_target_size (ngl_vk.h; owner 07:48: "make sure we are getting all
 * these native renderers to actually render the required resolutions without upscaling then downscaling"; the design
 * is drafts/NATIVE-RES-AUDIT.md section 7). Everything sized from the target is listed in struct sized_set. A resize
 * moves the old set out of vk, makes the new one in its place with the same functions init uses (make_target_sized,
 * make_msaa_sized, make_dof_images and _framebuffers, make_post_images, make_effect_images and _framebuffer,
 * make_heat_sized), and only when all of it is made points the sets at it and frees the old set; if any of it
 * can't be made, what was made is freed and the old set goes back, untouched (no set was pointed elsewhere yet). */
#define SIZED_IMAGES(X)                                                                                              \
    X(target) X(depth) X(soft_depth) X(msaa_color) X(msaa_depth) X(dof_half) X(dof_quarter) X(dof_temp)              \
    X(post_copy) X(post_history) X(after_image) X(after_small_image) X(effect_color) X(effect_depth) X(heat_mask)
#define SIZED_MEMORY(X)                                                                                              \
    X(target_memory) X(depth_memory) X(soft_depth_memory) X(msaa_color_memory) X(msaa_depth_memory)                  \
    X(dof_half_memory) X(dof_quarter_memory) X(dof_temp_memory) X(post_copy_memory) X(post_history_memory)            \
    X(after_memory) X(after_small_memory) X(effect_color_memory) X(effect_depth_memory) X(heat_mask_memory)          \
    X(readback_memory)
#define SIZED_VIEWS(X)                                                                                               \
    X(target_view) X(depth_view) X(soft_depth_view) X(msaa_color_view) X(msaa_depth_view) X(dof_half_view)            \
    X(dof_quarter_view) X(dof_temp_view) X(post_copy_view) X(post_history_view) X(after_view) X(after_small_view)     \
    X(effect_color_view) X(effect_depth_view) X(heat_mask_view)
#define SIZED_FRAMEBUFFERS(X)                                                                                        \
    X(framebuffer) X(msaa_framebuffer) X(msaa_depth_framebuffer) X(dof_quarter_framebuffer) X(dof_temp_framebuffer)  \
    X(effect_framebuffer) X(heat_framebuffer)
#define SIZED_NUMBERS(X)                                                                                             \
    X(width) X(height) X(dof_width) X(dof_height) X(after_small_width) X(after_small_height) X(effect_width)           \
    X(effect_height)

struct sized_set {
#define SIZED_FIELD(type, name) type name;
#define SIZED_IMAGE_FIELD(name) SIZED_FIELD(VkImage, name)
#define SIZED_MEMORY_FIELD(name) SIZED_FIELD(VkDeviceMemory, name)
#define SIZED_VIEW_FIELD(name) SIZED_FIELD(VkImageView, name)
#define SIZED_FRAMEBUFFER_FIELD(name) SIZED_FIELD(VkFramebuffer, name)
#define SIZED_NUMBER_FIELD(name) SIZED_FIELD(uint32_t, name)
    SIZED_IMAGES(SIZED_IMAGE_FIELD)
    SIZED_MEMORY(SIZED_MEMORY_FIELD)
    SIZED_VIEWS(SIZED_VIEW_FIELD)
    SIZED_FRAMEBUFFERS(SIZED_FRAMEBUFFER_FIELD)
    SIZED_NUMBERS(SIZED_NUMBER_FIELD)
#undef SIZED_FIELD
#undef SIZED_IMAGE_FIELD
#undef SIZED_MEMORY_FIELD
#undef SIZED_VIEW_FIELD
#undef SIZED_FRAMEBUFFER_FIELD
#undef SIZED_NUMBER_FIELD
    VkBuffer readback;
    void *readback_pixels;
};

/* The set moved out of vk into *set (vk's handles left empty; its sizes kept, as the next make reads and sets them) */
static void sized_take(struct sized_set *set)
{
#define SIZED_TAKE(name) set->name = vk.name; vk.name = VK_NULL_HANDLE;
#define SIZED_COPY(name) set->name = vk.name;
    SIZED_IMAGES(SIZED_TAKE)
    SIZED_MEMORY(SIZED_TAKE)
    SIZED_VIEWS(SIZED_TAKE)
    SIZED_FRAMEBUFFERS(SIZED_TAKE)
    SIZED_NUMBERS(SIZED_COPY)
#undef SIZED_TAKE
#undef SIZED_COPY
    set->readback = vk.readback;
    set->readback_pixels = vk.readback_pixels;
    vk.readback = VK_NULL_HANDLE;
    vk.readback_pixels = NULL;
}

/* *set moved back into vk (whose handles of the set must be empty: freed or taken) */
static void sized_put(const struct sized_set *set)
{
#define SIZED_PUT(name) vk.name = set->name;
    SIZED_IMAGES(SIZED_PUT)
    SIZED_MEMORY(SIZED_PUT)
    SIZED_VIEWS(SIZED_PUT)
    SIZED_FRAMEBUFFERS(SIZED_PUT)
    SIZED_NUMBERS(SIZED_PUT)
#undef SIZED_PUT
    vk.readback = set->readback;
    vk.readback_pixels = set->readback_pixels;
}

/* Everything in *set freed (empty handles are skipped by Vulkan); the GPU must be done with it */
static void sized_free(struct sized_set *set)
{
#define SIZED_DESTROY_FRAMEBUFFER(name) vkDestroyFramebuffer(vk.device, set->name, NULL);
#define SIZED_DESTROY_VIEW(name) vkDestroyImageView(vk.device, set->name, NULL);
#define SIZED_DESTROY_IMAGE(name) vkDestroyImage(vk.device, set->name, NULL);
#define SIZED_FREE_MEMORY(name) vkFreeMemory(vk.device, set->name, NULL);
    SIZED_FRAMEBUFFERS(SIZED_DESTROY_FRAMEBUFFER)
    SIZED_VIEWS(SIZED_DESTROY_VIEW)
    SIZED_IMAGES(SIZED_DESTROY_IMAGE)
    if (set->readback_pixels)
        vkUnmapMemory(vk.device, set->readback_memory);
    vkDestroyBuffer(vk.device, set->readback, NULL);
    SIZED_MEMORY(SIZED_FREE_MEMORY)
#undef SIZED_DESTROY_FRAMEBUFFER
#undef SIZED_DESTROY_VIEW
#undef SIZED_DESTROY_IMAGE
#undef SIZED_FREE_MEMORY
}

/* Which groups of the set to make again: the ones the init made and the frame uses (taken before the old set is
 * moved out). A group that isn't in use (its init failed part way) isn't made again; its leftovers go with the old
 * set, and nothing reads them (each is checked where it is drawn). */
struct sized_groups {   /* (the target's own group, make_target_sized, is always made: the init needs all of it) */
    int msaa;   /* 1: made again; -1: let go (not even 2 samples fit the new size); 0: not in use */
    uint32_t samples;   /* with msaa 1: the samples it settles on (fewer than now: stepped down) */
    int dof_images, dof_framebuffers, post, after, after_small, effect, heat;
};

static void sized_groups_in_use(struct sized_groups *groups, uint32_t width, uint32_t height)
{
    memset(groups, 0, sizeof *groups);
    groups->msaa = vk.msaa_samples >= 2u && vk.msaa_framebuffer;
    groups->samples = vk.msaa_samples;
    if (groups->msaa) {
        /* as make_msaa_target chooses at init: halved until the device can draw and sample that many and the
         * picture's samples are within ngl_vk's budget (MSAA_MOST_SAMPLES); never more than now (the setting's) */
        VkPhysicalDeviceProperties properties;
        VkSampleCountFlags can;

        vkGetPhysicalDeviceProperties(vk.gpu, &properties);
        can = properties.limits.framebufferColorSampleCounts & properties.limits.framebufferDepthSampleCounts &
              properties.limits.sampledImageDepthSampleCounts;
        while (groups->samples >= 2u &&
               (!(can & groups->samples) || (uint64_t)width * height * groups->samples > MSAA_MOST_SAMPLES))
            groups->samples /= 2u;
        if (groups->samples < 2u)
            groups->msaa = -1;
    }
    groups->dof_images = vk.dof_half != VK_NULL_HANDLE;
    groups->dof_framebuffers = vk.dof_quarter_framebuffer && vk.dof_temp_framebuffer;
    groups->post = vk.post_history != VK_NULL_HANDLE;
    groups->after = vk.after_image != VK_NULL_HANDLE;
    groups->after_small = vk.after_small_image != VK_NULL_HANDLE;
    groups->effect = vk.effect_ready;
    groups->heat = vk.heat_ready && vk.effect_ready;
}

/* The new set at vk.width x vk.height (vk's handles of the set empty), group by group as the init made it; -1 when
 * something can't be made (what was made stays in vk, for sized_take and sized_free) */
static int make_sized(const struct sized_groups *groups)
{
    int after_made;

    if (make_target_sized())    /* the target, its depth and framebuffer, the soft depth, the read-back */
        return -1;
    if (groups->msaa > 0 && make_msaa_sized())
        return -1;
    if (groups->dof_images && make_dof_images())
        return -1;
    if (groups->dof_images && groups->dof_framebuffers && make_dof_framebuffers())
        return -1;
    if (groups->post && make_post_images(groups->after, groups->after_small, 1, &after_made))
        return -1;
    if (groups->effect && (make_effect_images() || make_effect_framebuffer()))
        return -1;
    if (groups->heat && make_heat_sized())
        return -1;
    return 0;
}

/* Every set that reads an image of the set pointed at the new one (the sets not made are left out) */
static void sized_point(void)
{
    soft_depth_point();
    if (vk.msaa_samples >= 2u && vk.msaa_depth_view)
        msaa_point();
    dof_point();
    post_point();
    effect_point();
    heat_point();
    point_image(vk.output_target_set, 0, vk.sampler, vk.target_view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
}

/* [rexglue-native thread2] 2026-11-24: MSAA's parts made for its sample count (the size-free ones: the multisampled
 * pass, the mesh twins, the camo twins), kept aside while a stepped-down set is made */
struct msaa_parts {
    uint32_t samples;
    int coverage;
    VkRenderPass opaque_pass;
    VkPipeline twins[MSAA_TWINS];
    VkPipeline camo[3];
    VkPipeline layer;           /* [acct2-bro] 2026-11-28 proven1128 (3) */
    VkPipeline water[2];        /* oldclasses batch 11 */
};

static void msaa_parts_take(struct msaa_parts *parts)
{
    parts->samples = vk.msaa_samples;
    parts->coverage = vk.msaa_coverage;
    parts->opaque_pass = vk.msaa_opaque_pass;
    vk.msaa_opaque_pass = VK_NULL_HANDLE;
    for (int i = 0; i < MSAA_TWINS; i++) {
        parts->twins[i] = vk.msaa_twin[i];
        vk.msaa_twin[i] = VK_NULL_HANDLE;
    }
    for (int k = 0; k < 3; k++) {
        parts->camo[k] = vk.camo_msaa_pipeline[k];
        vk.camo_msaa_pipeline[k] = VK_NULL_HANDLE;
    }
    parts->layer = vk.layer_msaa_pipeline;     /* [acct2-bro] 2026-11-28 proven1128 (3) */
    vk.layer_msaa_pipeline = VK_NULL_HANDLE;
    for (int k = 0; k < 2; k++) {   /* oldclasses batch 11 */
        parts->water[k] = vk.water_msaa_pipeline[k];
        vk.water_msaa_pipeline[k] = VK_NULL_HANDLE;
    }
}

static void msaa_parts_put(const struct msaa_parts *parts)
{
    vk.msaa_samples = parts->samples;
    vk.msaa_coverage = parts->coverage;
    vk.msaa_opaque_pass = parts->opaque_pass;
    for (int i = 0; i < MSAA_TWINS; i++)
        vk.msaa_twin[i] = parts->twins[i];
    for (int k = 0; k < 3; k++)
        vk.camo_msaa_pipeline[k] = parts->camo[k];
    vk.layer_msaa_pipeline = parts->layer;     /* [acct2-bro] 2026-11-28 proven1128 (3) */
    for (int k = 0; k < 2; k++)     /* oldclasses batch 11 */
        vk.water_msaa_pipeline[k] = parts->water[k];
}

static void msaa_parts_free(struct msaa_parts *parts)
{
    vkDestroyRenderPass(vk.device, parts->opaque_pass, NULL);
    for (int i = 0; i < MSAA_TWINS; i++)
        vkDestroyPipeline(vk.device, parts->twins[i], NULL);
    for (int k = 0; k < 3; k++)
        vkDestroyPipeline(vk.device, parts->camo[k], NULL);
    vkDestroyPipeline(vk.device, parts->layer, NULL);  /* [acct2-bro] 2026-11-28 proven1128 (3) */
    for (int k = 0; k < 2; k++)     /* oldclasses batch 11 */
        vkDestroyPipeline(vk.device, parts->water[k], NULL);
}

/* the stepped-down parts made so far freed (vk's fields emptied for msaa_parts_put) */
static void msaa_parts_free_new(void)
{
    struct msaa_parts made;

    msaa_parts_take(&made);
    msaa_parts_free(&made);
}

/* [win-builds] 2026-11-30 res-fix (ngl_vk.h) */
int ngl_vk_max_target_size(uint32_t *width, uint32_t *height)
{
    if (!vk.device || !vk.gpu)
        return -1;
    device_target_limit(vk.gpu, width, height);
    return 0;
}

/* [rexglue-native thread2] 2026-12-01 first frame (ngl_vk.h): the limit of the GPU ngl_vk_init would pick, before it
 * has started. Everything here is local: a temporary instance and its functions in local pointers (never ngl_vk's
 * own, which ngl_vk_init loads for its instance), destroyed before returning; no device is made. The GPU is
 * choose_gpu's without a window surface: the first of the best type (gpu_type_rank) with a queue that can draw. */
int ngl_vk_query_target_limit(uint32_t *width, uint32_t *height)
{
    VkApplicationInfo app = { VK_STRUCTURE_TYPE_APPLICATION_INFO };
    VkInstanceCreateInfo info = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO };
    VkInstance instance = VK_NULL_HANDLE;
    PFN_vkDestroyInstance destroy_instance;
    PFN_vkEnumeratePhysicalDevices enumerate_gpus;
    PFN_vkGetPhysicalDeviceProperties get_properties;
    PFN_vkGetPhysicalDeviceQueueFamilyProperties get_families;
    VkPhysicalDevice gpus[16];
    uint32_t count = 16, i;
    int best_rank = -1;
    VkResult result;

    if (!width || !height || ngl_vk_open_loader())  /* (no loader: said on stderr once, as for ngl_vk_init) */
        return -1;
    app.pApplicationName = "ngl_vk";
    app.pEngineName = "ngl_vk";
    app.apiVersion = VK_API_VERSION_1_0;
    info.pApplicationInfo = &app;
    if (vkCreateInstance(&info, NULL, &instance) != VK_SUCCESS) {
        fprintf(stderr, "[ngl_vk] no Vulkan instance to ask the GPU's largest target before the start\n");
        return -1;
    }
    destroy_instance = (PFN_vkDestroyInstance)vkGetInstanceProcAddr(instance, "vkDestroyInstance");
    enumerate_gpus = (PFN_vkEnumeratePhysicalDevices)vkGetInstanceProcAddr(instance, "vkEnumeratePhysicalDevices");
    get_properties = (PFN_vkGetPhysicalDeviceProperties)vkGetInstanceProcAddr(instance,
                                                                              "vkGetPhysicalDeviceProperties");
    get_families = (PFN_vkGetPhysicalDeviceQueueFamilyProperties)vkGetInstanceProcAddr(
        instance, "vkGetPhysicalDeviceQueueFamilyProperties");
    if (!destroy_instance)  /* (a loader without it can't be: nothing to free the instance with, so it stays) */
        return -1;
    result = enumerate_gpus && get_properties && get_families ? enumerate_gpus(instance, &count, gpus)
                                                              : VK_ERROR_INITIALIZATION_FAILED;
    for (i = 0; (result == VK_SUCCESS || result == VK_INCOMPLETE) && i < count; i++) {
        VkPhysicalDeviceProperties properties;
        VkQueueFamilyProperties families[16];
        uint32_t family_count = 16, family;
        int rank;

        get_properties(gpus[i], &properties);
        get_families(gpus[i], &family_count, families);
        for (family = 0; family < family_count; family++)
            if (families[family].queueFlags & VK_QUEUE_GRAPHICS_BIT)
                break;
        if (family == family_count)
            continue;
        rank = gpu_type_rank(properties.deviceType);
        if (rank > best_rank) {  /* the first of the best type, as choose_gpu */
            best_rank = rank;
            target_limit_of(&properties, width, height);
        }
    }
    destroy_instance(instance, NULL);
    return best_rank < 0 ? -1 : 0;
}

/* [win-builds] 2026-11-30 res-fix rev 3.2 (ngl_vk.h): the target's size now (the first one may be smaller than asked,
 * fit_first_target) */
int ngl_vk_target_size(uint32_t *width, uint32_t *height)
{
    if (!vk.device)
        return -1;
    *width = vk.width;
    *height = vk.height;
    return 0;
}

int ngl_vk_set_target_size(uint32_t width, uint32_t height)
{
    VkPhysicalDeviceProperties properties;
    struct sized_groups groups;
    struct sized_set old, failed;
    struct msaa_parts old_msaa;
    uint32_t most_width, most_height, old_samples;
    int stepped = 0;

    if (!vk.device) {
        fprintf(stderr, "[ngl_vk] ngl_vk_set_target_size(%u, %u) before ngl_vk_init: the init's size is the "
                "target's\n", width, height);
        return -1;
    }
    target_size_asked = 1;      /* (the port sizes the target: the window copy is one to one from now on) */
    if (width == vk.width && height == vk.height)
        return 0;
    if (vk.recording || vk.low_frame_open) {
        fprintf(stderr, "[ngl_vk] warning: ngl_vk_set_target_size(%u, %u) called inside a frame: the target stays "
                "%u x %u (call it between frames)\n", width, height, vk.width, vk.height);
        return -1;
    }
    vkGetPhysicalDeviceProperties(vk.gpu, &properties);
    most_width = properties.limits.maxImageDimension2D < properties.limits.maxFramebufferWidth
                     ? properties.limits.maxImageDimension2D
                     : properties.limits.maxFramebufferWidth;
    most_height = properties.limits.maxImageDimension2D < properties.limits.maxFramebufferHeight
                      ? properties.limits.maxImageDimension2D
                      : properties.limits.maxFramebufferHeight;
    if (!width || !height || width > most_width || height > most_height) {
        fprintf(stderr, "[ngl_vk] a %u x %u target can't be made (the device allows 1 x 1 to %u x %u): it stays "
                "%u x %u\n", width, height, most_width, most_height, vk.width, vk.height);
        return -1;
    }

    /* the frame in flight reads and writes the old set (and its window copy, in the same commands): its fence, and
     * the last ngl_vk_output's; nothing else of ngl_vk's is on the GPU (one frame in flight) */
    finish_frame();
    if (vk.output_pending) {
        if (vkWaitForFences(vk.device, 1, &vk.output_done, VK_TRUE, WAIT_NS) != VK_SUCCESS) {
            fprintf(stderr, "[ngl_vk] the last output didn't finish: the target stays %u x %u\n", vk.width,
                    vk.height);
            return -1;
        }
        vk.output_pending = 0;
    }

    sized_groups_in_use(&groups, width, height);
    old_samples = vk.msaa_samples;
    /* MSAA stepped down: a multisampled pass, twins and camo twins at the new count first (the old ones kept aside
     * until all of the new set is made) */
    if (groups.msaa > 0 && groups.samples != vk.msaa_samples) {
        msaa_parts_take(&old_msaa);
        stepped = 1;
        vk.msaa_samples = groups.samples;
        if (make_msaa_opaque_pass() || msaa_make_twins()) {
            msaa_parts_free_new();
            msaa_parts_put(&old_msaa);
            fprintf(stderr, "[ngl_vk] rn113: MSAA x%u's passes and pipelines couldn't be made for a %u x %u target: "
                    "it stays %u x %u\n", groups.samples, width, height, vk.width, vk.height);
            return -1;
        }
        make_camo_pipelines(1);     /* (one not made: that culling's camo is left out of the first half, as at init) */
    }
    sized_take(&old);
    vk.width = width;
    vk.height = height;
    if (make_sized(&groups)) {
        sized_take(&failed);
        sized_free(&failed);
        sized_put(&old);        /* (its sizes too: vk.width and vk.height are the old ones again) */
        if (stepped) {
            msaa_parts_free_new();
            msaa_parts_put(&old_msaa);
        }
        fprintf(stderr, "[ngl_vk] a %u x %u target couldn't all be made: it stays %u x %u\n", width, height,
                vk.width, vk.height);
        return -1;
    }
    sized_point();
    sized_free(&old);
    if (stepped)
        msaa_parts_free(&old_msaa);
    if (groups.msaa < 0)        /* (its images went with the old set; its passes, pipelines and set go now) */
        msaa_free();
    /* the samples MSAA settled on, once a resize (the owner chose MSAA for Call of Duty 3's anti-aliasing: a size
     * too large for it is said, never silent) */
    if (groups.msaa > 0)
        fprintf(stderr, "[ngl_vk] rn113: MSAA x%u at %u x %u%s\n", vk.msaa_samples, vk.width, vk.height,
                stepped ? " (stepped down: more samples are over the device's or ngl_vk's limit at this size)" : "");
    else if (groups.msaa < 0)
        fprintf(stderr, "[ngl_vk] rn113: MSAA x%u can't hold a %u x %u picture even at 2 samples: let go, drawn "
                "with one sample\n", old_samples, vk.width, vk.height);

    /* what pointed at the old set or held its pictures starts over */
    window_ramp_free();                         /* remade at the next window copy, at the new size */
    window_fx.target_view = VK_NULL_HANDLE;     /* its set pointed at the target again when next read */
    vk.drawn = 0;               /* nothing to output or read back until the next draw (the new target is undefined) */
    vk.read_back = 0;
    vk.soft_ready = 0;          /* the new images' layouts are undefined: put in their sampled layouts again */
    vk.history_layout_ok = 0;
    vk.heat_layout_ok = 0;
    vk.history_frame = 0;       /* no last frame (motion blur, NGL_VK_LAST_FRAME) */
    vk.after_frame = 0;         /* the afterimage's kept picture starts as the next frame's */
    /* the depth probes: results not yet read were read at the old size; the points given for the next draw stay */
    vk.probe_slot_state[0] = vk.probe_slot_state[1] = PROBE_FREE;
    vk.probe_slot_count[0] = vk.probe_slot_count[1] = 0;
    vk.probe_depth_count = 0;
    fprintf(stderr, "[ngl_vk] the target is now %u x %u (was %u x %u)\n", vk.width, vk.height, old.width,
            old.height);
    return 0;
}
