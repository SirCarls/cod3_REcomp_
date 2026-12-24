/* Part of ngl_vk.c (included there, in order; lines 969-1291 of the one-file version): making buffers, images and shaders, choosing the GPU, the command buffer. */

/* The mesh pipelines' vertex shader module, as the builds in use ask (0 when made) */
static int make_mesh_vertex(VkShaderModule *module)
{
    return loose_positions_built ? make_shader(mesh_loose_vert_spirv, sizeof mesh_loose_vert_spirv, module)
                                 : make_shader(mesh_vert_spirv, sizeof mesh_vert_spirv, module);
}

/* mesh.frag's build for a pipeline: MESH_FABRIC (the fabric's sets), MESH_FOUR_SETS, MESH_COVERAGE (MSAA's
 * cut-outs' coverage), each with the probe while it is built in (0 when made) */
enum { MESH_FABRIC, MESH_FOUR_SETS, MESH_COVERAGE };
static int make_mesh_fragment(int build, VkShaderModule *module)
{
    if (build == MESH_COVERAGE)
        return zprobe_built ? make_shader(mesh_msaa_zprobe_frag_spirv, sizeof mesh_msaa_zprobe_frag_spirv, module)
                            : make_shader(mesh_msaa_frag_spirv, sizeof mesh_msaa_frag_spirv, module);
    if (build == MESH_FOUR_SETS)
        return zprobe_built
                   ? make_shader(mesh_four_sets_zprobe_frag_spirv, sizeof mesh_four_sets_zprobe_frag_spirv, module)
                   : make_shader(mesh_four_sets_frag_spirv, sizeof mesh_four_sets_frag_spirv, module);
    return zprobe_built ? make_shader(mesh_zprobe_frag_spirv, sizeof mesh_zprobe_frag_spirv, module)
                        : make_shader(mesh_frag_spirv, sizeof mesh_frag_spirv, module);
}

/* [acct2-bro] 2026-11-23 c3camo v2: the GPU samples format with linear filtering in optimal tiling (and, on Vulkan 1.1
 * and later, can copy into it), as ngl_vk_texture_blocks' images need */
static int block_format_sampled(VkFormat format)
{
    VkFormatProperties properties;
    VkPhysicalDeviceProperties device;
    VkFormatFeatureFlags wanted = VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;

    vkGetPhysicalDeviceProperties(vk.gpu, &device);
    if (device.apiVersion >= VK_MAKE_VERSION(1, 1, 0))
        wanted |= VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
    vkGetPhysicalDeviceFormatProperties(vk.gpu, format, &properties);
    return (properties.optimalTilingFeatures & wanted) == wanted;
}

/* A memory type in type_bits with all of the wanted properties. */
static int find_memory(uint32_t type_bits, VkMemoryPropertyFlags wanted, uint32_t *index)
{
    VkPhysicalDeviceMemoryProperties properties;
    uint32_t i;

    vkGetPhysicalDeviceMemoryProperties(vk.gpu, &properties);
    for (i = 0; i < properties.memoryTypeCount; i++) {
        if ((type_bits & (1u << i)) && (properties.memoryTypes[i].propertyFlags & wanted) == wanted) {
            *index = i;
            return 0;
        }
    }
    return -1;
}

/* A buffer in memory the host can see, mapped; in memory the host also caches, when there is some and cached is
   set (for a buffer the host reads: uncached memory takes a bus trip for every read, a third of a second for a
   1280x720 picture read byte by byte, side122). */
static int make_host_buffer_cached(VkDeviceSize size, VkBufferUsageFlags usage, int cached, VkBuffer *buffer,
                                   VkDeviceMemory *memory, void **mapped)
{
    VkBufferCreateInfo info = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
    VkMemoryAllocateInfo allocation = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
    VkMemoryRequirements needs;

    info.size = size;
    info.usage = usage;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    CHECK(vkCreateBuffer(vk.device, &info, NULL, buffer));
    vkGetBufferMemoryRequirements(vk.device, *buffer, &needs);
    allocation.allocationSize = needs.size;
    if ((!cached || find_memory(needs.memoryTypeBits,
                                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT |
                                    VK_MEMORY_PROPERTY_HOST_CACHED_BIT,
                                &allocation.memoryTypeIndex)) &&
        find_memory(needs.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                    &allocation.memoryTypeIndex)) {
        fprintf(stderr, "[ngl_vk] no host-visible memory for a buffer\n");
        return -1;
    }
    CHECK(vkAllocateMemory(vk.device, &allocation, NULL, memory));
    CHECK(vkBindBufferMemory(vk.device, *buffer, *memory, 0));
    CHECK(vkMapMemory(vk.device, *memory, 0, size, 0, mapped));
    return 0;
}

static int make_host_buffer(VkDeviceSize size, VkBufferUsageFlags usage, VkBuffer *buffer, VkDeviceMemory *memory,
                            void **mapped)
{
    return make_host_buffer_cached(size, usage, 0, buffer, memory, mapped);
}

