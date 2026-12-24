/* Part of ngl_vk.cpp (included there, in order; lines 3133-3232 of the one-file version): the picture being drawn into and its depth. */

/* The size the picture is shown at: the target's, or the shown picture's while the scene has a size of its own
 * (ngl_vk_set_scene_scale). vk.width and vk.height are always the scene's. */
static VkExtent2D shown_size(void)
{
    return renderer.shown_picture.is_apart() ? renderer.shown_picture.size() : VkExtent2D{ vk.width, vk.height };
}

/* The scene as the frame's passes left it, and the frame as it was drawn, for the window or ngl_vk_output to show. */
static FinishedPicture finished_scene(void)
{
    return { vk.target, vk.target_view, { vk.width, vk.height } };
}

static FinishedPicture finished_picture(void)
{
    return renderer.shown_picture.is_apart() ? renderer.shown_picture.picture() : finished_scene();
}

/* [rexglue-native thread2] 2026-11-24: what make_target sizes from the target (vk.width x vk.height), shared with
 * ngl_vk_set_target_size: the target and its depth, the main pass's framebuffer (its pass made already), the opaque
 * depth's copy for soft effects, and the host's read-back buffer. */
static int make_target_sized(void)
{
    VkImageView views[2];
    VkFramebufferCreateInfo framebuffer_info = { VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO };

    if (renderer.gpu.make_image(vk.width, vk.height, 1, TARGET_FORMAT,
                                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                                    VK_IMAGE_USAGE_SAMPLED_BIT,  /* ngl_vk_output samples it */
                                &vk.target, &vk.target_memory, &vk.target_view) ||
        renderer.gpu.make_image(vk.width, vk.height, 1, DEPTH_FORMAT,
                                VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                                &vk.depth, &vk.depth_memory, &vk.depth_view))
        return -1;
    views[0] = vk.target_view;
    views[1] = vk.depth_view;
    framebuffer_info.renderPass = vk.render_pass;
    framebuffer_info.attachmentCount = 2;
    framebuffer_info.pAttachments = views;
    framebuffer_info.width = vk.width;
    framebuffer_info.height = vk.height;
    framebuffer_info.layers = 1;
    CHECK(vkCreateFramebuffer(renderer.gpu.device(), &framebuffer_info, NULL, &vk.framebuffer));
    if (renderer.gpu.make_image(vk.width, vk.height, 1, DEPTH_FORMAT,
                                VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, &vk.soft_depth,
                                &vk.soft_depth_memory, &vk.soft_depth_view))
        return -1;
    return renderer.gpu.make_host_buffer_to_read((VkDeviceSize)shown_size().width * shown_size().height * BYTES_PER_PIXEL,
                                   VK_BUFFER_USAGE_TRANSFER_DST_BIT, &vk.readback, &vk.readback_memory,
                                   &vk.readback_pixels);
}

static int make_target(void)
{
    VkAttachmentDescription attachments[2] = { { 0 }, { 0 } };
    VkAttachmentReference color = { 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
    VkAttachmentReference depth = { 1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL };
    VkSubpassDescription subpass = { 0 };
    VkSubpassDependency dependencies[2];
    VkRenderPassCreateInfo pass_info = { VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO };

    attachments[0].format = TARGET_FORMAT;
    attachments[0].samples = VK_SAMPLE_COUNT_1_BIT;
    attachments[0].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    attachments[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    attachments[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachments[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachments[0].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    attachments[0].finalLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    /* the depth buffer: cleared each pass, not kept */
    attachments[1].format = DEPTH_FORMAT;
    attachments[1].samples = VK_SAMPLE_COUNT_1_BIT;
    attachments[1].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    attachments[1].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachments[1].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachments[1].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachments[1].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    attachments[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &color;
    subpass.pDepthStencilAttachment = &depth;
    /* [rexglue-native] 2026-11-09: the colors to the copy out after the pass; the last pass's depth tests and writes
     * done before this pass clears the depth buffer, and the last frame's readers of the target (its copies out,
     * ngl_vk_output's pass) before this one writes it: one set with the halves' (target_pass_dependencies) */
    target_pass_dependencies(dependencies);
    pass_info.attachmentCount = 2;
    pass_info.pAttachments = attachments;
    pass_info.subpassCount = 1;
    pass_info.pSubpasses = &subpass;
    pass_info.dependencyCount = 2;
    pass_info.pDependencies = dependencies;
    CHECK(vkCreateRenderPass(renderer.gpu.device(), &pass_info, NULL, &vk.render_pass));

    /* soft effects: the two halves and the depth's copy, read texel by texel */
    {
        VkSamplerCreateInfo sampler_info = { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };

        if (make_half_pass(0, &vk.opaque_pass) || make_half_pass(1, &vk.blend_pass))
            return -1;
        sampler_info.magFilter = VK_FILTER_NEAREST;
        sampler_info.minFilter = VK_FILTER_NEAREST;
        sampler_info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
        sampler_info.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        sampler_info.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        sampler_info.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        sampler_info.maxLod = 0.0f;
        CHECK(vkCreateSampler(renderer.gpu.device(), &sampler_info, NULL, &vk.soft_sampler));
    }

    /* [rexglue-native thread2] 2026-11-24: the images, framebuffer and read-back sized from the target, made the
     * way ngl_vk_set_target_size makes them again */
    if (make_target_sized())
        return -1;

    vk.msaa_asked = msaa_wanted;
    make_msaa_target();     /* [acct2-bro] 2026-11-22 rn113: MSAA's parts when asked (failing: one sample) */
    return 0;
}
