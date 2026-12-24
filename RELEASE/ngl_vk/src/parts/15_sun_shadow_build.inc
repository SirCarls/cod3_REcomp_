/* Part of ngl_vk.cpp (included there, in order; lines 3473-3739 of the one-file version): the sun's shadow maps: images, pass and sets. */

/* The sun's shadow map: a SHADOW_SIZE x SHADOW_SIZE depth image; the depth-only pass that clears it to the far end and
 * draws the casters into it, leaving it ready to sample; a sampler that compares (filtered where the GPU filters the
 * format, so four texels' answers are blended); and set 3 of the mesh pipelines: binding 0 the map, binding 1 the
 * frame's lookup (a uniform buffer: the camera's clip space to the light's, then the bias and a texel). */
/* [rexglue-native thread2] 2026-11-24: the shadow set's binding 2 pointed at the opaque depth's copy (soft effects;
 * sized from the target), at make_shadow and again at ngl_vk_set_target_size */
/* [rexglue-native thread2] 2026-11-24 split: in every map's set (ngl_vk_set_sun_shadows), so switching a draw's map
 * changes nothing but bindings 0 and 1 */
static void soft_depth_point(void)
{
    for (uint32_t map = 0; map < NGL_VK_SUN_SHADOWS; map++)
        renderer.gpu.point_image(vk.shadow_sets[map], 2, vk.soft_sampler, vk.soft_depth_view,
                                 VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
}

/* [rexglue-native thread2] 2026-11-24 split: the grown shadow maps' image (grow_sun_shadows): a 2D depth image of
 * `layers` array layers (one level), in the GPU's own memory when it has some (as GpuDevice::make_image), and a 2D
 * view of each layer. Each view is a plain 2D view, so mesh.frag's sampler2DShadow reads a layer exactly as it read
 * the one-layer image. Made between frames while the game runs, so a failure frees what it made (all left empty) and
 * returns -1 instead of leaving it to the shutdown. */
static int make_layered_depth(uint32_t size, uint32_t layers, VkImageUsageFlags usage, VkImage *image,
                              VkDeviceMemory *memory, VkImageView *views)
{
    VkImageCreateInfo info = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
    VkMemoryAllocateInfo allocation = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
    VkMemoryRequirements needs;
    uint32_t layer;

    *image = VK_NULL_HANDLE;
    *memory = VK_NULL_HANDLE;
    for (layer = 0; layer < layers; layer++)
        views[layer] = VK_NULL_HANDLE;
    info.imageType = VK_IMAGE_TYPE_2D;
    info.format = DEPTH_FORMAT;
    info.extent.width = size;
    info.extent.height = size;
    info.extent.depth = 1;
    info.mipLevels = 1;
    info.arrayLayers = layers;
    info.samples = VK_SAMPLE_COUNT_1_BIT;
    info.tiling = VK_IMAGE_TILING_OPTIMAL;
    info.usage = usage;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (vkCreateImage(renderer.gpu.device(), &info, NULL, image) != VK_SUCCESS) {
        *image = VK_NULL_HANDLE;
        return -1;
    }
    vkGetImageMemoryRequirements(renderer.gpu.device(), *image, &needs);
    allocation.allocationSize = needs.size;
    if ((renderer.gpu.find_memory(needs.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                                  &allocation.memoryTypeIndex) &&
         renderer.gpu.find_memory(needs.memoryTypeBits, 0, &allocation.memoryTypeIndex)) ||
        vkAllocateMemory(renderer.gpu.device(), &allocation, NULL, memory) != VK_SUCCESS) {
        fprintf(stderr, "[ngl_vk] no memory for %u %ux%u shadow maps\n", layers, size, size);
        *memory = VK_NULL_HANDLE;
        goto failed;
    }
    if (vkBindImageMemory(renderer.gpu.device(), *image, *memory, 0) != VK_SUCCESS)
        goto failed;
    for (layer = 0; layer < layers; layer++) {
        VkImageViewCreateInfo view_info = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };

        view_info.image = *image;
        view_info.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view_info.format = DEPTH_FORMAT;
        view_info.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
        view_info.subresourceRange.levelCount = 1;
        view_info.subresourceRange.baseArrayLayer = layer;
        view_info.subresourceRange.layerCount = 1;
        if (vkCreateImageView(renderer.gpu.device(), &view_info, NULL, &views[layer]) != VK_SUCCESS) {
            views[layer] = VK_NULL_HANDLE;
            goto failed;
        }
    }
    return 0;
failed:
    for (layer = 0; layer < layers; layer++) {
        vkDestroyImageView(renderer.gpu.device(), views[layer], NULL);
        views[layer] = VK_NULL_HANDLE;
    }
    vkDestroyImage(renderer.gpu.device(), *image, NULL);
    vkFreeMemory(renderer.gpu.device(), *memory, NULL);
    *image = VK_NULL_HANDLE;
    *memory = VK_NULL_HANDLE;
    return -1;
}

