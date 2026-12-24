/* Part of ngl_vk.c (included there, in order; lines 352-914 of the one-file version): all of the renderer's state: the big `vk` block and the settings kept across a restart. */
/* One extra split-screen view's grass (vk.grass_extra below, ngl_vk_add_grass). Declared out here, not inside the
 * block, so that C++ sees it under the same name as C does. */
struct grass_view {
    uint32_t blade;
    uint32_t patch_count;
    int32_t scissor_x, scissor_y;
    uint32_t scissor_width, scissor_height;
#if defined(NGL_VK_GRASS_SIZED)
    struct ngl_vk_grass_patch *patches;     /* grass_capacity of them */
#else
    struct ngl_vk_grass_patch patches[MAX_GRASS_PATCHES];
#endif
};

static struct {
    VkInstance instance;
    VkPhysicalDevice gpu;
    VkDevice device;
    VkQueue queue;
    uint32_t queue_family;
    VkCommandPool command_pool;
    VkCommandBuffer commands;
    VkFence done;

    /* the target, and the host's copy of it */
    uint32_t width, height;
    VkImage target;
    VkDeviceMemory target_memory;
    VkImageView target_view;
    VkImage depth;
    VkDeviceMemory depth_memory;
    VkImageView depth_view;
    VkRenderPass render_pass;
    VkFramebuffer framebuffer;
    VkBuffer readback;
    VkDeviceMemory readback_memory;
    void *readback_pixels;
    int drawn;

    /* the picture being drawn, and the buffer it is copied in through */
    uint32_t picture_width, picture_height;
    VkImage picture;
    VkDeviceMemory picture_memory;
    VkImageView picture_view;
    VkBuffer upload;
    VkDeviceMemory upload_memory;
    void *upload_pixels;

    VkSampler sampler;
    /* [acct2-bro] 2026-11-12: the same sampler with anisotropy, for the textures with smaller levels; none
     * (VK_NULL_HANDLE) unless it was asked for and the device has the feature on (ngl_vk_set_anisotropy) */
    VkSampler aniso_sampler;
    float anisotropy;                   /* its samples at most */
    int anisotropy_feature;             /* the device in use has samplerAnisotropy on */
    VkDescriptorSetLayout set_layout;
    VkDescriptorPool descriptor_pool;
    VkDescriptorSet set;
    VkPipelineLayout pipeline_layout;
    VkPipeline pipeline;

    /* textures, numbered from 1 (0 is the frame's picture) */
    struct {
        VkImage image;
        VkDeviceMemory memory;
        VkImageView view;
        VkDescriptorSet set;
        int cube;                       /* [rexglue-native] rn34: a cube (ngl_vk_texture_cube), not a 2D texture */
    } textures[MAX_TEXTURES + 1];
    uint32_t texture_count;
    /* [rexglue-native] 2026-11-09 rn34: a 1 x 1 black cube, bound in set 6 for every draw that has no cube of its own
     * (mesh.frag declares the gun metal's cube there) */
    VkImage empty_cube;
    VkDeviceMemory empty_cube_memory;
    VkImageView empty_cube_view;
    VkDescriptorSet empty_cube_set;
    /* [rexglue-native] 2026-11-09: batched textures (ngl_vk_set_batched_textures). A new texture's levels wait in this
     * frame's half of a staging buffer; their copies are recorded at the start of the next draw's commands (that draw's
     * frame then owns the half until it is done, finish_frame) and the next textures go in the other half, as the
     * meshes' staging does (side220). */
    int batch_textures;
    VkBuffer texture_staging;
    VkDeviceMemory texture_staging_memory;
    uint8_t *texture_staging_data;
    VkDeviceSize texture_staged;        /* bytes used in this half */
    uint32_t texture_staging_half;
    uint32_t pending_count;             /* new textures waiting in this half */
    struct {
        uint32_t texture;               /* its number */
        uint32_t level_count;
        VkBufferImageCopy copies[MAX_TEXTURE_LEVELS];   /* each level's place in the staging buffer */
    } pending[MAX_PENDING_TEXTURES];
    uint64_t batched_textures, texture_flushes;          /* since ngl_vk_take_texture_uploads */

