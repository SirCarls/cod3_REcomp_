/* Part of ngl_vk.c (included there, in order; lines 2120-2265 of the one-file version): submitting a frame, waiting for the GPU, making the device. */

/* Submits one batch to the queue, held through the owner's lock on a borrowed device. */
static VkResult submit_to_queue(const VkSubmitInfo *submit, VkFence fence)
{
    VkQueue queue = vk.queue;
    VkResult result;

    if (vk.queue_lock)
        queue = (VkQueue)vk.queue_lock(vk.queue_user);
    result = vkQueueSubmit(queue, 1, submit, fence);
    if (vk.queue_unlock)
        vk.queue_unlock(vk.queue_user);
    f1_device_lost(result, "a submit");     /* [thread2] tr7 F1: (nothing without it) */
    return result;
}

/* Waits until the GPU has done all of ngl_vk's work: the whole device when it is ngl_vk's, the shared queue (where
 * all of ngl_vk's work goes) when it is borrowed, since waiting for a device needs every one of its queues held. */
static void wait_until_idle(void)
{
    if (!vk.borrowed) {
        vkDeviceWaitIdle(vk.device);
        return;
    }
    vkQueueWaitIdle((VkQueue)vk.queue_lock(vk.queue_user));
    vk.queue_unlock(vk.queue_user);
}

/* On a borrowed device a draw doesn't wait for the GPU: the CPU goes on with the game's next frame while the GPU
 * draws this one. The next call that writes memory the GPU may still be reading (the quads, a frame's corners and
 * lights, the shadow's and the grass's constants, the picture) or records into the draws' command buffer waits for
 * it first, here. */
static void probe_publish(void);    /* [rexglue-native thread2] 2026-11-24: depth probes (ngl_vk_probe_depth) */
static void zprobe_publish(void);   /* [rexglue-native thread2] 2026-12-01 weapon-p1: the one-pixel depth probe */

static void finish_frame(void)
{
    uint64_t started;
    VkResult waited;

    if (!vk.frame_pending)
        return;
    started = now_ns();
    waited = vkWaitForFences(vk.device, 1, &vk.done, VK_TRUE, WAIT_NS);
    if (waited != VK_SUCCESS)
        fprintf(stderr, "[ngl_vk] the last frame took over %llu s on the GPU\n", WAIT_NS / 1000000000ull);
    f1_device_lost(waited, "the frame's fence");    /* [thread2] tr7 F1 (nothing without it) */
    vk.gpu_wait_ns += now_ns() - started;
    vk.gpu_waits++;
    vk.frame_pending = 0;
    probe_publish();    /* [rexglue-native thread2] 2026-11-24: that frame's depth probes are in */
    zprobe_publish();   /* [rexglue-native thread2] 2026-12-01 weapon-p1: and its one-pixel probe's fragments */
}

uint64_t ngl_vk_take_gpu_wait(uint32_t *waits)
{
    uint64_t waited = vk.gpu_wait_ns;

    if (waits)
        *waits = vk.gpu_waits;
    vk.gpu_wait_ns = 0;
    vk.gpu_waits = 0;
    return waited;
}

static int make_device(void)
{
    VkDeviceQueueCreateInfo queue_info = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO };
    VkDeviceCreateInfo info = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO };
    float priority = 1.0f;
    VkPhysicalDeviceFeatures gpu_features, asked_features;     /* [acct2-bro] 2026-11-12: anisotropy */

    queue_info.queueFamilyIndex = vk.queue_family;
    queue_info.queueCount = 1;
    queue_info.pQueuePriorities = &priority;
    info.queueCreateInfoCount = 1;
    info.pQueueCreateInfos = &queue_info;
    if (vk.surface) {
        static const char *const swapchain_extension[] = { VK_KHR_SWAPCHAIN_EXTENSION_NAME };

        info.enabledExtensionCount = 1;
        info.ppEnabledExtensionNames = swapchain_extension;
    }
    /* [acct2-bro] 2026-11-12: with anisotropy asked for (ngl_vk_set_anisotropy), the device's samplerAnisotropy
     * feature on when the GPU has it; no other feature, as before */
    /* [rexglue-native thread2] 2026-12-01 weapon-p1: or with ngl_vk_set_anisotropy_floor called (the game's own
     * per-texture anisotropy, and the player's setting followed live) */
    if (anisotropy_asked > 1.0f || anisotropy_floor_asked) {
        vkGetPhysicalDeviceFeatures(vk.gpu, &gpu_features);
        if (gpu_features.samplerAnisotropy) {
            memset(&asked_features, 0, sizeof asked_features);
            asked_features.samplerAnisotropy = VK_TRUE;
            info.pEnabledFeatures = &asked_features;
            vk.anisotropy_feature = 1;
        }
    }
    /* [acct2-bro] 2026-11-22 rn114: with the effect count asked for, exact counts (occlusionQueryPrecise) when
     * the GPU has them; else the count may only say "some" */
    if (effect_count_wanted) {
        vkGetPhysicalDeviceFeatures(vk.gpu, &gpu_features);
        if (gpu_features.occlusionQueryPrecise) {
            if (!info.pEnabledFeatures)
                memset(&asked_features, 0, sizeof asked_features);
            asked_features.occlusionQueryPrecise = VK_TRUE;
            info.pEnabledFeatures = &asked_features;
            vk.effect_query_flags = VK_QUERY_CONTROL_PRECISE_BIT;
        }
    }
    /* [acct2-bro] 2026-11-23 c3camo v2: with block textures asked for (ngl_vk_set_block_textures), the device's
     * textureCompressionBC feature on when the GPU has it and samples BC7; never asked: nothing here, the device as
     * before */
    if (block_textures_asked) {
        vkGetPhysicalDeviceFeatures(vk.gpu, &gpu_features);
        if (gpu_features.textureCompressionBC && block_format_sampled(VK_FORMAT_BC7_UNORM_BLOCK)) {
            if (!info.pEnabledFeatures)
                memset(&asked_features, 0, sizeof asked_features);
            asked_features.textureCompressionBC = VK_TRUE;
            info.pEnabledFeatures = &asked_features;
            vk.block_textures = 1;
        }
    }
    /* [rexglue-native thread2] 2026-12-01 weapon-p1: the depth probe asked for before the start (debug): stores from
     * fragment shaders when the GPU has them; never asked: the device as before */
    if (zprobe_asked_before_init) {
        vkGetPhysicalDeviceFeatures(vk.gpu, &gpu_features);
        if (gpu_features.fragmentStoresAndAtomics) {
            if (!info.pEnabledFeatures)
                memset(&asked_features, 0, sizeof asked_features);
            asked_features.fragmentStoresAndAtomics = VK_TRUE;
            info.pEnabledFeatures = &asked_features;
            vk.enabled_features.fragmentStoresAndAtomics = VK_TRUE;
        }
    }
    f1_device(&info);      /* [thread2] tr7 F1: fault report, checkpoints (none without) */
    CHECK(vkCreateDevice(vk.gpu, &info, NULL, &vk.device));
    /* [rexglue-native thread2] 2026-12-01 vkstart */
    renderer.startup_log.step("the device made; its functions, queue and commands");
    if (ngl_vk_load_device(vk.device)) {   /* [rexglue-native] 2026-11-09: its functions, from its driver */
        if (vkDestroyDevice)
            vkDestroyDevice(vk.device, NULL);
        vk.device = VK_NULL_HANDLE;
        return -1;
    }
    vkGetDeviceQueue(vk.device, vk.queue_family, 0, &vk.queue);
    f1_after_device(&info);     /* [thread2] tr7 F1 */
    return make_commands();
}
