/* Part of ngl_vk.c (included there, in order; lines 1653-2119 of the one-file version): the F1 debug probe that reports why a device was lost. */

/* ---------------------------------------------------------------------------------------------------------------
 * [rexglue-native thread2] 2026-12-01 tr7 F1 probe (PRIVATE, not for landing; ngl_vk.h ngl_vk_set_f1_probe; FOLIAGE.md
 * section 13). rn113a/b's multisampled grass twin lost the device (x243-x246) and nothing named why: x245's summary
 * counted the layer's messages in stdout.txt, where the SDK's messenger never writes (its "Vulkan Error
 * ({ Validation }" lines are in the game's log), and no fault report or checkpoint was ever asked for. Everything
 * here is off (f1.switches 0) unless the game asks for it, so no other game and no default start sees a change. */
#define F1_ON(bit) ((f1.switches & (bit)) != 0u)
#define F1_MESSAGES_SHOWN 400u           /* the layer's messages written out; after that only counted */
#define F1_FAULT_ENTRIES 16u             /* address and vendor entries of a fault report shown */
#define F1_CHECKPOINTS 32u               /* checkpoints shown after a loss */
/* a checkpoint's marker: what (the top 4 bits), the probe's frame (12 bits), and the view and patch (16 bits) */
enum { F1_MARK_FIRST_HALF = 1, F1_MARK_GRASS = 2, F1_MARK_GRASS_DONE = 3 };

static struct {
    uint32_t switches;                      /* NGL_VK_F1_* (ngl_vk_set_f1_probe) */
    uint32_t grass_draw_limit;              /* candidate 4: patch draws a view in the twin (0: all) */
    const char *layer_state;                /* why the layer is or isn't loaded, for the line said once made */
    int layer_named;                        /* the own instance was asked with the layer by name */
    int gpu_assisted;                       /* and with VK_EXT_validation_features' GPU-assisted checks */
    VkDebugUtilsMessengerEXT messenger;
    PFN_vkDestroyDebugUtilsMessengerEXT destroy_messenger;
    volatile uint32_t messages;             /* the layer's messages so far (any thread; a count for a log only) */
    PFN_vkGetDeviceFaultInfoEXT get_fault;  /* set: the device was made with VK_EXT_device_fault */
    PFN_vkCmdSetCheckpointNV set_checkpoint;            /* set: made with VK_NV_device_diagnostic_checkpoints */
    PFN_vkGetQueueCheckpointDataNV get_checkpoints;
    VkPhysicalDeviceFaultFeaturesEXT fault_features;    /* chained into the device's create info */
    const char *device_extensions[8];
    uint32_t frame;                         /* multisampled frames so far (the markers' frame) */
    uint32_t grass_view;                    /* the grass view being drawn (the markers' view) */
    int loss_told;
    VkPipeline grass_twin;                  /* GRASS_TWIN: the grass pipeline's multisampled twin */
    VkRenderPass grass_twin_pass;           /* the pass and samples it was made for (PASS_CHECK) */
    uint32_t grass_twin_samples;
    int grass_twin_told;
    VkBuffer grass_list;                    /* GRASS_LIST: the strips as a triangle list */
    VkDeviceMemory grass_list_memory;
    uint32_t *grass_list_prefix;            /* [n]: the list's indices for the strips' first n indices */
    uint32_t grass_list_strip_count;        /* the strips' index count it was made from */
} f1;

void ngl_vk_set_f1_probe(uint32_t switches, uint32_t grass_draw_limit)
{
    if (vk.device)      /* (after the start the instance and device are made: only the next start takes it) */
        return;
    f1.switches = switches;
    f1.grass_draw_limit = grass_draw_limit;
    if (switches)
        fprintf(stderr, "[ngl_vk] F1 probe: switches 0x%03x, grass draws a view %u (0: all)\n", switches,
                grass_draw_limit);
}