    /* 2D quads */
    VkPipelineLayout quad_layout;
    VkPipeline quad_pipeline;
    /* [rexglue-native-render] 2026-11-11 rn48l: the same, adding (NGL_VK_QUAD_ADD), and which of the two is bound in
     * the quads' loops (0 the plain one) */
    VkPipeline quad_add_pipeline;
    int quad_bound_added;
    VkBuffer vertices;
    VkDeviceMemory vertex_memory;
    void *vertex_data;
    /* 3D meshes: every mesh's corners and indices, and this frame's draws */
    VkPipelineLayout mesh_layout;
    int fabric_sets;                    /* [rexglue-native] 1: the layout has the fabric's sets 4 and 5 (mesh.frag) */
    VkPipeline mesh_pipeline;
    /* [acct2-bro] 2026-11-13 rn69a: the same with the faces that wind clockwise on the screen culled (NGL_VK_CULL_CW;
     * the mesh pipeline's front faces), and with the others culled (NGL_VK_CULL_CCW); VK_NULL_HANDLE: not made */
    VkPipeline mesh_cull_pipeline[2];
    VkPipeline mesh_blend_pipeline;     /* the same, blended by alpha, not writing depth */
    VkPipeline mesh_add_pipeline;       /* and added (NGL_VK_BLEND_ADD), taken away (NGL_VK_BLEND_SUBTRACT) */
    VkPipeline mesh_subtract_pipeline;
    /* [acct2-bro] 2026-11-22 defect E: premultiplied (NGL_VK_BLEND_PREMULTIPLIED); VK_NULL_HANDLE: not made */
    VkPipeline mesh_premultiplied_pipeline;
    VkPipeline mesh_multiply_pipeline;  /* [waw-decomp] 2026-11-10: multiplied (NGL_VK_BLEND_MULTIPLY: decals) */
    VkPipeline mesh_decal_pipeline;     /* [rexglue-native stlo 2026-11-16] the scene decal list's (NGL_VK_BLEND_DECAL) */
    VkPipeline mesh_decal_alpha_pipeline;   /* [rexglue-native stlo 2026-11-16] the decal list's blended ones (NGL_VK_BLEND_DECAL_ALPHA) */
    VkPipeline mesh_decal_depth_pipeline;   /* [rexglue-native stlo 2026-11-17] the depth-writing ones (NGL_VK_BLEND_DECAL_DEPTH) */
    VkPipeline mesh_mark_pipeline;      /* impactmark: the bullet impact marks' (NGL_VK_BLEND_MARK); 0: not made */
    VkPipeline mesh_product_pipeline;   /* oldclasses batch 5: behind x color (NGL_VK_BLEND_PRODUCT); 0: not made */
    VkPipeline mesh_blend_depth_pipeline;   /* oldclasses batch 8: blended, writing depth (NGL_VK_BLEND_ALPHA_DEPTH); 0: not made */
    /* oldclasses batch 11 (ngl_vk.h tail_draw): the NGL_VK_TAIL_WATER draws' MSAA twins, [0] mesh_blend_pipeline's,
     * [1] mesh_blend_depth_pipeline's (make_water_msaa; 0: not made); the tail drawn this frame, its draws drawn so
     * (this frame so far, the last frame) */
    VkPipeline water_msaa_pipeline[2];
    int tail_drawn;
    uint32_t tail_now, tail_count;
    /* oldclasses batch 9 (ngl_vk.h NGL_VK_BLEND_DEPTH_ONLY and the rest); 0: not made */
    VkPipeline mesh_depth_only_pipeline, mesh_alpha_behind_pipeline, mesh_add_behind_pipeline;
    VkPipeline mesh_subtract_behind_pipeline, mesh_opaque_depth_pipeline;
    float decal_depth_constant;             /* [rexglue-native stlo 2026-11-17] ngl_vk_set_decal_depth_bias */
    float decal_depth_slope;                /* [rexglue-native stlo 2026-11-17] */
    VkBuffer mesh_corners, mesh_indices;
    VkDeviceMemory mesh_corner_memory, mesh_index_memory;
    float *mesh_corner_data;        /* mapped, when the corners are in memory the host sees (side220: not by default) */
    uint16_t *mesh_index_data;
    /* side220: the corners and indices in the GPU's own memory (the GPU had read every corner over the bus every
     * frame), written through a staging buffer of two halves: the copies wait in this frame's half and are recorded at
     * the start of the next draw, then that draw's frame owns the half until it is done (finish_frame) */
    int geometry_on_gpu;
    int geometry_in_host_memory;    /* ngl_vk_set_geometry_on_gpu(0): the old way, for comparing */
    VkBuffer staging;
    VkDeviceMemory staging_memory;
    uint8_t *staging_data;
    VkDeviceSize staged;            /* bytes used in this half */
    uint32_t staging_half;
    uint32_t copy_count[2];         /* copies waiting, into the corners (0) and into the indices (1) */
    VkBufferCopy copies[2][MAX_STAGED_COPIES];
    uint64_t staged_bytes, staging_flushes;    /* since ngl_vk_take_staging */
    uint32_t corners_used, indices_used, frame_corners_used;
    uint32_t frame_corner_half;     /* side214: which half of the frames' corners this frame writes (0 or 1) */
    int frame_corners_written;      /* this frame wrote some, so the next one takes the other half */
    struct {
        uint32_t first_corner, first_index, index_count;
    } meshes[MAX_MESHES + 1];
    uint32_t mesh_count;
    struct ngl_vk_mesh_draw *draws;
    uint32_t draw_count;
    /* the grass (ngl_vk_set_grass): its pipeline, its constants' set, the shared blades, and this frame's patches */
    VkDescriptorSetLayout grass_set_layout;
    VkDescriptorPool grass_pool;
    VkDescriptorSet grass_set;
    VkPipelineLayout grass_layout;
    VkPipeline grass_pipeline;
    VkBuffer grass_constants, grass_vertices, grass_indices;
    VkDeviceMemory grass_constant_memory, grass_vertex_memory, grass_index_memory;
    void *grass_constant_data;
    uint32_t grass_index_count, grass_blade;
#if defined(NGL_VK_GRASS_SIZED)
    struct ngl_vk_grass_patch *grass_patches;   /* view 0's, grass_capacity of them (ngl_vk_set_grass_capacity) */
    uint32_t grass_capacity;
    uint32_t grass_views;                        /* the views with arrays (view 0 and grass_views - 1 extras) */
#else
    struct ngl_vk_grass_patch grass_patches[MAX_GRASS_PATCHES];
#endif
    uint32_t grass_patch_count;
    /* [rexglue-native] 2026-11-09: ngl_vk_set_grass_scissor's part (a width or height of 0: the whole target) */
    int32_t grass_scissor_x, grass_scissor_y;
    uint32_t grass_scissor_width, grass_scissor_height;
    /* [rexglue-native thread2] 2026-11-24 split: the extra split-screen views' grass (ngl_vk_add_grass): views 1 to
     * NGL_VK_GRASS_VIEWS - 1, each with its own set over its own block of grass_extra_constants (grass_extra_stride
     * bytes apart; view 0 keeps grass_set and grass_constants, untouched), and its own numbers and patches. */
    VkBuffer grass_extra_constants;
    VkDeviceMemory grass_extra_constant_memory;
    void *grass_extra_constant_data;
    VkDeviceSize grass_extra_stride;
    VkDescriptorSet grass_extra_sets[NGL_VK_GRASS_VIEWS - 1];
    struct grass_view grass_extra[NGL_VK_GRASS_VIEWS - 1];
    uint32_t grass_extra_count;     /* this frame's views added (0: view 0 alone, as before) */
    /* the sun's shadow (ngl_vk_set_sun_shadow): its depth map and the depth-only pass that draws the casters into it;
     * set 3 of the mesh pipelines: the map with a comparing sampler, and the frame's lookup (a uniform buffer) */
    /* [rexglue-native thread2] 2026-11-24 split: one map per split-screen view (ngl_vk_set_sun_shadows). Made at
     * init as before the split work (one layer, one set, a 128-byte uniform buffer: shadow_layers 1); the first frame
     * that asks for more grows them (grow_sun_shadows) to an image of NGL_VK_SUN_SHADOWS layers, each with its own 2D
     * view (its framebuffer's and its set's binding 0), framebuffer, set and uniform block. Map 0 is what the one map was: shadow_view and shadow_set stay its view and set, so the
     * passes that bind the shadow set for its other bindings (glow, depth of field, the effect layer) are unchanged. */
    VkImage shadow_image;
    VkDeviceMemory shadow_memory;
    VkImageView shadow_view;        /* map 0's view (shadow_views[0]; not destroyed on its own) */
    VkImageView shadow_views[NGL_VK_SUN_SHADOWS];
    VkRenderPass shadow_pass;
    VkFramebuffer shadow_framebuffers[NGL_VK_SUN_SHADOWS];
    VkSampler shadow_sampler;
    VkDescriptorSetLayout shadow_set_layout;
    VkDescriptorPool shadow_pool;
    VkDescriptorSet shadow_set;     /* map 0's set (shadow_sets[0]) */
    VkDescriptorSet shadow_sets[NGL_VK_SUN_SHADOWS];
    VkBuffer shadow_uniform;
    VkDeviceMemory shadow_uniform_memory;
    float *shadow_uniform_data;     /* per map, shadow_uniform_stride bytes apart: the lookup (16 floats), then the
                                     * bias, a texel, 0, 0 */
    VkDeviceSize shadow_uniform_stride;     /* 0 until the maps grow (map 0's block alone, at 0) */
    uint32_t shadow_layers;         /* the maps made: 1 (as before the split work) until grow_sun_shadows makes all */
    int shadow_grow_failed;         /* the maps couldn't be grown once: not tried again (said once) */
    VkBuffer draw_lights;           /* set 3 binding 3: each draw's own lights (DRAW_LIGHT_FLOATS) */
    VkDeviceMemory draw_light_memory;
    float *draw_light_data;
    uint32_t draw_slot_capacity;    /* drawcut: the slots the buffer holds (DRAW_SLOTS_FIRST, then grown) */
    uint8_t *slot_lights_written;   /* drawcut v4: per slot, 1 when its lights' part (vec4s 0-19) isn't all zero */
    uint32_t draw_capacity;         /* drawcut: the draws vk.draws holds (MESH_DRAWS_FIRST, then grown) */
    VkPipeline mesh_shadow_pipeline;
    /* [rexglue-native thread2] 2026-11-24 split: per map, bit i for map i (the one map's flags were 0 or 1) */
    uint32_t shadow_cleared;        /* the maps that have been through their pass once (in their sampled layout) */
    uint32_t shadow_on;             /* the maps this frame has (0: no sun's shadow) */
    float shadow_light[NGL_VK_SUN_SHADOWS][16];     /* this frame's light view-projections */
    /* soft effects (a draw's soft_depth): the main pass in two halves, the opaque meshes' depth copied between them,
     * for blended draws to fade where they near what is behind them (Call of Duty 3's particles) */
    VkRenderPass opaque_pass;       /* the first half: both attachments cleared, the depth kept for the copy */
    VkRenderPass blend_pass;        /* the second: both loaded */
    VkImage soft_depth;             /* the copy, sampled by mesh.frag (set 3, binding 2) */
    VkDeviceMemory soft_depth_memory;
    VkImageView soft_depth_view;
    VkSampler soft_sampler;
    int soft_ready;                 /* the copy is in its sampled layout */
    int soft_live;                  /* drawing the second half: the copy holds this frame's depth */
    /* [acct2-bro] 2026-11-22 rn113: MSAA (ngl_vk_set_msaa; make_msaa_target): the samples in use (0 or 1: none),
     * the multisampled color and depth, the first half's pass and framebuffer, the pass after it (the depth into
     * the one-sample depth, the grass), the pipelines' twins (msaa_slot's order) and their coverage shader */
    uint32_t msaa_samples;
    int msaa_swapped;                   /* the twins are in the one-sample pipelines' places now */
    VkImage msaa_color, msaa_depth;
    VkDeviceMemory msaa_color_memory, msaa_depth_memory;
    VkImageView msaa_color_view, msaa_depth_view;
    VkRenderPass msaa_opaque_pass, msaa_depth_pass;
    VkFramebuffer msaa_framebuffer, msaa_depth_framebuffer;
    VkSampler msaa_sampler;
    VkDescriptorSetLayout msaa_set_layout;
    VkDescriptorPool msaa_pool;
    VkDescriptorSet msaa_set;
    VkPipelineLayout msaa_depth_layout;
    VkPipeline msaa_depth_pipeline;
    VkPipeline msaa_twin[MSAA_TWINS];
    VkShaderModule msaa_mesh_fragment;  /* rn113b: the twins' fragment shader while they are made */
    int msaa_coverage;                  /* rn113b: the twins were made with it */
    /* [acct2-bro] 2026-11-22 rn114: the effect layer's samples (ngl_vk_set_effect_count; make_effect_count): two
     * occlusion queries used in turn, the next one's index, the one this frame's layer counts into and the one
     * the last frame counted into (-1: none), the layer's pixels over the game's screen with it, and the last
     * count (the layer's pixels in the high 32 bits, the samples in the low 32; 0: none yet) */
    VkQueryPool effect_queries;
    VkQueryControlFlags effect_query_flags;
    uint32_t effect_query_next;
    int effect_query_frame, effect_query_last;
    uint64_t effect_screen_frame, effect_screen_last;
    uint64_t effect_count;
    /* [rexglue-native] 2026-11-10: the effect layer (ngl_vk.h effect_layer; make_effect_layer): a color and a depth
     * target of half the main target's width and height. Each frame that has layer draws: the layer's color cleared
     * and its depth filled from the opaque depth's copy (effect_fill_pass, effect_fill_pipeline), the layer's draws
     * with the mesh pipelines (effect_pass: the depth read only, tested and sampled, effect_shadow_set in set 3 with
     * the layer's depth in its binding 2), then the layer over the main target (effect_back_pipeline, in the overlay
     * pass). effect_ready 0: not made, the draws go into the main target. */
    int effect_ready;
    int effect_live;                /* drawing the layer's draws now (draw_meshes part 3) */
    uint32_t effect_width, effect_height;
    VkImage effect_color, effect_depth;
    VkDeviceMemory effect_color_memory, effect_depth_memory;
    VkImageView effect_color_view, effect_depth_view;
    VkRenderPass effect_fill_pass, effect_pass;
    VkFramebuffer effect_framebuffer;
    VkDescriptorPool effect_pool;
    VkDescriptorSet effect_color_set;   /* the layer's color, for the blend back (set 0) */
    VkDescriptorSet effect_shadow_set;  /* the shadow set with the layer's depth in binding 2 */
    VkPipeline effect_fill_pipeline, effect_back_pipeline;
    /* [rexglue-native-fx] 2026-11-11 fx1: the screen warp (ngl_vk_set_screen_warp; Call of Duty 3's heat haze) and its
     * mask. The draws whose blend is NGL_VK_BLEND_HEAT_MASK go into heat_mask (the effect layer's size, its depth, the
     * effect pass: draw_meshes part 4), cleared to 1 and multiplied by (1 - their alpha) each (mesh_heat_pipeline), so
     * it holds 1 - the mask (its alpha does whatever the draws; see mesh_heat_add_pipeline); then, with the layer
     * back over the picture, the target copied (post_copy) and drawn back
     * through the warp's strip (heat_pipeline, in the overlay pass), blended by the mask. heat_ready 0: not made: no
     * warp, the mask draws left out. */
    int heat_ready;                     /* [rexglue-native-fx] 2026-11-11 fx1 */
    int heat_live;                      /* this frame has mask draws (part 4 follows part 3) [rexglue-native-fx] */
    int heat_layout_ok;                 /* heat_mask has been drawn into (its layout known) [rexglue-native-fx] */
    uint32_t warp_count;                /* the next frame's strip's corners (0: none) [rexglue-native-fx] */
    float *warp_corners;                /* as ngl_vk_set_screen_warp took them, 4 floats each [rexglue-native-fx] */
    VkImage heat_mask;                  /* [rexglue-native-fx] 2026-11-11 fx1 */
    VkDeviceMemory heat_mask_memory;    /* [rexglue-native-fx] 2026-11-11 fx1 */
    VkImageView heat_mask_view;         /* [rexglue-native-fx] 2026-11-11 fx1 */
    VkFramebuffer heat_framebuffer;     /* heat_mask and the layer's depth, for effect_pass [rexglue-native-fx] */
    VkDescriptorPool heat_pool;         /* [rexglue-native-fx] 2026-11-11 fx1 */
    VkDescriptorSet heat_mask_set;      /* [rexglue-native-fx] 2026-11-11 fx1 */
    VkPipelineLayout heat_layout;       /* [rexglue-native-fx] 2026-11-11 fx1: the picture's copy, the mask */
    VkPipeline heat_pipeline;           /* [rexglue-native-fx] 2026-11-11 fx1: the strip over the picture */
    VkPipeline mesh_heat_pipeline;      /* the mask draws (made with the mesh pipelines) [rexglue-native-fx] */
    /* [clock-effects-audit] 2026-12-22: the mask draws of NGL_VK_BLEND_HEAT_MASK_ADD: alpha x alpha taken from
     * heat_mask's alpha, its other channels left alone; null when it couldn't be made (such draws are left out) */
    VkPipeline mesh_heat_add_pipeline;
    /* [acct2-bro] 2026-11-22 Camo lane: the camo pass (ngl_vk.h camo_texture; make_camo, draw_camo): by the draw's
     * culling (none, NGL_VK_CULL_CW, NGL_VK_CULL_CCW), and their MSAA twins for the multisampled first half */
    VkPipeline camo_pipeline[3];
    VkPipeline camo_msaa_pipeline[3];
    uint32_t camo_count;                /* [acct2-bro] 2026-11-22 Camo lane: camo passes drawn (ngl_vk_camo_count) */
    /* [acct2-bro] 2026-11-28 proven1128 (ngl_vk.h): the four choices, each 0 until a port makes one */
    float shadow_fade_share;            /* ngl_vk_set_sun_shadow_fade: the maps' outer share faded */
    float far_fade_far, far_fade_per_unit;  /* ngl_vk_set_far_fade: the far plane's depth, 1 / the band (0: none) */
    float far_fade_models;  /* [rexglue-native thread2] 2026-12-08 drawdist: ngl_vk_set_far_fade_models (0: none) */
    /* [rexglue-native thread2] 2026-12-08 drawdist part 2: ngl_vk_set_far_fade_models_quarters: each quarter's far (0:
     * far_fade_models) and the target's middle in pixels (0, 0: no quarters) */
    float far_fade_quarters[NGL_VK_FAR_FADE_QUARTERS], far_fade_middle[2];
    int msaa_layers;                    /* ngl_vk_set_msaa_layers */
    int msaa_layers_drawn;              /* this frame's second layers went into the multisampled first half */
    uint32_t msaa_layers_now, msaa_layer_count;     /* drawn so: this frame so far, the last frame */
    VkPipeline layer_msaa_pipeline;     /* the blended mesh pipeline's state, multisampled (make_layer_msaa) */
    float world_floor;                  /* ngl_vk_set_world_depth_floor (0: none) */
    VkViewport mesh_view;               /* the viewport the meshes of the pass being recorded go through */
    VkBuffer warp_buffer;               /* [rexglue-native-fx] 2026-11-11 fx1: the strip as drawn (host memory) */
    VkDeviceMemory warp_memory;         /* [rexglue-native-fx] 2026-11-11 fx1 */
    float *warp_data;                   /* [rexglue-native-fx] 2026-11-11 fx1: warp_buffer, mapped */
    /* [rexglue-native] 2026-11-10: the sky glow (ngl_vk_set_glow; Call of Duty 3's, drawn each frame after its tint).
     * Two targets of GLOW_SIZE x GLOW_SIZE (the game's are 256 x 256 whatever the picture's size). In a frame with a
     * glow, after the tint's draw: the target copied (post_copy), its sky alone drawn small into glow 0
     * (glow_first_pipeline: the opaque depth says where nothing is drawn), glow_passes blurs to and fro between the
     * two (glow_blur_pipeline, in the dof's blur pass), then the last one added over the game's screen in the
     * overlay pass (glow_add_pipeline), before the motion blur, post effect 7 and the quads. glow_ready 0: not made,
     * no glow. */
    int glow_ready;
    int glow_on;                        /* this frame has a glow (ngl_vk_set_glow) */
    float glow_tap, glow_gain, glow_strength;   /* ngl_vk_set_glow's, the tap in the small target's pixels */
    float glow_lean, glow_toward[2];
    uint32_t glow_passes;
    /* [rexglue-native thread2 ssview] 2026-12-08: ngl_vk_set_glow_views' views for this frame (0: none, one glow for
     * the whole screen), each one's rectangle (left, top, right, bottom in the game's screen's 0..1) and its lean and
     * point; each view's glow is made and added on its own (draw_glow), as the game's are */
    uint32_t glow_view_count;
    float glow_view_rect[NGL_VK_GLOW_VIEWS][4];
    float glow_view_lean[NGL_VK_GLOW_VIEWS], glow_view_toward[NGL_VK_GLOW_VIEWS][2];
    VkPipelineLayout glow_layout;       /* a sampled picture, the shadow set, eight floats */
    VkImage glow_image[2];
    VkDeviceMemory glow_memory[2];
    VkImageView glow_view[2];
    VkFramebuffer glow_framebuffer[2];
    VkDescriptorPool glow_pool;
    VkDescriptorSet glow_set[2];
    VkSampler glow_sampler;             /* filtered; black past the edges, as the game fetches its glow targets */
    VkPipeline glow_first_pipeline, glow_blur_pipeline, glow_add_pipeline;
    /* [cod2-native] 2026-11-24: the IW engine's bloom (ngl_vk_set_bloom): the sky glow's targets, sets and adding
     * with a first pass and a blur of its own (bloom_first.frag, bloom_blur.frag), and a layout of its own for their
     * 32 floats. bloom_on: this frame's glow is the bloom (glow_on is set with it). bloom_ready 0: none. */
    int bloom_ready;
    int bloom_on;
    int bloom_tried;    /* [cod2-native] g5: make_bloom asked once (on the first ngl_vk_set_bloom that wants it) */
    float bloom_setup[4];
    float bloom_taps[BLOOM_MOST_BLURS][32];
    uint32_t bloom_blurs;
    VkPipelineLayout bloom_layout;
    VkPipeline bloom_first_pipeline, bloom_blur_pipeline;
    /* [cod2-native] 2026-11-24 g4: the IW sky bleed (glow_apply_sky_bleed): the sky's share and color blurred by the
     * bloom's own passes, the picture drawn toward that color by saturate(2 x share) x bloom_sky_bleed */
    float bloom_sky_bleed;
    VkPipeline bloom_bleed_pipeline;
    /* depth of field (ngl_vk_set_depth_of_field): after the second half, the target shrunk to a half and a quarter of
     * its size (two blits), blurred across into dof_temp and down back into dof_quarter, then mixed over the target
     * by the opaque depth in the overlay pass, the main pass's third part, which the quads are drawn in after it */
    VkImage dof_half, dof_quarter, dof_temp;
    VkDeviceMemory dof_half_memory, dof_quarter_memory, dof_temp_memory;
    VkImageView dof_half_view, dof_quarter_view, dof_temp_view;
    uint32_t dof_width, dof_height;     /* the quarter's size */
    VkRenderPass dof_blur_pass;         /* one color attachment at the quarter's size, left ready to sample */
    VkFramebuffer dof_quarter_framebuffer, dof_temp_framebuffer;
    VkDescriptorSet dof_quarter_set, dof_temp_set;
    VkPipelineLayout dof_blur_layout, dof_mix_layout;
    VkPipeline dof_blur_pipeline, dof_mix_pipeline;
    VkRenderPass overlay_pass;          /* the target loaded (and left to be copied out), the depth not used */
    int dof_on;                         /* this frame has depth of field */
    /* its near depth, far depth, keep depth and blanket; [acct2-bro] 2026-11-13 rn64a: then the bands' scale (0: a
     * ramp between the two depths), the front depth and its amount, and one not used */
    float dof_focus[8];
    /* [rexglue-native thread2] 2026-11-24: the menus' blur by view (ngl_vk_set_blanket_rects), for this frame */
    uint32_t blanket_rect_count;
    float blanket_rects[NGL_VK_BLANKET_RECTS][4], blanket_amounts[NGL_VK_BLANKET_RECTS], blanket_dims[NGL_VK_BLANKET_RECTS];
    /* a tint (ngl_vk_set_tint): after the depth of field, the target copied whole and drawn back over itself, toned */
    VkImage post_copy;
    VkDeviceMemory post_copy_memory;
    VkImageView post_copy_view;
    VkDescriptorSet post_copy_set;
    VkPipelineLayout tint_layout;
    VkPipeline tint_pipeline;
    VkImage post_history;               /* the last frame's 3D after the tint's pass (ngl_vk_set_motion_blur) */
    VkDeviceMemory post_history_memory;
    VkImageView post_history_view;
    VkDescriptorSet post_history_set;
    int history_layout_ok;              /* post_history has been put in its sampled layout once */
    int motion_on;                      /* this frame blends with the last one (and keeps itself for the next) */
    uint64_t frames_done, history_frame; /* frames drawn; the one post_history holds (0: none) */
    int tint_on;                        /* this frame has a tint (or a brightness, or a motion blur) */
    uint32_t lookup_table;              /* ngl_vk_set_color_lookup's table this frame (0: none) */
    /* [rexglue-native] 2026-11-11 rn47g: post effect 4 as the game draws it (ngl_vk_set_afterimage): the picture it
     * keeps from frame to frame, sampled through after_set (in the tint's set 2); after_frame: the frame that last
     * wrote it (0: never) */
    VkImage after_image;
    VkDeviceMemory after_memory;
    VkImageView after_view;
    VkDescriptorSet after_set;
    int after_on;                       /* this frame has it */
    float after_share, after_inset;     /* its share of the kept picture; how far in the kept picture is read */
    uint64_t after_frame;
    /* [rexglue-native] 2026-11-11 rn48b: the game keeps that picture at a quarter of the screen's width and height (320 x 180 for
     * 1280 x 720), so its trails are soft; with after_small_on the picture is shrunk into after_small_image (a
     * quarter of the target's size, made with the rest) and stretched back into after_image, both filtered, in place
     * of the copy (ngl_vk_set_afterimage_small). [rexglue-native] 2026-11-11 rn48c: tint.frag reads the kept picture pixel by pixel in the
     * second pass, so a quarter-size one read directly filled only a corner (lvl bf); after_small_set is unused */
    VkImage after_small_image;
    VkDeviceMemory after_small_memory;
    VkImageView after_small_view;
    VkDescriptorSet after_small_set;
    uint32_t after_small_width, after_small_height;
    int after_small_on;
    uint32_t under_count;               /* [rexglue-native] 2026-11-11 rn47i: ngl_vk_set_quads_under_effects' count
                                         * this frame (0: none) */
    int keep_frame;                     /* [rexglue-native] 2026-11-11 rn47n: this frame's finished picture is
                                         * kept in post_history for the next (ngl_vk_keep_last_frame) */
    /* [rexglue-native thread2] 2026-12-01 P16 #11: the post effects by split-screen view (ngl_vk_set_post_view) */
    int post_view_plus1;                /* the view the post setters write, plus 1 (0: the whole picture) */
    uint32_t post_view_mask;            /* the views given numbers this frame (bit per view) */
    float post_view_rect[NGL_VK_POST_VIEWS][4];
    float post_view_tint[NGL_VK_POST_VIEWS][32];    /* each view's as tint below */
    float post_view_after[NGL_VK_POST_VIEWS][2];    /* each view's afterimage share and inset (share 0: none) */
    float tint[32];                     /* the weights times the exposure, the amount, the color, the keep depth; then
                                         * the brightness and the power (ngl_vk_set_brightness; 1, 1 for none), the
                                         * last frame's share (ngl_vk_set_motion_blur; 0 for none), the color look-up
                                         * (1 on); [rexglue-native] 2026-11-10 rn41b: then post effect 7's twelve
                                         * (ngl_vk_set_film; all 0 for none), as tint.frag's film, film_gray and
                                         * film_move; rn47g: then tint.frag's after (24 to 27; was 24 floats), 0 in
                                         * every draw but the afterimage's first; [waw-decomp] 2026-11-11: then
                                         * tint.frag's tweak (28 to 31; was 28 floats, now 128 bytes, the push
                                         * constants Vulkan always allows): the film tweak's delta and 1 for on
                                         * (ngl_vk_set_film_tweak, which puts its bias and base where the weights and
                                         * the color are), 0 in every draw but the tint's own */
    /* the window (ngl_vk_set_window): its surface and swapchain, while draws are shown in it */
    VkSurfaceKHR surface;
    VkSwapchainKHR swapchain;
    VkFormat swap_format;
    VkExtent2D swap_extent;
    uint32_t swap_count;
    VkImage swap_images[MAX_SWAP_IMAGES];
    VkSemaphore swap_ready;                         /* the acquired image is free to be written */
    VkSemaphore swap_shown[MAX_SWAP_IMAGES];        /* that image's copy is done: it can be shown */
    int swap_stale;                                 /* the window changed: make the swapchain again */
    /* someone else's device (ngl_vk_init_on_device): left to its owner at shutdown, its queue held through theirs */
    int borrowed;
    ngl_vk_queue_lock queue_lock;
    ngl_vk_queue_unlock queue_unlock;
    void *queue_user;
    int no_readback;                /* ngl_vk_set_readback(0) */
    int frame_pending;              /* a draw's work may still be on the GPU (frames overlap on a borrowed device) */
    uint64_t gpu_wait_ns;           /* side219: time finish_frame waited for the GPU, since ngl_vk_take_gpu_wait */
    uint32_t gpu_waits;             /* and how many times it waited */
    int read_back;                  /* the last draw copied the target out */
    /* ngl_vk_output: the target drawn into another image through a color table, in a pass made for that image's
     * format, with its own command buffer, fence and framebuffer (made each time, freed the next) */
    VkFormat output_format;
    VkRenderPass output_pass;
    VkPipelineLayout output_layout;
    VkPipeline output_pipeline;
    VkDescriptorSet output_target_set, output_table_set;
    VkImage table_image;            /* 256 x 1, the table's red, green and blue */
    VkDeviceMemory table_memory;
    VkImageView table_view;
    VkBuffer table_upload;
    VkDeviceMemory table_upload_memory;
    void *table_upload_data;
    uint32_t table_words[256];      /* what table_image holds */
    int table_ready;                /* table_image has been filled once (and is in its sampled layout) */
    VkCommandBuffer output_commands;
    VkFence output_done;
    int output_pending;             /* output_done waits on the last output */
    VkFramebuffer output_framebuffer;
    /* [acct2-bro] 2026-11-08: a frame recorded by a lower layer (ngl_vk_begin_frame .. ngl_vk_end_frame) */
    int low_frame_open;             /* begun and not yet ended */
    /* [rexglue-native thread2] 2026-11-24: a frame's commands are being recorded or submitted now (draw, or
     * ngl_vk_end_frame's submit with its overlay): ngl_vk_set_target_size must not run */
    int recording;
    int low_showing;                /* it has a window image (acquired at the begin) */
    uint32_t low_window_image;
    VkPhysicalDeviceFeatures enabled_features;  /* the device's, as its owner says (ngl_vk_set_device_features) */
    int block_textures;     /* [acct2-bro] 2026-11-23 c3camo v2: BC7 textures can be made (ngl_vk_texture_blocks) */
    /* [rexglue-native thread2] 2026-11-24: depth probes (ngl_vk_probe_depth; made at the first points): the next
     * draw's points and the frame they are for, the host buffer the texels go into (two slots of
     * NGL_VK_DEPTH_PROBES floats, taken in turn), each slot's frame, points, state and which points were on the
     * target, and the newest finished frame's depths (ngl_vk_probe_results) */
    float probe_points[NGL_VK_DEPTH_PROBES][2];
    uint32_t probe_count;
    uint64_t probe_frame;
    VkBuffer probe_buffer;
    VkDeviceMemory probe_memory;
    float *probe_mapped;
    uint32_t probe_next_slot;
    uint64_t probe_slot_frame[2];
    uint32_t probe_slot_count[2];
    int probe_slot_state[2];        /* PROBE_FREE, PROBE_RECORDED (in the commands being made), PROBE_SUBMITTED */
    uint8_t probe_slot_on_target[2][NGL_VK_DEPTH_PROBES];
    float probe_depths[NGL_VK_DEPTH_PROBES];
    uint32_t probe_depth_count;
    uint64_t probe_depth_frame;
} vk;