/* Bindings 5 and 6 of a mesh set: the lamps' shadow maps and rows, or until a game has lamps something that is there
 * anyway (scene/lamp_lights.h). Called whenever the set is made or what it shows is made anew. */
static void point_lamp_lights(VkDescriptorSet set)
{
    renderer.lamp_lights.point(set, vk.shadow_sampler, { vk.shadow_views[0], vk.draw_lights });
}

/* [rexglue-native thread2] 2026-11-24 split: map `map`'s set: binding 0 its layer's view with the comparing sampler,
 * binding 1 its uniform block (shadow_uniform_stride x map; the one 128-byte buffer before the maps grow), binding 3
 * the draws' lights (the same buffer in every set). Binding 2 is soft_depth_point's (the same image in every set). */
static void write_shadow_set(uint32_t map)
{
    VkDescriptorImageInfo image_info = { VK_NULL_HANDLE, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
    VkDescriptorBufferInfo buffer_info = { VK_NULL_HANDLE, 0, SHADOW_UNIFORM_BYTES };
    VkDescriptorBufferInfo lights_info = { VK_NULL_HANDLE, 0, VK_WHOLE_SIZE };
    VkWriteDescriptorSet writes[3] = {
        { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET },
        { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET },
        { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET },
    };

    image_info.sampler = vk.shadow_sampler;
    image_info.imageView = vk.shadow_views[map];
    buffer_info.buffer = vk.shadow_uniform;
    buffer_info.offset = vk.shadow_uniform_stride * map;
    writes[0].dstSet = vk.shadow_sets[map];
    writes[0].dstBinding = 0;
    writes[0].descriptorCount = 1;
    writes[0].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    writes[0].pImageInfo = &image_info;
    writes[1].dstSet = vk.shadow_sets[map];
    writes[1].dstBinding = 1;
    writes[1].descriptorCount = 1;
    writes[1].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    writes[1].pBufferInfo = &buffer_info;
    lights_info.buffer = vk.draw_lights;
    writes[2].dstSet = vk.shadow_sets[map];
    writes[2].dstBinding = 3;
    writes[2].descriptorCount = 1;
    writes[2].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    writes[2].pBufferInfo = &lights_info;
    vkUpdateDescriptorSets(renderer.gpu.device(), 3, writes, 0, NULL);
    renderer.pixel_probe.point(vk.shadow_sets[map]);    /* (binding 4, while it has its buffer) */
    point_lamp_lights(vk.shadow_sets[map]);
}

static int make_shadow(void)
{
    VkAttachmentDescription attachment = { 0 };
    VkAttachmentReference depth = { 0, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL };
    VkSubpassDescription subpass = { 0 };
    VkSubpassDependency dependencies[2] = { { 0 }, { 0 } };
    VkRenderPassCreateInfo pass_info = { VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO };
    VkFramebufferCreateInfo framebuffer_info = { VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO };
    VkSamplerCreateInfo sampler_info = { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
    VkFormatProperties format_properties;
    VkDescriptorSetLayoutBinding bindings[7] = { { 0 }, { 0 }, { 0 }, { 0 }, { 0 }, { 0 }, { 0 } };
    VkDescriptorSetLayoutCreateInfo set_layout_info = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
    /* [rexglue-native thread2] 2026-11-24 split: room for a set per map (NGL_VK_SUN_SHADOWS), each as the one set was;
     * map 0's allocated here, the others when the maps grow. Three pictures a set (the sun's map, the soft
     * depth, the lamps' maps) and three storage buffers (the lights, the probe's, the lamps' rows) */
    VkDescriptorPoolSize pool_sizes[3] = {
        { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 3 * NGL_VK_SUN_SHADOWS },
        { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, NGL_VK_SUN_SHADOWS },
        { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 3 * NGL_VK_SUN_SHADOWS },
    };
    VkDescriptorPoolCreateInfo pool_info = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
    VkDescriptorSetAllocateInfo set_info = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };

    attachment.format = DEPTH_FORMAT;
    attachment.samples = VK_SAMPLE_COUNT_1_BIT;
    attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    attachment.finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.pDepthStencilAttachment = &depth;
    /* the last frame's reads are done before the clear, and this pass's writes before the meshes read them */
    dependencies[0].srcSubpass = VK_SUBPASS_EXTERNAL;
    dependencies[0].dstSubpass = 0;
    dependencies[0].srcStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
    dependencies[0].dstStageMask = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
    dependencies[0].srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
    dependencies[0].dstAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    dependencies[1].srcSubpass = 0;
    dependencies[1].dstSubpass = VK_SUBPASS_EXTERNAL;
    dependencies[1].srcStageMask = VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
    dependencies[1].dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
    dependencies[1].srcAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    dependencies[1].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    pass_info.attachmentCount = 1;
    pass_info.pAttachments = &attachment;
    pass_info.subpassCount = 1;
    pass_info.pSubpasses = &subpass;
    pass_info.dependencyCount = 2;
    pass_info.pDependencies = dependencies;
    CHECK(vkCreateRenderPass(renderer.gpu.device(), &pass_info, NULL, &vk.shadow_pass));
    /* [rexglue-native thread2] 2026-11-24 split: the one map, made as before the split work (one layer: 16 MiB); the
     * other maps' layers are made the first time a frame asks for them (grow_sun_shadows) */
    if (renderer.gpu.make_image(SHADOW_SIZE, SHADOW_SIZE, 1, DEPTH_FORMAT,
                                VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                                &vk.shadow_image, &vk.shadow_memory, &vk.shadow_views[0]))
        return -1;
    vk.shadow_view = vk.shadow_views[0];
    vk.shadow_layers = 1;
    framebuffer_info.renderPass = vk.shadow_pass;
    framebuffer_info.attachmentCount = 1;
    framebuffer_info.pAttachments = &vk.shadow_views[0];
    framebuffer_info.width = SHADOW_SIZE;
    framebuffer_info.height = SHADOW_SIZE;
    framebuffer_info.layers = 1;
    CHECK(vkCreateFramebuffer(renderer.gpu.device(), &framebuffer_info, NULL, &vk.shadow_framebuffers[0]));

    vkGetPhysicalDeviceFormatProperties(renderer.gpu.physical_device(), DEPTH_FORMAT, &format_properties);
    sampler_info.magFilter = (format_properties.optimalTilingFeatures &
                              VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT) ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    sampler_info.minFilter = sampler_info.magFilter;
    sampler_info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    sampler_info.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sampler_info.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sampler_info.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sampler_info.compareEnable = VK_TRUE;
    sampler_info.compareOp = VK_COMPARE_OP_LESS_OR_EQUAL;     /* lit: the pixel no deeper than the nearest caster */
    sampler_info.maxLod = 0.0f;
    sampler_info.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE;
    CHECK(vkCreateSampler(renderer.gpu.device(), &sampler_info, NULL, &vk.shadow_sampler));

    bindings[0].binding = 0;
    bindings[0].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    bindings[0].descriptorCount = 1;
    bindings[0].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    bindings[1].binding = 1;
    bindings[1].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    bindings[1].descriptorCount = 1;
    bindings[1].stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    bindings[2].binding = 2;        /* soft effects: the opaque meshes' depth (make_target) */
    bindings[2].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    bindings[2].descriptorCount = 1;
    bindings[2].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    bindings[3].binding = 3;        /* the draws' nearby lights (ngl_vk_set_meshes) */
    bindings[3].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    bindings[3].descriptorCount = 1;
    /* [rexglue-native thread2] 2026-12-01 drawcut v4: mesh.vert reads the draw's tint word from its slot (a read only:
     * no vertexPipelineStoresAndAtomics needed, that feature is for writes) */
    bindings[3].stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    /* [rexglue-native thread2] 2026-12-01 weapon-p1: the one-pixel depth probe's records (debug: only the probe
     * builds read it, so it is written only while its buffer exists, PixelProbe::point) */
    bindings[4].binding = 4;
    bindings[4].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    bindings[4].descriptorCount = 1;
    bindings[4].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    bindings[5].binding = 5;        /* the lamps' shadow maps and their rows (scene/lamp_lights.h) */
    bindings[5].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    bindings[5].descriptorCount = 1;
    bindings[5].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    bindings[6].binding = 6;
    bindings[6].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    bindings[6].descriptorCount = 1;
    bindings[6].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    set_layout_info.bindingCount = 7;
    set_layout_info.pBindings = bindings;
    CHECK(vkCreateDescriptorSetLayout(renderer.gpu.device(), &set_layout_info, NULL, &vk.shadow_set_layout));
    pool_info.maxSets = NGL_VK_SUN_SHADOWS;
    pool_info.poolSizeCount = 3;
    pool_info.pPoolSizes = pool_sizes;
    CHECK(vkCreateDescriptorPool(renderer.gpu.device(), &pool_info, NULL, &vk.shadow_pool));
    /* map 0's set now (the pool has room for the others, allocated by grow_sun_shadows) */
    set_info.descriptorPool = vk.shadow_pool;
    set_info.descriptorSetCount = 1;
    set_info.pSetLayouts = &vk.shadow_set_layout;
    CHECK(vkAllocateDescriptorSets(renderer.gpu.device(), &set_info, &vk.shadow_sets[0]));
    vk.shadow_set = vk.shadow_sets[0];
    /* the one map's uniform block, as before the split work (grow_sun_shadows makes one per map) */
    vk.shadow_uniform_stride = 0;
    if (renderer.gpu.make_host_buffer(SHADOW_UNIFORM_BYTES, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, &vk.shadow_uniform,
                                      &vk.shadow_uniform_memory, (void **)&vk.shadow_uniform_data))
        return -1;
    memset(vk.shadow_uniform_data, 0, (size_t)SHADOW_UNIFORM_BYTES);
    if (renderer.gpu.make_host_buffer((VkDeviceSize)DRAW_SLOTS_FIRST * DRAW_LIGHT_FLOATS * sizeof(float),  /* drawcut */
                                      VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &vk.draw_lights, &vk.draw_light_memory,
                                      (void **)&vk.draw_light_data))
        return -1;
    memset(vk.draw_light_data, 0, (size_t)DRAW_SLOTS_FIRST * DRAW_LIGHT_FLOATS * sizeof(float));
    vk.draw_slot_capacity = DRAW_SLOTS_FIRST;  /* drawcut */
    vk.slot_lights_written = (uint8_t *)calloc(DRAW_SLOTS_FIRST, 1);
    if (!vk.slot_lights_written)
        return -1;
    write_shadow_set(0);    /* [rexglue-native thread2] 2026-11-24 split: bindings 0, 1 and 3, as before */
    soft_depth_point();     /* [rexglue-native thread2] 2026-11-24: binding 2, as ngl_vk_set_target_size points it */
    return 0;
}