/* side220: a buffer in the GPU's own memory, filled by copies (so a transfer destination too). */
static int make_device_buffer(VkDeviceSize size, VkBufferUsageFlags usage, VkBuffer *buffer, VkDeviceMemory *memory)
{
    VkBufferCreateInfo info = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
    VkMemoryAllocateInfo allocation = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
    VkMemoryRequirements needs;

    info.size = size;
    info.usage = usage | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    CHECK(vkCreateBuffer(vk.device, &info, NULL, buffer));
    vkGetBufferMemoryRequirements(vk.device, *buffer, &needs);
    allocation.allocationSize = needs.size;
    if (find_memory(needs.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, &allocation.memoryTypeIndex)) {
        vkDestroyBuffer(vk.device, *buffer, NULL);
        *buffer = VK_NULL_HANDLE;
        return -1;
    }
    if (vkAllocateMemory(vk.device, &allocation, NULL, memory) != VK_SUCCESS) {
        vkDestroyBuffer(vk.device, *buffer, NULL);
        *buffer = VK_NULL_HANDLE;
        *memory = VK_NULL_HANDLE;
        return -1;
    }
    CHECK(vkBindBufferMemory(vk.device, *buffer, *memory, 0));
    return 0;
}

/* A 2D image of `levels` levels (rn34: or, cube 1, a cube: six square layers, viewed as a cube), in the GPU's own memory
 * when it has some, and a view of it. */
static int make_image_or_cube(uint32_t width, uint32_t height, uint32_t levels, int cube, VkFormat format,
                              VkImageUsageFlags usage, VkImage *image, VkDeviceMemory *memory, VkImageView *view)
{
    VkImageCreateInfo info = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
    VkImageViewCreateInfo view_info = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
    VkMemoryAllocateInfo allocation = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
    VkMemoryRequirements needs;

    info.flags = cube ? VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT : 0;
    info.imageType = VK_IMAGE_TYPE_2D;
    info.format = format;
    info.extent.width = width;
    info.extent.height = height;
    info.extent.depth = 1;
    info.mipLevels = levels;
    info.arrayLayers = cube ? 6u : 1u;
    info.samples = VK_SAMPLE_COUNT_1_BIT;
    info.tiling = VK_IMAGE_TILING_OPTIMAL;
    info.usage = usage;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    CHECK(vkCreateImage(vk.device, &info, NULL, image));

    vkGetImageMemoryRequirements(vk.device, *image, &needs);
    allocation.allocationSize = needs.size;
    if (find_memory(needs.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, &allocation.memoryTypeIndex) &&
        find_memory(needs.memoryTypeBits, 0, &allocation.memoryTypeIndex)) {
        fprintf(stderr, "[ngl_vk] no memory for a %ux%u image\n", width, height);
        return -1;
    }
    CHECK(vkAllocateMemory(vk.device, &allocation, NULL, memory));
    CHECK(vkBindImageMemory(vk.device, *image, *memory, 0));

    view_info.image = *image;
    view_info.viewType = cube ? VK_IMAGE_VIEW_TYPE_CUBE : VK_IMAGE_VIEW_TYPE_2D;
    view_info.format = format;
    view_info.subresourceRange.aspectMask = format == DEPTH_FORMAT ? VK_IMAGE_ASPECT_DEPTH_BIT
                                                                   : VK_IMAGE_ASPECT_COLOR_BIT;
    view_info.subresourceRange.levelCount = levels;
    view_info.subresourceRange.layerCount = cube ? 6u : 1u;
    CHECK(vkCreateImageView(vk.device, &view_info, NULL, view));
    return 0;
}

/* A 2D image of `levels` levels, as make_image_or_cube makes it */
static int make_image(uint32_t width, uint32_t height, uint32_t levels, VkFormat format, VkImageUsageFlags usage,
                      VkImage *image, VkDeviceMemory *memory, VkImageView *view)
{
    return make_image_or_cube(width, height, levels, 0, format, usage, image, memory, view);
}

/* [rexglue-native thread2] 2026-11-24: one combined image sampler of a set pointed at a view (nothing when the set
 * or the view isn't made). The pointing of each set at an image sized from the target goes through here, so init and
 * ngl_vk_set_target_size point them the same way. */
static void point_image(VkDescriptorSet set, uint32_t binding, VkSampler sampler, VkImageView view,
                        VkImageLayout layout)
{
    VkDescriptorImageInfo image_info = { 0 };
    VkWriteDescriptorSet write = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };

    if (!set || !view)
        return;
    image_info.sampler = sampler;
    image_info.imageView = view;
    image_info.imageLayout = layout;
    write.dstSet = set;
    write.dstBinding = binding;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.pImageInfo = &image_info;
    vkUpdateDescriptorSets(vk.device, 1, &write, 0, NULL);
}

static int make_shader(const uint32_t *code, size_t bytes, VkShaderModule *module)
{
    VkShaderModuleCreateInfo info = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO };

    info.codeSize = bytes;
    info.pCode = code;
    CHECK(vkCreateShaderModule(vk.device, &info, NULL, module));
    return 0;
}