static VKAPI_ATTR VkBool32 VKAPI_CALL f1_message(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
                                                    VkDebugUtilsMessageTypeFlagsEXT types,
                                                    const VkDebugUtilsMessengerCallbackDataEXT *data, void *user)
{
    const uint32_t seen = ++f1.messages;

    (void)types;
    (void)user;
    if (seen <= F1_MESSAGES_SHOWN && data && data->pMessage)
        fprintf(stderr, "[ngl_vk] validation (%s): %s\n",
                severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT ? "error"
                : severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT ? "warning" : "info",
                data->pMessage);
    return VK_FALSE;    /* the call goes on, as without the layer */
}

/* Whether the loader lists an instance layer, or an instance extension (of a layer when `layer` is given). */
static int f1_has_layer(const char *name)
{
    PFN_vkEnumerateInstanceLayerProperties list =
        (PFN_vkEnumerateInstanceLayerProperties)vkGetInstanceProcAddr(VK_NULL_HANDLE,
                                                                     "vkEnumerateInstanceLayerProperties");
    VkLayerProperties layers[64];
    uint32_t count = 64;

    if (!list || (list(&count, layers) != VK_SUCCESS && count == 0))
        return 0;
    for (uint32_t i = 0; i < count; i++)
        if (!strcmp(layers[i].layerName, name))
            return 1;
    return 0;
}

static int f1_has_instance_extension(const char *layer, const char *name)
{
    PFN_vkEnumerateInstanceExtensionProperties list =
        (PFN_vkEnumerateInstanceExtensionProperties)vkGetInstanceProcAddr(VK_NULL_HANDLE,
                                                                         "vkEnumerateInstanceExtensionProperties");
    VkExtensionProperties extensions[128];
    uint32_t count = 128;

    if (!list || (list(layer, &count, extensions) != VK_SUCCESS && count == 0))
        return 0;
    for (uint32_t i = 0; i < count; i++)
        if (!strcmp(extensions[i].extensionName, name))
            return 1;
    return 0;
}

/* The instance's create info: the given extensions (the window's, or none), and with VALIDATION the layer, the
 * debug messenger's extension and (GPU_ASSISTED) its checks. With no switch: exactly the given extensions. */
static void f1_instance(VkInstanceCreateInfo *info, VkApplicationInfo *app, const char *const *given,
                           uint32_t given_count)
{
    static const char *const layer[] = { "VK_LAYER_KHRONOS_validation" };
    static const char *extensions[24];
    static const VkValidationFeatureEnableEXT checks[] = { VK_VALIDATION_FEATURE_ENABLE_GPU_ASSISTED_EXT };
    static VkValidationFeaturesEXT features = { VK_STRUCTURE_TYPE_VALIDATION_FEATURES_EXT };
    uint32_t count = 0;

    info->enabledExtensionCount = given_count;
    info->ppEnabledExtensionNames = given;
    if (!F1_ON(NGL_VK_F1_VALIDATION | NGL_VK_F1_GPU_ASSISTED | NGL_VK_F1_DEVICE_FAULT | NGL_VK_F1_CHECKPOINTS))
        return;
    /* GPU-assisted checks and VK_EXT_device_fault want Vulkan 1.1 (the layer's GPU-AV; device_fault's
     * vkGetPhysicalDeviceFeatures2); ngl_vk itself calls only 1.0 functions */
    if (F1_ON(NGL_VK_F1_GPU_ASSISTED | NGL_VK_F1_DEVICE_FAULT))
        app->apiVersion = VK_API_VERSION_1_1;
    if (!F1_ON(NGL_VK_F1_VALIDATION))
        return;
    f1.layer_named = f1.gpu_assisted = 0;
    if (!f1_has_layer(layer[0])) {
        f1.layer_state = "not installed (the loader lists no VK_LAYER_KHRONOS_validation)";
        return;
    }
    for (uint32_t i = 0; i < given_count && count < 20; i++)
        extensions[count++] = given[i];
    if (f1_has_instance_extension(layer[0], VK_EXT_DEBUG_UTILS_EXTENSION_NAME) ||
        f1_has_instance_extension(NULL, VK_EXT_DEBUG_UTILS_EXTENSION_NAME))
        extensions[count++] = VK_EXT_DEBUG_UTILS_EXTENSION_NAME;
    if (F1_ON(NGL_VK_F1_GPU_ASSISTED) &&
        f1_has_instance_extension(layer[0], VK_EXT_VALIDATION_FEATURES_EXTENSION_NAME)) {
        extensions[count++] = VK_EXT_VALIDATION_FEATURES_EXTENSION_NAME;
        features.enabledValidationFeatureCount = 1;
        features.pEnabledValidationFeatures = checks;
        info->pNext = &features;
        f1.gpu_assisted = 1;
    } else {
        info->pNext = NULL;
    }
    info->enabledLayerCount = 1;
    info->ppEnabledLayerNames = layer;
    info->enabledExtensionCount = count;
    info->ppEnabledExtensionNames = extensions;
    f1.layer_named = 1;
    f1.layer_state = "named at vkCreateInstance";
}

