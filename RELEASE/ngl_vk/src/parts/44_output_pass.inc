/* Part of ngl_vk.c (included there, in order; lines 13078-13328 of the one-file version): the final picture drawn into an image owned by someone else. */

/* ngl_vk_output's color table (256 x 1), its upload buffer, its two sets, its command buffer and fence: made once. */
static int make_output_parts(void)
{
    VkDescriptorSetLayout layouts[OUTPUT_SETS] = { vk.set_layout, vk.set_layout };
    VkDescriptorSet sets[OUTPUT_SETS] = { VK_NULL_HANDLE, VK_NULL_HANDLE };
    VkDescriptorSetAllocateInfo set_info = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
    VkDescriptorImageInfo images[OUTPUT_SETS] = { { 0 }, { 0 } };
    VkWriteDescriptorSet writes[OUTPUT_SETS] = { { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET },
                                                 { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET } };
    VkPipelineLayoutCreateInfo layout_info = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
    VkCommandBufferAllocateInfo command_info = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
    VkFenceCreateInfo fence_info = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    uint32_t i;

    if (vk.output_layout)
        return 0;
    if (make_image(256, 1, 1, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                   &vk.table_image, &vk.table_memory, &vk.table_view) ||
        make_host_buffer(sizeof vk.table_words, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, &vk.table_upload,
                         &vk.table_upload_memory, &vk.table_upload_data))
        return -1;
    set_info.descriptorPool = vk.descriptor_pool;
    set_info.descriptorSetCount = OUTPUT_SETS;
    set_info.pSetLayouts = layouts;
    CHECK(vkAllocateDescriptorSets(vk.device, &set_info, sets));
    vk.output_target_set = sets[0];
    vk.output_table_set = sets[1];
    images[0].sampler = vk.sampler;
    images[0].imageView = vk.target_view;
    images[0].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    images[1] = images[0];
    images[1].imageView = vk.table_view;
    for (i = 0; i < OUTPUT_SETS; i++) {
        writes[i].dstSet = sets[i];
        writes[i].dstBinding = 0;
        writes[i].descriptorCount = 1;
        writes[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        writes[i].pImageInfo = &images[i];
    }
    vkUpdateDescriptorSets(vk.device, OUTPUT_SETS, writes, 0, NULL);
    command_info.commandPool = vk.command_pool;
    command_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    command_info.commandBufferCount = 1;
    CHECK(vkAllocateCommandBuffers(vk.device, &command_info, &vk.output_commands));
    CHECK(vkCreateFence(vk.device, &fence_info, NULL, &vk.output_done));
    layout_info.setLayoutCount = OUTPUT_SETS;
    layout_info.pSetLayouts = layouts;
    CHECK(vkCreatePipelineLayout(vk.device, &layout_info, NULL, &vk.output_layout));
    return 0;
}

/* ngl_vk_output's pass and pipeline for images of this format (made again if the format changes). The image is put
 * in the attachment layout before the pass and taken to its final layout after it, so the pass itself changes no
 * layout and waits for nothing (the barriers around it do). */
static int make_output_pass(VkFormat format)
{
    VkAttachmentDescription attachment = { 0 };
    VkAttachmentReference color = { 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
    VkSubpassDescription subpass = { 0 };
    VkRenderPassCreateInfo pass_info = { VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO };

    if (vk.output_pass && vk.output_format == format)
        return 0;
    if (vk.output_pass) {
        if (vk.output_pending)
            vkWaitForFences(vk.device, 1, &vk.output_done, VK_TRUE, WAIT_NS);
        vk.output_pending = 0;
        vkDestroyFramebuffer(vk.device, vk.output_framebuffer, NULL);
        vkDestroyPipeline(vk.device, vk.output_pipeline, NULL);
        vkDestroyRenderPass(vk.device, vk.output_pass, NULL);
        vk.output_framebuffer = VK_NULL_HANDLE;
        vk.output_pipeline = VK_NULL_HANDLE;
        vk.output_pass = VK_NULL_HANDLE;
    }
    attachment.format = format;
    attachment.samples = VK_SAMPLE_COUNT_1_BIT;
    /* [rexglue-native thread2] 2026-12-01 winfit: cleared (to the black each begin gives), no longer DONT_CARE:
     * ngl_vk_output now draws only the fit's place, and the bars around it must be black every time, never what the
     * image held. window_ramp_record, the pass's other user, draws every pixel and gives black too. Pipelines made
     * for the pass are unaffected: a load op is not part of render pass compatibility. A clear at the pass's start
     * costs next to nothing on most GPUs (a fast clear, or free on tiled ones), less than clearing only the bars
     * with vkCmdClearAttachments, which ngl_vk's loader table doesn't have. */
    attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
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
    CHECK(vkCreateRenderPass(vk.device, &pass_info, NULL, &vk.output_pass));
    vk.output_format = format;
    if (make_fullscreen_pipeline(output_frag_spirv, sizeof output_frag_spirv, vk.output_layout, vk.output_pass, 0,
                                 &vk.output_pipeline)) {
        vkDestroyRenderPass(vk.device, vk.output_pass, NULL);
        vk.output_pass = VK_NULL_HANDLE;
        return -1;
    }
    return 0;
}

/* A layout change of one color image, recorded into commands. */
static void output_barrier(VkCommandBuffer commands, VkImage image, VkImageLayout from, VkImageLayout to,
                           VkAccessFlags from_access, VkAccessFlags to_access, VkPipelineStageFlags from_stage,
                           VkPipelineStageFlags to_stage)
{
    VkImageMemoryBarrier barrier = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER };

    barrier.srcAccessMask = from_access;
    barrier.dstAccessMask = to_access;
    barrier.oldLayout = from;
    barrier.newLayout = to;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = image;
    barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    barrier.subresourceRange.levelCount = 1;
    barrier.subresourceRange.layerCount = 1;
    vkCmdPipelineBarrier(commands, from_stage, to_stage, 0, 0, NULL, 0, NULL, 1, &barrier);
}

int ngl_vk_output(uint64_t image, uint64_t view, uint32_t format, uint32_t width, uint32_t height,
                  uint32_t after_stages, uint32_t final_layout, uint32_t ready_stages, uint32_t ready_access,
                  const uint32_t *table)
{
    static uint32_t identity[256];
    VkImage output = HANDLE_FROM_BITS(VkImage, image);
    VkImageView output_view = HANDLE_FROM_BITS(VkImageView, view);
    VkCommandBufferBeginInfo begin = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    VkFramebufferCreateInfo framebuffer_info = { VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO };
    VkRenderPassBeginInfo pass = { VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO };
    VkSubmitInfo submit = { VK_STRUCTURE_TYPE_SUBMIT_INFO };
    VkRect2D whole = { { 0, 0 }, { width, height } };
    /* [rexglue-native thread2] 2026-12-01 winfit: the picture's place in the image (the window fit); the viewport
     * and scissor are that place, so the full-screen triangle's picture_uv runs 0..1 across it alone */
    VkRect2D place = { { 0, 0 }, { 0, 0 } };
    VkViewport viewport;
    VkClearValue black = { { { 0.0f, 0.0f, 0.0f, 1.0f } } };
    VkDescriptorSet sets[OUTPUT_SETS];
    VkCommandBuffer commands;
    uint32_t i;
    int fit;

    if (!vk.borrowed || !vk.drawn || !output || !output_view || !width || !height)
        return -1;
    fit = ngl_vk_window_fit();
    say_center_fallback(fit, "the output image", width, height, &output_center_fallback_said);
    /* the same place a port maps the mouse with (INTEGER's whole multiple too; drawn by this pipeline's filter) */
    ngl_vk_window_rect(vk.width, vk.height, width, height, &place.offset.x, &place.offset.y, &place.extent.width,
                       &place.extent.height);
    viewport.x = (float)place.offset.x;
    viewport.y = (float)place.offset.y;
    viewport.width = (float)place.extent.width;
    viewport.height = (float)place.extent.height;
    viewport.minDepth = 0.0f;
    viewport.maxDepth = 1.0f;
    if (make_output_parts() || make_output_pass((VkFormat)format))
        return -1;
    if (!identity[255])
        for (i = 0; i < 256; i++)
            identity[i] = i | i << 8 | i << 16 | 0xFF000000u;
    if (!table)
        table = identity;
    /* the last output is done with its command buffer, its framebuffer and the table's upload buffer */
    if (vk.output_pending) {
        CHECK(vkWaitForFences(vk.device, 1, &vk.output_done, VK_TRUE, WAIT_NS));
        vk.output_pending = 0;
    }
    vkDestroyFramebuffer(vk.device, vk.output_framebuffer, NULL);
    vk.output_framebuffer = VK_NULL_HANDLE;
    framebuffer_info.renderPass = vk.output_pass;
    framebuffer_info.attachmentCount = 1;
    framebuffer_info.pAttachments = &output_view;
    framebuffer_info.width = width;
    framebuffer_info.height = height;
    framebuffer_info.layers = 1;
    CHECK(vkCreateFramebuffer(vk.device, &framebuffer_info, NULL, &vk.output_framebuffer));

    commands = vk.output_commands;
    CHECK(vkResetFences(vk.device, 1, &vk.output_done));
    CHECK(vkResetCommandBuffer(commands, 0));
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    CHECK(vkBeginCommandBuffer(commands, &begin));
    /* the table, when it changed (the game writes its gamma ramp rarely) */
    if (!vk.table_ready || memcmp(vk.table_words, table, sizeof vk.table_words)) {
        VkBufferImageCopy copy = { 0 };

        memcpy(vk.table_words, table, sizeof vk.table_words);
        memcpy(vk.table_upload_data, table, sizeof vk.table_words);
        output_barrier(commands, vk.table_image,
                       vk.table_ready ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED,
                       VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT,
                       VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
        copy.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        copy.imageSubresource.layerCount = 1;
        copy.imageExtent.width = 256;
        copy.imageExtent.height = 1;
        copy.imageExtent.depth = 1;
        vkCmdCopyBufferToImage(commands, vk.table_upload, vk.table_image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1,
                               &copy);
        output_barrier(commands, vk.table_image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                       VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT,
                       VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                       VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
        vk.table_ready = 1;
    }
    /* the target as the draw left it (ready to be copied), to be sampled; the owner's image, its old contents dropped,
     * once its last users are done with it */
    output_barrier(commands, vk.target, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                   VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
                   VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
                   VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
    output_barrier(commands, output, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, 0,
                   VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                   after_stages ? (VkPipelineStageFlags)after_stages : VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                   VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
    pass.renderPass = vk.output_pass;
    pass.framebuffer = vk.output_framebuffer;
    pass.renderArea = whole;                /* the whole image cleared to black (the pass's load op), bars and all */
    pass.clearValueCount = 1;
    pass.pClearValues = &black;
    vkCmdBeginRenderPass(commands, &pass, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdSetViewport(commands, 0, 1, &viewport);
    vkCmdSetScissor(commands, 0, 1, &place);    /* [rexglue-native thread2] 2026-12-01 winfit: the place only */
    vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.output_pipeline);
    sets[0] = vk.output_target_set;
    sets[1] = vk.output_table_set;
    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.output_layout, 0, OUTPUT_SETS, sets, 0,
                            NULL);
    vkCmdDraw(commands, 3, 1, 0, 0);
    vkCmdEndRenderPass(commands);
    /* the owner's image to where they read it; the target back to where the draws leave it */
    output_barrier(commands, output, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, (VkImageLayout)final_layout,
                   VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, (VkAccessFlags)ready_access,
                   VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                   ready_stages ? (VkPipelineStageFlags)ready_stages : VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
    output_barrier(commands, vk.target, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                   0, 0, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
    CHECK(vkEndCommandBuffer(commands));
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &commands;
    CHECK(submit_to_queue(&submit, vk.output_done));
    vk.output_pending = 1;
    return 0;
}