/* What ngl_vk_set_window was given (kept across ngl_vk_shutdown, which clears vk) */
static struct {
    const char *const *extensions;
    uint32_t extension_count;
    ngl_vk_surface_maker make_surface;
    void *user;
    uint32_t width, height;
    int present_mode;
} window;

static char device_name[VK_MAX_PHYSICAL_DEVICE_NAME_SIZE];
/* [acct2-bro] 2026-11-12: what ngl_vk_set_anisotropy asked for (settings: they stay across ngl_vk_shutdown) */
static float anisotropy_asked = 1.0f;
/* [rexglue-native thread2] 2026-12-01 aniso-live: ngl_vk_set_anisotropy_live changed anisotropy_asked after the start;
 * apply_anisotropy makes the samplers again at the next frame's start */
static int anisotropy_change_pending;
static uint64_t anisotropy_change_frame;    /* vk.frames_done when the change came (for the stderr line) */
static int anisotropy_fence_misses;         /* frame starts whose 0 ns fence check found it not signalled */
/* [rexglue-native thread2] 2026-12-01 weapon-p1: ngl_vk_set_anisotropy_floor's samples (1: the game's own alone), and
 * whether it was called before ngl_vk_init (ngl_vk's own device then turns samplerAnisotropy on when it can) */
static float anisotropy_floor = 1.0f;
static int anisotropy_floor_asked;
static int anisotropy_on_borrowed_device;
/* [acct2-bro] 2026-11-12 rn61a: ngl_vk_set_shown_scale: the target is this many times the shown picture each way */
static uint32_t shown_scale = 1u;
/* [acct2-bro] 2026-11-22 rn113: ngl_vk_set_msaa: the samples asked for the 3D scene (1: none) */
static uint32_t msaa_wanted = 1u;
/* [acct2-bro] 2026-11-22 rn114: ngl_vk_set_effect_count: the effect layer's samples counted, and whether a
 * borrowed device has occlusionQueryPrecise on (as its owner made it) */