/* After ngl_vk's own instance is made: the layer's line, and its messenger (the layer's messages to stderr). */
static void f1_after_instance(void)
{
    VkDebugUtilsMessengerCreateInfoEXT info = { VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT };
    PFN_vkCreateDebugUtilsMessengerEXT create;

    if (!F1_ON(NGL_VK_F1_VALIDATION))
        return;
    /* the loader refuses an instance whose named layer it can't load, so a made one with the layer has it */
    fprintf(stderr, "[ngl_vk] F1 probe: validation layer loaded: %d (%s; GPU-assisted %s)\n", f1.layer_named,
            f1.layer_state ? f1.layer_state : "not asked", f1.gpu_assisted ? "on" : "off");
    if (!f1.layer_named)
        return;
    create = (PFN_vkCreateDebugUtilsMessengerEXT)vkGetInstanceProcAddr(vk.instance, "vkCreateDebugUtilsMessengerEXT");
    f1.destroy_messenger =
        (PFN_vkDestroyDebugUtilsMessengerEXT)vkGetInstanceProcAddr(vk.instance, "vkDestroyDebugUtilsMessengerEXT");
    info.messageSeverity =
        VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
    info.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                       VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
    info.pfnUserCallback = f1_message;
    if (!create || create(vk.instance, &info, NULL, &f1.messenger) != VK_SUCCESS) {
        f1.messenger = VK_NULL_HANDLE;
        fprintf(stderr, "[ngl_vk] F1 probe: no debug messenger: the layer's messages go to its own default (stdout)\n");
    }
}

/* On a borrowed device the instance and device are their owner's: say what can't be asked here and why. */
static void f1_on_borrowed(void)
{
    if (!f1.switches)
        return;
    fprintf(stderr, "[ngl_vk] F1 probe: on the window's device: the layer is the SDK's to load "
            "(vulkan_validation_enabled; the system %s VK_LAYER_KHRONOS_validation; its messages in the game's log as "
            "\"Vulkan Error ({ Validation }\"), device fault and checkpoints can't be turned on here "
            "(cod3_native_shared_device false gives ngl_vk its own device)\n",
            f1_has_layer("VK_LAYER_KHRONOS_validation") ? "has" : "lacks");
}

static int f1_has_device_extension(const char *name)
{
    return gpu_has_device_extension(vk.gpu, name);
}

/* ngl_vk's own device's create info: DEVICE_FAULT's and CHECKPOINTS' extensions when the GPU has them, after the
 * ones given (the swapchain's). With neither switch: unchanged. */