/* The GPU to draw on: a discrete one first, then an integrated one, then anything (a software renderer), with a
 * queue that can draw. */
/* Whether a GPU's device has VK_KHR_swapchain (to show in a window). */
/* Whether a GPU's device advertises extension `name` (dynamic query avoids fixed stack truncation). */
static int gpu_has_device_extension(VkPhysicalDevice gpu, const char *name)
{
    uint32_t count = 0;
    VkExtensionProperties *extensions = NULL;
    VkResult result = VK_ERROR_INITIALIZATION_FAILED;
    int found = 0;

    if (!gpu || !name)
        return 0;
    for (int attempt = 0; attempt < 3; attempt++) {
        free(extensions);
        extensions = NULL;
        result = vkEnumerateDeviceExtensionProperties(gpu, NULL, &count, NULL);
        if (result != VK_SUCCESS || !count)
            return 0;
        extensions = (VkExtensionProperties *)calloc(count, sizeof(*extensions));
        if (!extensions)
            return 0;
        result = vkEnumerateDeviceExtensionProperties(gpu, NULL, &count, extensions);
        if (result != VK_INCOMPLETE)
            break;
    }
    if (result == VK_SUCCESS || result == VK_INCOMPLETE) {
        for (uint32_t i = 0; i < count; i++) {
            if (!strcmp(extensions[i].extensionName, name)) {
                found = 1;
                break;
            }
        }
    }
    free(extensions);
    return found;
}

/* Whether a GPU's device has VK_KHR_swapchain (to show in a window). */
static int has_swapchain_extension(VkPhysicalDevice gpu)
{
    return gpu_has_device_extension(gpu, VK_KHR_SWAPCHAIN_EXTENSION_NAME);
}

/* [rexglue-native thread2] 2026-12-01 first frame: the order GPUs are preferred in, by type (higher first); one rule
 * for choose_gpu and ngl_vk_query_target_limit, so the GPU asked before the start is the one the start picks */
static int gpu_type_rank(VkPhysicalDeviceType type)
{
    return type == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 3 : type == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 2 : 1;
}

static int choose_gpu(void)
{
    VkPhysicalDevice gpus[16];
    uint32_t count = 16, i;
    int best_rank = -1;
    VkResult result = vkEnumeratePhysicalDevices(vk.instance, &count, gpus);

    if (result != VK_SUCCESS && result != VK_INCOMPLETE) {
        fprintf(stderr, "[ngl_vk] vkEnumeratePhysicalDevices failed (%d)\n", (int)result);
        return -1;
    }
    for (i = 0; i < count; i++) {
        VkPhysicalDeviceProperties properties;
        VkQueueFamilyProperties families[16];
        uint32_t family_count = 16, family;
        int rank;

        vkGetPhysicalDeviceProperties(gpus[i], &properties);
        vkGetPhysicalDeviceQueueFamilyProperties(gpus[i], &family_count, families);
        for (family = 0; family < family_count; family++) {
            VkBool32 shows = VK_TRUE;

            if (vk.surface && vkGetPhysicalDeviceSurfaceSupportKHR(gpus[i], family, vk.surface, &shows) != VK_SUCCESS)
                shows = VK_FALSE;
            if ((families[family].queueFlags & VK_QUEUE_GRAPHICS_BIT) && shows)
                break;
        }
        if (family == family_count || (vk.surface && !has_swapchain_extension(gpus[i])))
            continue;
        rank = gpu_type_rank(properties.deviceType);
        if (rank > best_rank) {
            best_rank = rank;
            vk.gpu = gpus[i];
            vk.queue_family = family;
            snprintf(device_name, sizeof device_name, "%s", properties.deviceName);
        }
    }
    if (best_rank < 0 && vk.surface) {
        fprintf(stderr, "[ngl_vk] no GPU can show on the window: drawing offscreen\n");
        vkDestroySurfaceKHR(vk.instance, vk.surface, NULL);
        vk.surface = VK_NULL_HANDLE;
        return choose_gpu();
    }
    if (best_rank < 0) {
        fprintf(stderr, "[ngl_vk] no GPU that can draw\n");
        return -1;
    }
    return 0;
}

/* The command pool, the draws' command buffer and their fence (on ngl_vk's own device or a borrowed one). */
static int make_commands(void)
{
    VkCommandPoolCreateInfo pool_info = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
    VkCommandBufferAllocateInfo command_info = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
    VkFenceCreateInfo fence_info = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };

    pool_info.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    pool_info.queueFamilyIndex = vk.queue_family;
    CHECK(vkCreateCommandPool(vk.device, &pool_info, NULL, &vk.command_pool));
    command_info.commandPool = vk.command_pool;
    command_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    command_info.commandBufferCount = 1;
    CHECK(vkAllocateCommandBuffers(vk.device, &command_info, &vk.commands));
    CHECK(vkCreateFence(vk.device, &fence_info, NULL, &vk.done));
    return 0;
}
