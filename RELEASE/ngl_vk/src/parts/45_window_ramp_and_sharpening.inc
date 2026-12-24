/* Part of ngl_vk.c (included there, in order; lines 13329-13709 of the one-file version): the window's colour table and its sharpening passes. */

/* [acct2-ocr] 2026-11-13: window_ramp's image and framebuffer freed (after the GPU is done with them). */
static void window_ramp_free(void)
{
    if (!vk.device)
        return;
    vkDestroyFramebuffer(vk.device, window_ramp.framebuffer, NULL);
    vkDestroyImageView(vk.device, window_ramp.view, NULL);
    vkDestroyImage(vk.device, window_ramp.image, NULL);
    vkFreeMemory(vk.device, window_ramp.memory, NULL);
    window_ramp.framebuffer = VK_NULL_HANDLE;
    window_ramp.view = VK_NULL_HANDLE;
    window_ramp.image = VK_NULL_HANDLE;
    window_ramp.memory = VK_NULL_HANDLE;
    window_ramp.pass = VK_NULL_HANDLE;
    window_ramp.width = window_ramp.height = 0;
    window_fx.ramp_view = VK_NULL_HANDLE;   /* [acct2-fh] 11-14: window_fx's set points at the next one again */
}

/* [acct2-ocr] 2026-11-13: recorded into this frame's commands, after the read-back, from record_window_copy: the
 * finished target (TRANSFER_SRC_OPTIMAL) drawn through window_ramp.table into window_ramp.image, which is left in
 * TRANSFER_SRC_OPTIMAL for the blit; the target goes back to TRANSFER_SRC_OPTIMAL. The table, its image, the pass
 * and the pipeline are ngl_vk_output's (a program uses one or the other: Big Red One the window, Call of Duty 3
 * ngl_vk_output). draw() has finished the last frame (finish_frame) before this is recorded, so the image, its
 * framebuffer and the table's upload buffer are free. Returns 0 when the image holds the frame. */