static void f1_device(VkDeviceCreateInfo *info)
{
    PFN_vkGetPhysicalDeviceFeatures2 features2;
    VkPhysicalDeviceFeatures2 asked = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
    uint32_t count = 0;

    if (!F1_ON(NGL_VK_F1_DEVICE_FAULT | NGL_VK_F1_CHECKPOINTS))
        return;
    for (uint32_t i = 0; i < info->enabledExtensionCount && count < 6; i++)
        f1.device_extensions[count++] = info->ppEnabledExtensionNames[i];
    if (F1_ON(NGL_VK_F1_DEVICE_FAULT) && f1_has_device_extension(VK_EXT_DEVICE_FAULT_EXTENSION_NAME)) {
        features2 =
            (PFN_vkGetPhysicalDeviceFeatures2)vkGetInstanceProcAddr(vk.instance, "vkGetPhysicalDeviceFeatures2");
        memset(&f1.fault_features, 0, sizeof f1.fault_features);
        f1.fault_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FAULT_FEATURES_EXT;
        asked.pNext = &f1.fault_features;
        if (features2)
            features2(vk.gpu, &asked);
        if (f1.fault_features.deviceFault) {
            f1.fault_features.pNext = (void *)info->pNext;
            f1.fault_features.deviceFaultVendorBinary = VK_FALSE;   /* (the report's text and codes are enough) */
            info->pNext = &f1.fault_features;
            f1.device_extensions[count++] = VK_EXT_DEVICE_FAULT_EXTENSION_NAME;
        }
    }
    if (F1_ON(NGL_VK_F1_CHECKPOINTS) &&
        f1_has_device_extension(VK_NV_DEVICE_DIAGNOSTIC_CHECKPOINTS_EXTENSION_NAME))
        f1.device_extensions[count++] = VK_NV_DEVICE_DIAGNOSTIC_CHECKPOINTS_EXTENSION_NAME;
    info->enabledExtensionCount = count;
    info->ppEnabledExtensionNames = f1.device_extensions;
}

static int f1_device_has(const VkDeviceCreateInfo *info, const char *name)
{
    for (uint32_t i = 0; i < info->enabledExtensionCount; i++)
        if (!strcmp(info->ppEnabledExtensionNames[i], name))
            return 1;
    return 0;
}

static void f1_after_device(const VkDeviceCreateInfo *info)
{
    if (!F1_ON(NGL_VK_F1_DEVICE_FAULT | NGL_VK_F1_CHECKPOINTS))
        return;
    if (f1_device_has(info, VK_EXT_DEVICE_FAULT_EXTENSION_NAME))
        f1.get_fault = (PFN_vkGetDeviceFaultInfoEXT)vkGetDeviceProcAddr(vk.device, "vkGetDeviceFaultInfoEXT");
    if (f1_device_has(info, VK_NV_DEVICE_DIAGNOSTIC_CHECKPOINTS_EXTENSION_NAME)) {
        f1.set_checkpoint = (PFN_vkCmdSetCheckpointNV)vkGetDeviceProcAddr(vk.device, "vkCmdSetCheckpointNV");
        f1.get_checkpoints =
            (PFN_vkGetQueueCheckpointDataNV)vkGetDeviceProcAddr(vk.device, "vkGetQueueCheckpointDataNV");
        if (!f1.get_checkpoints)
            f1.set_checkpoint = NULL;
    }
    fprintf(stderr, "[ngl_vk] F1 probe: device fault report %s, checkpoints %s\n",
            f1.get_fault ? "on" : F1_ON(NGL_VK_F1_DEVICE_FAULT) ? "not on this GPU" : "not asked",
            f1.set_checkpoint ? "on" : F1_ON(NGL_VK_F1_CHECKPOINTS) ? "not on this GPU" : "not asked");
}

static void f1_checkpoint(uint32_t what, uint32_t which)
{
    if (f1.set_checkpoint)
        f1.set_checkpoint(vk.commands, (void *)(uintptr_t)(what << 28 | (f1.frame & 0xFFFu) << 16 |
                                                              (which & 0xFFFFu)));
}

static const char *f1_mark_name(uint32_t what)
{
    return what == F1_MARK_FIRST_HALF ? "multisampled half begun"
         : what == F1_MARK_GRASS ? "grass twin draw (view << 12 | patch)"
         : what == F1_MARK_GRASS_DONE ? "grass twin done (view)" : "?";
}

/* At the first device loss (a submit or a fence wait said VK_ERROR_DEVICE_LOST): the fault report and the last
 * checkpoints, once. */
