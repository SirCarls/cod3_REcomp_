/* Part of ngl_vk.cpp (included there, in order; lines 10227-10582 of the one-file version): depth of field and the menus' blur. */

/* Between the halves: the opaque meshes' depth (left in the transfer layout by the first half) copied for mesh.frag,
 * then back to a depth attachment for the second half's tests. And the depth probe's texels, placed through the meshes'
 * viewport (view). */
static void copy_soft_depth(const VkViewport *view)
{
    VkImageCopy copy = { 0 };

    renderer.commands.depth_barrier(vk.soft_depth, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                                    VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_ACCESS_SHADER_READ_BIT,
                                    VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                                    VK_PIPELINE_STAGE_TRANSFER_BIT);
    copy.srcSubresource.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
    copy.srcSubresource.layerCount = 1;
    copy.dstSubresource = copy.srcSubresource;
    copy.extent.width = vk.width;
    copy.extent.height = vk.height;
    copy.extent.depth = 1;
    vkCmdCopyImage(renderer.commands.buffer(), vk.depth, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, vk.soft_depth,
                   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
    renderer.depth_probe.record(vk.depth, { vk.width, vk.height }, *view, renderer.commands.frame_being_built());
    renderer.commands.depth_barrier(vk.soft_depth, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT,
                                    VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
    renderer.commands.depth_barrier(
        vk.depth, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
        VK_ACCESS_TRANSFER_READ_BIT,
        VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
        VK_PIPELINE_STAGE_TRANSFER_BIT,
        VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT);
}

/* Depth of field (ngl_vk_set_depth_of_field). The blur's render pass: one color attachment, every pixel drawn, left
 * ready to sample; after the blits that fill its source and the last pass's reads of the image it draws over, and
 * before the next pass reads it. */
static int make_dof_blur_pass(void)
{
    VkAttachmentDescription attachment = { 0 };
    VkAttachmentReference color = { 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
    VkSubpassDescription subpass = { 0 };
    VkSubpassDependency dependencies[2] = { { 0 }, { 0 } };
    VkRenderPassCreateInfo pass_info = { VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO };

    attachment.format = TARGET_FORMAT;
    attachment.samples = VK_SAMPLE_COUNT_1_BIT;
    attachment.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    attachment.finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &color;
    dependencies[0].srcSubpass = VK_SUBPASS_EXTERNAL;
    dependencies[0].dstSubpass = 0;
    dependencies[0].srcStageMask = VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT |
                                   VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dependencies[0].dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dependencies[0].srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    dependencies[0].dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    dependencies[1].srcSubpass = 0;
    dependencies[1].dstSubpass = VK_SUBPASS_EXTERNAL;
    dependencies[1].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dependencies[1].dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
    dependencies[1].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    dependencies[1].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    pass_info.attachmentCount = 1;
    pass_info.pAttachments = &attachment;
    pass_info.subpassCount = 1;
    pass_info.pSubpasses = &subpass;
    pass_info.dependencyCount = 2;
    pass_info.pDependencies = dependencies;
    CHECK(vkCreateRenderPass(renderer.gpu.device(), &pass_info, NULL, &vk.dof_blur_pass));
    return 0;
}

/* The main pass's third part (after the second half, when there is depth of field): the target loaded from where the
 * second half left it (ready to be copied, and read by the blits) and left the same way; the depth not used. Compatible
 * with the main pass, so its pipelines and framebuffer serve it. */
static int make_overlay_pass(void)
{
    VkAttachmentDescription attachments[2] = { { 0 }, { 0 } };
    VkAttachmentReference color = { 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
    VkAttachmentReference depth = { 1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL };
    VkSubpassDescription subpass = { 0 };
    VkSubpassDependency dependencies[2] = { { 0 }, { 0 } };
    VkRenderPassCreateInfo pass_info = { VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO };

    attachments[0].format = TARGET_FORMAT;
    attachments[0].samples = VK_SAMPLE_COUNT_1_BIT;
    attachments[0].loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    attachments[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    attachments[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachments[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachments[0].initialLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    attachments[0].finalLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    attachments[1].format = DEPTH_FORMAT;
    attachments[1].samples = VK_SAMPLE_COUNT_1_BIT;
    attachments[1].loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachments[1].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachments[1].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachments[1].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachments[1].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    attachments[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &color;
    subpass.pDepthStencilAttachment = &depth;
    /* in: after the second half's writes, the blits' reads and the blur's writes; out: to the copy.
     * [rexglue-native] 2026-11-09: the main pass's own set (target_pass_dependencies, which now holds this pass's
     * needs too): rn3's validation run had 325,000 "RenderPasses incompatible ... srcStageMask" from this pass's own */
    target_pass_dependencies(dependencies);
    pass_info.attachmentCount = 2;
    pass_info.pAttachments = attachments;
    pass_info.subpassCount = 1;
    pass_info.pSubpasses = &subpass;
    pass_info.dependencyCount = 2;
    pass_info.pDependencies = dependencies;
    CHECK(vkCreateRenderPass(renderer.gpu.device(), &pass_info, NULL, &vk.overlay_pass));
    return 0;
}

/* [rexglue-native thread2] 2026-11-24: depth of field's images, sized from the target (make_dof, and
 * ngl_vk_set_target_size): the half, the quarter and the blur's other quarter. [acct2-bro] 2026-11-12 rn61a: a
 * quarter of the shown picture (the target is shown_scale times it), so the blur looks as wide at every scale of the
 * scene (ngl_vk_set_scene_scale). */
static int make_dof_images(void)
{
    const VkExtent2D shown = shown_size();

    vk.dof_width = shown.width / (4u * shown_scale) ? shown.width / (4u * shown_scale) : 1u;
    vk.dof_height = shown.height / (4u * shown_scale) ? shown.height / (4u * shown_scale) : 1u;
    /* [rexglue-native] 2026-11-09: sampled too, only because make_image gives every image a view and a view needs a
     * usage that has one (the validation layer, VUID-VkImageViewCreateInfo-image-04441) */
    if (renderer.gpu.make_image(vk.dof_width * 2u, vk.dof_height * 2u, 1, TARGET_FORMAT,
                                VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                                    VK_IMAGE_USAGE_SAMPLED_BIT,
                                &vk.dof_half, &vk.dof_half_memory, &vk.dof_half_view) ||
        renderer.gpu.make_image(vk.dof_width, vk.dof_height, 1, TARGET_FORMAT,
                                VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
                                    VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
                                &vk.dof_quarter, &vk.dof_quarter_memory, &vk.dof_quarter_view) ||
        renderer.gpu.make_image(vk.dof_width, vk.dof_height, 1, TARGET_FORMAT,
                                VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, &vk.dof_temp,
                                &vk.dof_temp_memory, &vk.dof_temp_view))
        return -1;
    return 0;
}

/* [rexglue-native thread2] 2026-11-24: the blur pass's two framebuffers over the quarters (the pass made already) */
static int make_dof_framebuffers(void)
{
    VkFramebufferCreateInfo framebuffer_info = { VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO };

    framebuffer_info.renderPass = vk.dof_blur_pass;
    framebuffer_info.attachmentCount = 1;
    framebuffer_info.width = vk.dof_width;
    framebuffer_info.height = vk.dof_height;
    framebuffer_info.layers = 1;
    framebuffer_info.pAttachments = &vk.dof_quarter_view;
    CHECK(vkCreateFramebuffer(renderer.gpu.device(), &framebuffer_info, NULL, &vk.dof_quarter_framebuffer));
    framebuffer_info.pAttachments = &vk.dof_temp_view;
    CHECK(vkCreateFramebuffer(renderer.gpu.device(), &framebuffer_info, NULL, &vk.dof_temp_framebuffer));
    return 0;
}

/* [rexglue-native thread2] 2026-11-24: the two blurred quarters' sets pointed at them */
static void dof_point(void)
{
    renderer.gpu.point_image(vk.dof_quarter_set, 0, renderer.samplers.plain(), vk.dof_quarter_view,
                             VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    renderer.gpu.point_image(vk.dof_temp_set, 0, renderer.samplers.plain(), vk.dof_temp_view,
                             VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
}

/* Depth of field's images, passes, sets and pipelines (after the main pass, the textures' pool and the shadow's set,
 * whose binding 2, the opaque depth, the mix reads). */
static int make_dof(void)
{
    const VkDescriptorSetLayout picture = renderer.picture_set_layout.handle();
    VkDescriptorSet sets[DOF_SETS] = { VK_NULL_HANDLE, VK_NULL_HANDLE };
    /* [acct2-bro] 2026-11-13 rn64c: four floats (the step, the kind of blur, one not used), it was two */
    VkPushConstantRange blur_range = { VK_SHADER_STAGE_FRAGMENT_BIT, 0, 4 * sizeof(float) };
    /* [acct2-bro] 2026-11-13 rn64a: eight floats (dof_focus), it was four */
    VkPushConstantRange mix_range = { VK_SHADER_STAGE_FRAGMENT_BIT, 0, 8 * sizeof(float) };
    VkDescriptorSetLayout mix_layouts[2] = { picture, vk.shadow_set_layout };
    VkPipelineLayoutCreateInfo layout_info = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };

    /* [rexglue-native thread2] 2026-11-24: the images, the passes, then the framebuffers, in the order they always
     * were made; the images and framebuffers are made the same way again by ngl_vk_set_target_size */
    if (make_dof_images() || make_dof_blur_pass() || make_overlay_pass() || make_dof_framebuffers())
        return -1;

    CHECK(renderer.picture_sets.allocate_all(sets));
    vk.dof_quarter_set = sets[0];
    vk.dof_temp_set = sets[1];
    dof_point();

    layout_info.setLayoutCount = 1;
    layout_info.pSetLayouts = &renderer.picture_set_layout.handle();
    layout_info.pushConstantRangeCount = 1;
    layout_info.pPushConstantRanges = &blur_range;
    CHECK(vkCreatePipelineLayout(renderer.gpu.device(), &layout_info, NULL, &vk.dof_blur_layout));
    layout_info.setLayoutCount = 2;
    layout_info.pSetLayouts = mix_layouts;
    layout_info.pPushConstantRanges = &mix_range;
    CHECK(vkCreatePipelineLayout(renderer.gpu.device(), &layout_info, NULL, &vk.dof_mix_layout));
    if (renderer.fullscreen_pipelines.make(shaders::dof_blur_frag, vk.dof_blur_layout, vk.dof_blur_pass,
                                           FullscreenPipelines::Blend::none, &vk.dof_blur_pipeline) ||
        renderer.fullscreen_pipelines.make(shaders::dof_mix_frag, vk.dof_mix_layout, vk.render_pass,
                                           FullscreenPipelines::Blend::by_alpha, &vk.dof_mix_pipeline))
        return -1;
    return 0;
}

void ngl_vk_set_blanket_rects(uint32_t count, const float rects[][4], const float amounts[], const float dims[])
{
    uint32_t kept = 0;

    for (uint32_t i = 0; i < count && kept < NGL_VK_BLANKET_RECTS; i++) {
        float *r = vk.blanket_rects[kept];
        int ok = amounts[i] > 0.0f;

        for (int k = 0; k < 4 && ok; k++) {
            ok = rects[i][k] == rects[i][k];    /* not NaN */
            r[k] = rects[i][k] < 0.0f ? 0.0f : rects[i][k] > 1.0f ? 1.0f : rects[i][k];
        }
        if (!ok || r[2] <= r[0] || r[3] <= r[1])
            continue;
        vk.blanket_amounts[kept] = amounts[i] > 1.0f ? 1.0f : amounts[i];
        vk.blanket_dims[kept] = dims && dims[i] > 0.0f && dims[i] <= 1.0f ? dims[i] : 1.0f;
        kept++;
    }
    vk.blanket_rect_count = kept;
}

void ngl_vk_set_depth_of_field(float near_depth, float far_depth, float keep_depth, float blanket)
{
    vk.dof_on = 1;
    vk.dof_focus[0] = near_depth;
    vk.dof_focus[1] = far_depth;
    vk.dof_focus[2] = keep_depth;
    vk.dof_focus[3] = blanket;
    vk.dof_focus[4] = 0.0f;     /* [acct2-bro] 2026-11-13 rn64a: no bands: the ramp */
    vk.dof_focus[5] = 0.0f;
    vk.dof_focus[6] = 0.0f;
    vk.dof_focus[7] = 0.0f;
}

/* [acct2-bro] 2026-11-13 rn64a: see ngl_vk.h */
void ngl_vk_set_depth_of_field_bands(float near_depth, float far_depth, float keep_depth, float blanket, float scale,
                                     float front_depth, float front_amount)
{
    ngl_vk_set_depth_of_field(near_depth, far_depth, keep_depth, blanket);
    vk.dof_focus[4] = scale > 0.0f ? scale : 0.0f;
    vk.dof_focus[5] = front_depth;
    vk.dof_focus[6] = front_amount < 0.0f ? 0.0f : front_amount > 1.0f ? 1.0f : front_amount;
}
