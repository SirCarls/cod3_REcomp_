/* Part of ngl_vk.c (included there, in order; lines 2545-2646 of the one-file version): the render passes of the picture's two halves. */

/* The render pass leaves the target ready to be copied out. */
/* [rexglue-native] 2026-11-09: the subpass dependencies of the main pass, its two halves and the overlay pass. Render
 * passes are only compatible (and these share the main pass's pipelines and framebuffer) when they are identical apart
 * from load and store operations and layouts, their dependencies included: rn2's run under the validation layer had
 * 3.2 million "RenderPasses incompatible ... srcSubpass" errors from the halves' own dependencies, rn3's 325,000 from
 * the overlay pass's. So all four use this one set, the union of what each needs:
 *  in: the last pass's (or the first half's) depth and colors, the blits' reads and the blur's writes, and the last
 *      frame's readers of the target (its copies out, ngl_vk_output's pass), before this pass clears, loads or reads
 *      them (the overlay pass samples in its fragment shader);
 *  out: the depth and colors to the copies after the pass (the target's copy out, the first half's depth copy) and the
 *      first half's colors to the second. */
static void target_pass_dependencies(VkSubpassDependency dependencies[2])
{
    memset(dependencies, 0, 2 * sizeof *dependencies);
    dependencies[0].srcSubpass = VK_SUBPASS_EXTERNAL;
    dependencies[0].dstSubpass = 0;
    dependencies[0].srcStageMask = TARGET_LAST_USES | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dependencies[0].dstStageMask = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
                                   VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                                   VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;      /* the overlay pass's reads */
    dependencies[0].srcAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    dependencies[0].dstAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
                                    VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT |
                                    VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_SHADER_READ_BIT;
    dependencies[1].srcSubpass = 0;
    dependencies[1].dstSubpass = VK_SUBPASS_EXTERNAL;
    dependencies[1].srcStageMask = VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT |
                                   VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dependencies[1].dstStageMask = VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dependencies[1].srcAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    dependencies[1].dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT |
                                    VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
}

/* The main pass in two halves, for soft effects (draw): the first clears both attachments and leaves the depth in the
 * transfer layout for the copy; the second loads both and ends as the main pass does. Both are compatible with the
 * main pass (the same attachments and dependencies), so its pipelines and framebuffer serve them. */
static int make_half_pass(int second, VkRenderPass *pass)
{
    VkAttachmentDescription attachments[2] = { { 0 }, { 0 } };
    VkAttachmentReference color = { 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
    VkAttachmentReference depth = { 1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL };
    VkSubpassDescription subpass = { 0 };
    VkSubpassDependency dependencies[2];
    VkRenderPassCreateInfo pass_info = { VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO };

    attachments[0].format = TARGET_FORMAT;
    attachments[0].samples = VK_SAMPLE_COUNT_1_BIT;
    attachments[0].loadOp = second ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_CLEAR;
    attachments[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    attachments[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachments[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachments[0].initialLayout = second ? VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED;
    attachments[0].finalLayout = second ? VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL
                                        : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    attachments[1].format = DEPTH_FORMAT;
    attachments[1].samples = VK_SAMPLE_COUNT_1_BIT;
    attachments[1].loadOp = second ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_CLEAR;
    attachments[1].storeOp = second ? VK_ATTACHMENT_STORE_OP_DONT_CARE : VK_ATTACHMENT_STORE_OP_STORE;
    attachments[1].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachments[1].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachments[1].initialLayout = second ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL
                                          : VK_IMAGE_LAYOUT_UNDEFINED;
    attachments[1].finalLayout = second ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL
                                        : VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &color;
    subpass.pDepthStencilAttachment = &depth;
    target_pass_dependencies(dependencies);     /* [rexglue-native] 2026-11-09: the main pass's own */
    pass_info.attachmentCount = 2;
    pass_info.pAttachments = attachments;
    pass_info.subpassCount = 1;
    pass_info.pSubpasses = &subpass;
    pass_info.dependencyCount = 2;
    pass_info.pDependencies = dependencies;
    CHECK(vkCreateRenderPass(vk.device, &pass_info, NULL, pass));
    return 0;
}

/* ---------------------------------------------------------------------------------------------------------------
 * [acct2-bro] 2026-11-22 rn113: MSAA for the 3D scene's opaque half (ngl_vk_set_msaa; Call of Duty 3's owner, 11-22
 * 08:38: "The gun models need some anti-aliasing", 08:39: "The in-game msaa needs to be improved", 08:43-08:44: the
 * tree leaves, "density, lighting"). The first half's meshes (the world, the guns, the characters, every cut-out:
 * leaves, fences, wires) are drawn into multisampled color and depth (msaa_opaque_pass) and the color resolved into
 * the target. Then one pass over the target with one sample (msaa_resolve_depth): the multisampled depth goes into
 * the one-sample depth (msaa_depth.frag, each pixel's first sample) and the grass is drawn as before, with its
 * one-sample pipeline. From there the frame is the one-sample frame: copy_soft_depth, the second half (blended
 * draws, decals, effects), the effect layer, the post effects, the quads and the copies out are unchanged.
 * rn113c: the grass stays out of the samples: its multisampled twin hung the GPU (VK_ERROR_DEVICE_LOST on an RTX
 * 3080 at the first frame with grass, x243 to x246; the validation layer saw no error), and drawn with one sample
 * after the resolve it is drawn exactly as without MSAA. The opaque mesh pipelines get multisampled twins, made
 * right after each with the same state (msaa_twin), swapped into their places for the first half only
 * (msaa_swap_pipelines); with the fabric's sets the twins use mesh.frag's coverage build (rn113b: a cut-out's edge
 * takes its share of the pixel's samples). Nothing of this is made unless MSAA is asked for: with 1 (the default)
 * every pass, pipeline and frame is as before. */
static void depth_barrier(VkImage image, VkImageLayout from, VkImageLayout to, VkAccessFlags from_access,
                          VkAccessFlags to_access, VkPipelineStageFlags from_stage, VkPipelineStageFlags to_stage);
static int draw_grass(void);
static void mesh_viewport(const VkViewport *view);  /* [acct2-bro] 2026-11-28 proven1128 (5) */
static int draw_grass_floored(float *floor_now);     /* [acct2-bro] 2026-11-28 proven1128 (5) */