static void f1_device_lost(VkResult result, const char *where)
{
    if (!f1.switches || result != VK_ERROR_DEVICE_LOST || f1.loss_told)
        return;
    f1.loss_told = 1;
    fprintf(stderr, "[ngl_vk] F1 probe: device lost (%s), multisampled frame %u, grass twin %s, validation messages "
            "%u\n", where, f1.frame, f1.grass_twin ? "in use" : "not in use", f1.messages);
    if (f1.get_fault) {
        VkDeviceFaultCountsEXT counts = { VK_STRUCTURE_TYPE_DEVICE_FAULT_COUNTS_EXT };
        VkDeviceFaultInfoEXT info = { VK_STRUCTURE_TYPE_DEVICE_FAULT_INFO_EXT };
        VkDeviceFaultAddressInfoEXT addresses[F1_FAULT_ENTRIES];
        VkDeviceFaultVendorInfoEXT vendors[F1_FAULT_ENTRIES];
        VkResult got = f1.get_fault(vk.device, &counts, NULL);

        if (got == VK_SUCCESS || got == VK_INCOMPLETE) {
            fprintf(stderr, "[ngl_vk] F1 probe: fault report: %u addresses, %u vendor entries\n",
                    counts.addressInfoCount, counts.vendorInfoCount);
            if (counts.addressInfoCount > F1_FAULT_ENTRIES)
                counts.addressInfoCount = F1_FAULT_ENTRIES;
            if (counts.vendorInfoCount > F1_FAULT_ENTRIES)
                counts.vendorInfoCount = F1_FAULT_ENTRIES;
            counts.vendorBinarySize = 0;
            info.pAddressInfos = addresses;
            info.pVendorInfos = vendors;
            got = f1.get_fault(vk.device, &counts, &info);
        }
        if (got != VK_SUCCESS && got != VK_INCOMPLETE) {
            fprintf(stderr, "[ngl_vk] F1 probe: vkGetDeviceFaultInfoEXT failed (%d)\n", (int)got);
        } else {
            fprintf(stderr, "[ngl_vk] F1 probe: fault: %s\n", info.description);
            for (uint32_t i = 0; i < counts.addressInfoCount; i++)
                fprintf(stderr, "[ngl_vk] F1 probe: fault address %u: type %d, 0x%016llx (+-0x%llx)\n", i,
                        (int)addresses[i].addressType, (unsigned long long)addresses[i].reportedAddress,
                        (unsigned long long)addresses[i].addressPrecision);
            for (uint32_t i = 0; i < counts.vendorInfoCount; i++)
                fprintf(stderr, "[ngl_vk] F1 probe: fault vendor %u: %s (code 0x%llx, data 0x%llx)\n", i,
                        vendors[i].description, (unsigned long long)vendors[i].vendorFaultCode,
                        (unsigned long long)vendors[i].vendorFaultData);
        }
    }
    if (f1.get_checkpoints && vk.queue) {
        VkCheckpointDataNV points[F1_CHECKPOINTS];
        uint32_t count = F1_CHECKPOINTS;

        for (uint32_t i = 0; i < F1_CHECKPOINTS; i++) {
            points[i].sType = VK_STRUCTURE_TYPE_CHECKPOINT_DATA_NV;
            points[i].pNext = NULL;
        }
        f1.get_checkpoints(vk.queue, &count, points);
        fprintf(stderr, "[ngl_vk] F1 probe: %u checkpoints\n", count);
        for (uint32_t i = 0; i < count && i < F1_CHECKPOINTS; i++) {
            const uint32_t mark = (uint32_t)(uintptr_t)points[i].pCheckpointMarker;

            fprintf(stderr, "[ngl_vk] F1 probe: checkpoint at stage 0x%x: %s, frame %u, %u (0x%04x)\n",
                    (unsigned)points[i].stage, f1_mark_name(mark >> 28), (mark >> 16) & 0xFFFu, mark & 0xFFFFu,
                    mark & 0xFFFFu);
        }
    }
}