static int effect_count_wanted, effect_precise_on_borrowed_device;
/* [acct2-bro] 2026-11-23 c3camo v2: ngl_vk_set_block_textures: asked for, and whether a borrowed device has
 * textureCompressionBC on (as its owner made it) */
static int block_textures_asked, block_textures_on_borrowed_device;
/* [rexglue-native thread2] 2026-11-24: ngl_vk_set_target_size has been called (once is enough; it stays across
 * ngl_vk_shutdown, as the window's settings do). The port then asks for its picture at the size it is shown, so the
 * window copy is one to one when the target fits (record_window_copy); a port that never calls it keeps the copy
 * scaled to fit, exactly as before. */
static int target_size_asked;

/* [rexglue-native thread2] 2026-11-24 rz: reversed depth (ngl_vk.h ngl_vk_set_reversed_depth). reversed_depth_wanted
 * is the caller's setting (it stays across ngl_vk_shutdown, as MSAA's does); reversed_depth_built is the convention
 * the pipelines in use were made for. They differ only from the call until the next draw (apply_reversed_depth), so
 * everything recorded reads reversed_depth_built, never the wanted one. Off (0, the default) every choice below is
 * the one ngl_vk made before the setting existed, value for value. */
static int reversed_depth_wanted;
static int reversed_depth_built;
static float effect_depth_share = 1.0f;  /* [acct2-bro] 2026-11-28 tents1128 eb: ngl_vk_set_effect_depth_share */
/* The specialization constant the depth-reading shaders flip on (dof_mix, tint, effect_back, glow_first,
 * bloom_first, mesh.vert and mesh.frag: `layout(constant_id = 1) const int REVERSED_DEPTH = 0`). ID 0 is mesh.frag's
 * MSAA_SAMPLES (msaa_twin). Pipelines made without it (pSpecializationInfo NULL, as before) take the default 0. */
#define REVERSED_DEPTH_CONSTANT_ID 1u
static const int32_t reversed_depth_one = 1;
static const VkSpecializationMapEntry reversed_depth_entry = { REVERSED_DEPTH_CONSTANT_ID, 0, sizeof(int32_t) };
static const VkSpecializationInfo reversed_depth_special = { 1, &reversed_depth_entry, sizeof(int32_t),
                                                             &reversed_depth_one };