static int window_ramp_record(void)
{
    VkFramebufferCreateInfo framebuffer_info = { VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO };
    VkRenderPassBeginInfo pass = { VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO };
    VkViewport viewport = { 0.0f, 0.0f, (float)vk.width, (float)vk.height, 0.0f, 1.0f };
    VkRect2D whole = { { 0, 0 }, { vk.width, vk.height } };
    VkClearValue black = { { { 0.0f, 0.0f, 0.0f, 1.0f } } };   /* [rexglue-native thread2] 2026-12-01 winfit */
    VkDescriptorSet sets[OUTPUT_SETS];

    if (make_output_parts() || make_output_pass(TARGET_FORMAT)) {
        window_ramp.failed = 1;
        fprintf(stderr, "[ngl_vk] the window's color table can't be drawn: the window shows the target as drawn\n");
        return -1;
    }
    if (!window_ramp.image || window_ramp.width != vk.width || window_ramp.height != vk.height) {
        window_ramp_free();
        if (make_image(vk.width, vk.height, 1, TARGET_FORMAT,
                       VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                           VK_IMAGE_USAGE_SAMPLED_BIT,             /* [acct2-fh] 11-14: window_fx reads it too */
                       &window_ramp.image, &window_ramp.memory, &window_ramp.view)) {
            window_ramp.failed = 1;
            fprintf(stderr, "[ngl_vk] no image for the window's color table: the window shows the target as drawn\n");
            return -1;
        }
        window_ramp.width = vk.width;
        window_ramp.height = vk.height;
        fprintf(stderr, "[ngl_vk] the window shows the target through a color table (%ux%u)\n", vk.width, vk.height);
    }
    if (!window_ramp.framebuffer || window_ramp.pass != vk.output_pass) {
        vkDestroyFramebuffer(vk.device, window_ramp.framebuffer, NULL);
        window_ramp.framebuffer = VK_NULL_HANDLE;
        framebuffer_info.renderPass = vk.output_pass;
        framebuffer_info.attachmentCount = 1;
        framebuffer_info.pAttachments = &window_ramp.view;
        framebuffer_info.width = vk.width;
        framebuffer_info.height = vk.height;
        framebuffer_info.layers = 1;
        if (vkCreateFramebuffer(vk.device, &framebuffer_info, NULL, &window_ramp.framebuffer) != VK_SUCCESS) {
            window_ramp.failed = 1;
            fprintf(stderr, "[ngl_vk] no framebuffer for the window's color table: the target as drawn\n");
            return -1;
        }
        window_ramp.pass = vk.output_pass;
    }
    /* the table, when it changed (the game sets its ramp rarely) */
    if (!vk.table_ready || memcmp(vk.table_words, window_ramp.table, sizeof vk.table_words)) {
        VkBufferImageCopy copy = { 0 };

        memcpy(vk.table_words, window_ramp.table, sizeof vk.table_words);
        memcpy(vk.table_upload_data, window_ramp.table, sizeof vk.table_words);
        output_barrier(vk.commands, vk.table_image,
                       vk.table_ready ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED,
                       VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT,
                       VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
        copy.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        copy.imageSubresource.layerCount = 1;
        copy.imageExtent.width = 256;
        copy.imageExtent.height = 1;
        copy.imageExtent.depth = 1;
        vkCmdCopyBufferToImage(vk.commands, vk.table_upload, vk.table_image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1,
                               &copy);
        output_barrier(vk.commands, vk.table_image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                       VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT,
                       VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                       VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
        vk.table_ready = 1;
    }
    /* the target as the draw left it (drawn, perhaps copied out), to be sampled; the image, its old frame dropped */
    output_barrier(vk.commands, vk.target, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                   VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                   VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
                   VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
                   VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
    output_barrier(vk.commands, window_ramp.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                   0, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                   VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
    pass.renderPass = vk.output_pass;
    pass.framebuffer = window_ramp.framebuffer;
    pass.renderArea = whole;
    /* [rexglue-native thread2] 2026-12-01 winfit: the pass now clears (make_output_pass); every pixel here is drawn
     * over the black, so the picture is unchanged */
    pass.clearValueCount = 1;
    pass.pClearValues = &black;
    vkCmdBeginRenderPass(vk.commands, &pass, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdSetViewport(vk.commands, 0, 1, &viewport);
    vkCmdSetScissor(vk.commands, 0, 1, &whole);
    vkCmdBindPipeline(vk.commands, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.output_pipeline);
    sets[0] = vk.output_target_set;
    sets[1] = vk.output_table_set;
    vkCmdBindDescriptorSets(vk.commands, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.output_layout, 0, OUTPUT_SETS, sets, 0,
                            NULL);
    vkCmdDraw(vk.commands, 3, 1, 0, 0);
    vkCmdEndRenderPass(vk.commands);
    /* the image ready to be blitted; the target back to where the draws leave it */
    output_barrier(vk.commands, window_ramp.image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                   VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                   VK_ACCESS_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                   VK_PIPELINE_STAGE_TRANSFER_BIT);
    output_barrier(vk.commands, vk.target, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                   0, 0, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
    return 0;
}

/* [acct2-fh] 2026-11-14: window_fx's two images and their framebuffers freed (the GPU done with them). */
static void window_fx_free_images(void)
{
    uint32_t i;

    for (i = 0; i < 2; i++) {
        vkDestroyFramebuffer(vk.device, window_fx.framebuffer[i], NULL);
        vkDestroyImageView(vk.device, window_fx.view[i], NULL);
        vkDestroyImage(vk.device, window_fx.image[i], NULL);
        vkFreeMemory(vk.device, window_fx.memory[i], NULL);
        window_fx.framebuffer[i] = VK_NULL_HANDLE;
        window_fx.view[i] = VK_NULL_HANDLE;
        window_fx.image[i] = VK_NULL_HANDLE;
        window_fx.memory[i] = VK_NULL_HANDLE;
    }
    window_fx.width = window_fx.height = 0;
}

/* [acct2-fh] 2026-11-14: all of window_fx's own Vulkan parts freed (its sets go with vk.descriptor_pool); the three
 * settings are kept. */
static void window_fx_free(void)
{
    if (!vk.device)
        return;
    window_fx_free_images();
    vkDestroyPipeline(vk.device, window_fx.cas, NULL);
    vkDestroyPipeline(vk.device, window_fx.easu, NULL);
    vkDestroyPipeline(vk.device, window_fx.rcas, NULL);
    vkDestroyPipelineLayout(vk.device, window_fx.layout, NULL);
    vkDestroyRenderPass(vk.device, window_fx.pass, NULL);
    window_fx.cas = window_fx.easu = window_fx.rcas = VK_NULL_HANDLE;
    window_fx.layout = VK_NULL_HANDLE;
    window_fx.pass = VK_NULL_HANDLE;
    window_fx.target_set = window_fx.image_set[0] = window_fx.image_set[1] = window_fx.ramp_set = VK_NULL_HANDLE;
    window_fx.target_view = window_fx.ramp_view = VK_NULL_HANDLE;
    window_fx.failed = 0;
}

/* [acct2-fh] 2026-11-14: one image of a set (binding 0) pointed at a view, read in SHADER_READ_ONLY_OPTIMAL. */
static void window_fx_point(VkDescriptorSet set, VkImageView view)
{
    VkDescriptorImageInfo image_info = { 0 };
    VkWriteDescriptorSet write = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };

    image_info.sampler = vk.sampler;
    image_info.imageView = view;
    image_info.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    write.dstSet = set;
    write.dstBinding = 0;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.pImageInfo = &image_info;
    vkUpdateDescriptorSets(vk.device, 1, &write, 0, NULL);
}

/* [acct2-fh] 2026-11-14: window_fx's pass (the image's contents not kept: every pixel drawn is drawn), its layout,
 * its three pipelines (quad.vert's triangle over the viewport) and its three sets. Made once for a device. */
static int window_fx_make_parts(void)
{
    VkAttachmentDescription attachment = { 0 };
    VkAttachmentReference color = { 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
    VkSubpassDescription subpass = { 0 };
    VkRenderPassCreateInfo pass_info = { VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO };
    VkPushConstantRange push = { VK_SHADER_STAGE_FRAGMENT_BIT, 0, 4 * sizeof(float) };
    VkPipelineLayoutCreateInfo layout_info = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
    VkDescriptorSetLayout layouts[WINDOW_FX_SETS] = { vk.set_layout, vk.set_layout, vk.set_layout, vk.set_layout };
    VkDescriptorSet sets[WINDOW_FX_SETS] = { VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE };
    VkDescriptorSetAllocateInfo set_info = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };

    if (window_fx.target_set)
        return 0;
    if (!window_fx.pass) {
        attachment.format = TARGET_FORMAT;
        attachment.samples = VK_SAMPLE_COUNT_1_BIT;
        attachment.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachment.initialLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        attachment.finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        subpass.colorAttachmentCount = 1;
        subpass.pColorAttachments = &color;
        pass_info.attachmentCount = 1;
        pass_info.pAttachments = &attachment;
        pass_info.subpassCount = 1;
        pass_info.pSubpasses = &subpass;
        CHECK(vkCreateRenderPass(vk.device, &pass_info, NULL, &window_fx.pass));
    }
    if (!window_fx.layout) {
        layout_info.setLayoutCount = 1;
        layout_info.pSetLayouts = &vk.set_layout;
        layout_info.pushConstantRangeCount = 1;
        layout_info.pPushConstantRanges = &push;
        CHECK(vkCreatePipelineLayout(vk.device, &layout_info, NULL, &window_fx.layout));
    }
    if ((!window_fx.cas && make_fullscreen_pipeline(window_cas_frag_spirv, sizeof window_cas_frag_spirv,
                                                    window_fx.layout, window_fx.pass, 0, &window_fx.cas)) ||
        (!window_fx.easu && make_fullscreen_pipeline(window_easu_frag_spirv, sizeof window_easu_frag_spirv,
                                                     window_fx.layout, window_fx.pass, 0, &window_fx.easu)) ||
        (!window_fx.rcas && make_fullscreen_pipeline(window_rcas_frag_spirv, sizeof window_rcas_frag_spirv,
                                                     window_fx.layout, window_fx.pass, 0, &window_fx.rcas)))
        return -1;
    set_info.descriptorPool = vk.descriptor_pool;
    set_info.descriptorSetCount = WINDOW_FX_SETS;
    set_info.pSetLayouts = layouts;
    CHECK(vkAllocateDescriptorSets(vk.device, &set_info, sets));
    window_fx.target_set = sets[0];
    window_fx.image_set[0] = sets[1];
    window_fx.image_set[1] = sets[2];
    window_fx.ramp_set = sets[3];
    window_fx.target_view = window_fx.ramp_view = VK_NULL_HANDLE;     /* pointed when first read */
    return 0;
}

/* [acct2-fh] 2026-11-14: window_fx's two images at width x height (each drawn into and read, then copied out), their
 * framebuffers, and their sets pointed at them. */
static int window_fx_make_images(uint32_t width, uint32_t height)
{
    VkFramebufferCreateInfo framebuffer_info = { VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO };
    uint32_t i;

    window_fx_free_images();
    for (i = 0; i < 2; i++) {
        if (make_image(width, height, 1, TARGET_FORMAT,
                       VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                       &window_fx.image[i], &window_fx.memory[i], &window_fx.view[i]))
            return -1;
        framebuffer_info.renderPass = window_fx.pass;
        framebuffer_info.attachmentCount = 1;
        framebuffer_info.pAttachments = &window_fx.view[i];
        framebuffer_info.width = width;
        framebuffer_info.height = height;
        framebuffer_info.layers = 1;
        CHECK(vkCreateFramebuffer(vk.device, &framebuffer_info, NULL, &window_fx.framebuffer[i]));
        window_fx_point(window_fx.image_set[i], window_fx.view[i]);
    }
    window_fx.width = width;
    window_fx.height = height;
    return 0;
}

/* [acct2-fh] 2026-11-14: one of window_fx's passes: pipeline reads set (with the four push constants) and draws the
 * corner (0, 0) to (width, height) of image[into], left in COLOR_ATTACHMENT_OPTIMAL. The image's old contents are
 * dropped, after the reads of an earlier pass of this frame. */
static void window_fx_draw(int into, VkPipeline pipeline, VkDescriptorSet set, uint32_t width, uint32_t height,
                           const float push[4])
{
    VkRenderPassBeginInfo begin = { VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO };
    VkViewport viewport = { 0.0f, 0.0f, (float)width, (float)height, 0.0f, 1.0f };
    VkRect2D area = { { 0, 0 }, { width, height } };

    output_barrier(vk.commands, window_fx.image[into], VK_IMAGE_LAYOUT_UNDEFINED,
                   VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, 0, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                   VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
                   VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
    begin.renderPass = window_fx.pass;
    begin.framebuffer = window_fx.framebuffer[into];
    begin.renderArea = area;
    vkCmdBeginRenderPass(vk.commands, &begin, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdSetViewport(vk.commands, 0, 1, &viewport);
    vkCmdSetScissor(vk.commands, 0, 1, &area);
    vkCmdBindPipeline(vk.commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
    vkCmdBindDescriptorSets(vk.commands, VK_PIPELINE_BIND_POINT_GRAPHICS, window_fx.layout, 0, 1, &set, 0, NULL);
    vkCmdPushConstants(vk.commands, window_fx.layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, 4 * sizeof(float), push);
    vkCmdDraw(vk.commands, 3, 1, 0, 0);
    vkCmdEndRenderPass(vk.commands);
}

/* [acct2-fh] 2026-11-14: recorded into this frame's commands from record_window_copy, after the read-back: the
 * finished target (TRANSFER_SRC_OPTIMAL, and back so after) through CAS (passes 0: window_cas.frag, its 3 x 3 read
 * one shown pixel apart) or FSR 1 (passes EASU passes, each to at most twice the last size and the last to width x
 * height, then RCAS at width x height) into one of window_fx's images, ping-pong. draw() has finished the last frame
 * (finish_frame) before this is recorded, so the images and sets are free to be made again or pointed elsewhere.
 * Returns the image holding the picture (in TRANSFER_SRC_OPTIMAL), or -1 when the parts can't be made (said once:
 * smooth from then on). */
static int window_fx_record(uint32_t width, uint32_t height, int passes, int from_ramp)
{
    VkDescriptorSet from = VK_NULL_HANDLE, source_set;
    VkImage source;
    uint32_t from_width = vk.width, from_height = vk.height;
    float push[4];
    int into = 0, pass;

    if (window_fx_make_parts() ||
        ((width != window_fx.width || height != window_fx.height) && window_fx_make_images(width, height))) {
        window_fx.failed = 1;
        window_fx_free_images();
        fprintf(stderr, "[ngl_vk] the window's CAS / FSR 1 can't be made: the window shows the picture smooth\n");
        return -1;
    }
    /* [acct2-fh] 11-14 stage 5c: the source is the target, or the color table's image (window_ramp_record has just
     * drawn it, the picture's size, left in TRANSFER_SRC_OPTIMAL as the target is) */
    if (from_ramp) {
        if (window_fx.ramp_view != window_ramp.view) {
            window_fx_point(window_fx.ramp_set, window_ramp.view);
            window_fx.ramp_view = window_ramp.view;
        }
        source = window_ramp.image;
        source_set = window_fx.ramp_set;
    } else {
        if (window_fx.target_view != vk.target_view) {
            window_fx_point(window_fx.target_set, vk.target_view);
            window_fx.target_view = vk.target_view;
        }
        source = vk.target;
        source_set = window_fx.target_set;
    }
    output_barrier(vk.commands, source, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                   VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                   VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
                   VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
                   VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
    if (passes > 0) {
        from = source_set;
        for (pass = 0; pass < passes; pass++) {
            uint32_t to_width = pass + 1 == passes || from_width * 2 > width ? width : from_width * 2;
            uint32_t to_height = pass + 1 == passes || from_height * 2 > height ? height : from_height * 2;

            push[0] = (float)from_width;
            push[1] = (float)from_height;
            push[2] = (float)to_width;
            push[3] = (float)to_height;
            window_fx_draw(into, window_fx.easu, from, to_width, to_height, push);
            output_barrier(vk.commands, window_fx.image[into], VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                           VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                           VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                           VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
            from = window_fx.image_set[into];
            from_width = to_width;
            from_height = to_height;
            into ^= 1;
        }
        push[0] = (float)width;
        push[1] = (float)height;
        push[2] = window_fx.fsr_reduction;              /* stops: the shader's sharpness is 2 to the minus that */
        push[3] = 0.0f;
        window_fx_draw(into, window_fx.rcas, from, width, height, push);
    } else {
        push[0] = 1.0f / (float)width;
        push[1] = 1.0f / (float)height;
        push[2] = -1.0f / (8.0f + (5.0f - 8.0f) * window_fx.cas_sharpness);   /* -1 / mix(8, 5, sharpness) */
        push[3] = 0.0f;
        window_fx_draw(into, window_fx.cas, source_set, width, height, push);
    }
    output_barrier(vk.commands, window_fx.image[into], VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                   VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                   VK_ACCESS_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                   VK_PIPELINE_STAGE_TRANSFER_BIT);
    output_barrier(vk.commands, source, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                   0, 0, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
    return into;
}