/* GRASS_LIST: the strips (0xFFFF between blades) as a triangle list, and for every count of the strips' first
 * indices (a patch draws a prefix) how many of the list's indices those make. Called with the grass's mesh. */
static void f1_grass_list(const uint16_t *indices, uint32_t index_count)
{
    uint16_t *list = NULL;
    void *mapped = NULL;
    uint32_t made = 0, run = 0;

    if (!F1_ON(NGL_VK_F1_GRASS_TWIN) || !F1_ON(NGL_VK_F1_GRASS_LIST) || f1.grass_list || !index_count)
        return;
    list = (uint16_t *)malloc((size_t)index_count * 3u * sizeof *list);
    f1.grass_list_prefix = (uint32_t *)malloc(((size_t)index_count + 1u) * sizeof *f1.grass_list_prefix);
    if (!list || !f1.grass_list_prefix)
        goto failed;
    f1.grass_list_prefix[0] = 0;
    for (uint32_t i = 0; i < index_count; i++) {
        if (indices[i] == 0xFFFFu) {
            run = 0;                /* a new strip */
        } else if (++run >= 3u) {   /* a strip's triangle i-2, i-1, i, every second one turned (as Vulkan's) */
            const uint16_t a = indices[i - 2], b = indices[i - 1], c = indices[i];

            if (a != b && b != c && a != c) {   /* (a strip's joins have no area: left out) */
                list[made++] = (run & 1u) ? a : b;
                list[made++] = (run & 1u) ? b : a;
                list[made++] = c;
            }
        }
        f1.grass_list_prefix[i + 1] = made;
    }
    if (!made || make_host_buffer((VkDeviceSize)made * sizeof *list, VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
                                  &f1.grass_list, &f1.grass_list_memory, &mapped))
        goto failed;
    memcpy(mapped, list, (size_t)made * sizeof *list);
    f1.grass_list_strip_count = index_count;
    free(list);
    fprintf(stderr, "[ngl_vk] F1 probe: grass as a list: %u strip indices, %u list indices\n", index_count, made);
    return;
failed:
    free(list);
    free(f1.grass_list_prefix);
    f1.grass_list_prefix = NULL;
    f1.grass_list = VK_NULL_HANDLE;
    fprintf(stderr, "[ngl_vk] F1 probe: no grass list: the twin draws the strips\n");
}

/* GRASS_TWIN: the grass pipeline's multisampled twin (x246's stage 4), made right after it from the same create info
 * with MSAA's samples and the multisampled pass, and the candidates' switches in it only. */
static void f1_make_grass_twin(const VkGraphicsPipelineCreateInfo *made_from)
{
    VkGraphicsPipelineCreateInfo info = *made_from;
    VkPipelineMultisampleStateCreateInfo multisample = *made_from->pMultisampleState;
    VkPipelineInputAssemblyStateCreateInfo assembly = *made_from->pInputAssemblyState;
    VkPipelineShaderStageCreateInfo stages[2];
    const VkSpecializationMapEntry entries[3] = { { 2, 0, sizeof(int32_t) }, { 3, sizeof(int32_t), sizeof(int32_t) },
                                                  { 4, 2 * sizeof(int32_t), sizeof(int32_t) } };  /* tr8: 4 */
    int32_t values[3];
    VkSpecializationInfo special = { 3, entries, sizeof values, values };

    if (!F1_ON(NGL_VK_F1_GRASS_TWIN) || made_from->stageCount != 2u)
        return;
    if (f1.grass_twin) {     /* (made again with the grass: rz's apply_reversed_depth, the GPU idle) */
        vkDestroyPipeline(vk.device, f1.grass_twin, NULL);
        f1.grass_twin = VK_NULL_HANDLE;
    }
    if (vk.msaa_samples < 2u || !vk.msaa_opaque_pass) {
        fprintf(stderr, "[ngl_vk] F1 probe: no grass twin: MSAA isn't in use\n");
        return;
    }
    values[0] = F1_ON(NGL_VK_F1_FINITE) ? 1 : 0;
    values[1] = F1_ON(NGL_VK_F1_NO_VERTEX_TEXTURES) ? 1 : 0;
    values[2] = grass_plain_built ? 1 : 0;      /* [thread2] tr8: the one-sample grass's multiply (PLAIN_MULTIPLY) */
    memcpy(stages, made_from->pStages, sizeof stages);
    stages[0].pSpecializationInfo = &special;       /* (grass.vert: PROBE_FINITE 2, PROBE_NO_VERTEX_TEXTURES 3) */
    multisample.rasterizationSamples = (VkSampleCountFlagBits)vk.msaa_samples;
    if (F1_ON(NGL_VK_F1_GRASS_LIST)) {
        assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        assembly.primitiveRestartEnable = VK_FALSE;
    }
    info.pStages = stages;
    info.pMultisampleState = &multisample;
    info.pInputAssemblyState = &assembly;
    info.renderPass = vk.msaa_opaque_pass;
    if (renderer.pipeline_cache.make_pipelines(1, &info, NULL, &f1.grass_twin) != VK_SUCCESS) {
        f1.grass_twin = VK_NULL_HANDLE;
        fprintf(stderr, "[ngl_vk] F1 probe: the grass twin couldn't be made\n");
        return;
    }
    f1.grass_twin_pass = vk.msaa_opaque_pass;
    f1.grass_twin_samples = vk.msaa_samples;
    fprintf(stderr, "[ngl_vk] F1 probe: grass twin made: %u samples, %s, finite %s, vertex textures %s\n",
            vk.msaa_samples, F1_ON(NGL_VK_F1_GRASS_LIST) ? "a list" : "strips with restart",
            values[0] ? "forced" : "as the game", values[1] ? "none" : "read");
}

/* Whether this grass draw goes into the samples with the twin: inside the multisampled half (the twins in their
 * places), the twin made, a list there when one is asked for, and (PASS_CHECK) made for this pass and samples. */
static int f1_grass_in_samples(void)
{
    if (!f1.grass_twin || !vk.msaa_swapped)
        return 0;
    if (F1_ON(NGL_VK_F1_GRASS_LIST) && !f1.grass_list) {
        if (!f1.grass_twin_told++)
            fprintf(stderr, "[ngl_vk] F1 probe: the grass twin is a list but no list was made: not drawn\n");
        return 0;
    }
    if (F1_ON(NGL_VK_F1_PASS_CHECK) &&
        (f1.grass_twin_pass != vk.msaa_opaque_pass || f1.grass_twin_samples != vk.msaa_samples)) {
        if (!f1.grass_twin_told++)
            fprintf(stderr, "[ngl_vk] F1 probe: pass check: the twin was made for pass %p at %u samples, the pass is "
                    "%p at %u: not drawn\n", (void *)(uintptr_t)f1.grass_twin_pass, f1.grass_twin_samples,
                    (void *)(uintptr_t)vk.msaa_opaque_pass, vk.msaa_samples);
        return 0;
    }
    return 1;
}

static void f1_free(void)
{
    if (vk.device) {
        vkDestroyPipeline(vk.device, f1.grass_twin, NULL);
        vkDestroyBuffer(vk.device, f1.grass_list, NULL);
        vkFreeMemory(vk.device, f1.grass_list_memory, NULL);
    }
    if (f1.messenger && f1.destroy_messenger && vk.instance && !vk.borrowed)
        f1.destroy_messenger(vk.instance, f1.messenger, NULL);
    free(f1.grass_list_prefix);
    if (f1.switches)
        fprintf(stderr, "[ngl_vk] F1 probe: done: %u validation messages, multisampled frames %u\n", f1.messages,
                f1.frame);
    {   /* (the switches stay: a start after this one asks the same) */
        const uint32_t switches = f1.switches, limit = f1.grass_draw_limit;

        memset(&f1, 0, sizeof f1);
        f1.switches = switches;
        f1.grass_draw_limit = limit;
    }
}
