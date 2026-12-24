# ngl_vk module map: appendix (every function and state field by class)

Made by survey/ownership.py from ngl_vk.c md5 8312a866 (14,443 lines). `name@line(lines)`; a leading `*` marks a
function in the public C interface (ngl_vk.h). "State" is what the class will own: members of the old `vk` block
(zeroed at shutdown) and, after "kept:", the loose file-level variables (they survive shutdown: settings asked
for before the renderer starts). "Reads" lists other classes whose state its functions touch today, i.e. the
accessors it needs. Names in this file are the working names used by the survey scripts: Msaa is MsaaTarget in the
map, SizedParts becomes the SizedResources interface, and Swapchain here also holds WindowPresenter.

## Foundation

### GpuDevice (28 functions, 588 lines, 6 public)
Functions: find_memory@1009(14), make_host_buffer_cached@1027(27), make_host_buffer@1055(5), make_device_buffer@1062(26), make_image_or_cube@1091(43), make_image@1136(5), point_image@1145(18), make_shader@1164(9), gpu_has_device_extension@1178(33), gpu_type_rank@1220(4), choose_gpu@1225(49), make_commands@1276(16), submit_to_queue@2122(13), wait_until_idle@2138(9), finish_frame@2155(18), *ngl_vk_take_gpu_wait@2174(10), make_device@2185(81), start_own_device@9154(70), *ngl_vk_init@9225(12), start_on_device@9240(51), *ngl_vk_init_on_device@9292(14), *ngl_vk_device_name@9347(4), *ngl_vk_loader@9353(4), image_barrier@9358(5), levels_barrier@9365(6), layers_barrier@9373(18), depth_barrier@10045(17), *ngl_vk_set_device_features@12997(7)
State: instance, gpu, device, queue, queue_family, command_pool, commands, done, anisotropy_feature, borrowed, queue_lock, queue_unlock, queue_user, frame_pending, gpu_wait_ns, gpu_waits, enabled_features; kept: device_name
Reads: EffectLayer: effect_count_wanted, effect_query_flags; PipelineCacheFile: pcache; Samplers: anisotropy_asked, anisotropy_floor_asked; Swapchain: surface; TextureStore: block_textures, block_textures_asked; ZProbe: zprobe_asked_before_init
Calls into: DepthProbe, DeviceLossProbe, StartupLog, Swapchain, TextureStore, ZProbe. Called by: Camo, DepthOfField, DepthProbe, DeviceLossProbe, DrawLights, EffectLayer, FrameRecorder, Glow, Grass, MeshDrawList, MeshPipelines, MeshStore, Msaa, OutputPass, PostEffects, QuadBatch, RenderTarget, ScreenWarp, SizedParts, SunShadows, Swapchain, TexturePool, TextureStore, WindowColorRamp, WindowReadback, WindowSharpening, ZProbe.

### StartupLog (5 functions, 61 lines, 0 public)
Functions: now_ns@1294(7), start_log_monotonic_ns@1318(16), start_step@1338(22), start_log_begin@1362(11), start_log_end@1374(5)
State: none; kept: start_log
Reads: nothing of another class
Calls into: none. Called by: GpuDevice, PipelineCacheFile, Samplers, Swapchain.

### PipelineCacheFile (8 functions, 237 lines, 3 public)
Functions: pcache_begin@1430(83), pcache_create_graphics@1519(42), pcache_summary@1563(13), pcache_save@1582(58), pcache_end@1643(10), *ngl_vk_set_pipeline_cache_name@9313(16), *ngl_vk_set_pipeline_cache_feedback@9330(4), *ngl_vk_save_pipeline_cache@9335(11)
State: none; kept: pcache_settings, pcache
Reads: GpuDevice: borrowed, device, gpu
Calls into: StartupLog. Called by: Camo, DeviceLossProbe, Grass, MeshPipelines, Msaa, QuadBatch, ScreenWarp.

### DeviceLossProbe (18 functions, 394 lines, 1 public)
Functions: *ngl_vk_set_f1_probe@1694(10), f1_message@1705(15), f1_has_layer@1722(15), f1_has_instance_extension@1738(15), f1_instance@1756(46), f1_after_instance@1804(25), f1_on_borrowed@1831(10), f1_has_device_extension@1842(4), f1_device@1849(31), f1_device_has@1881(7), f1_after_device@1889(17), f1_checkpoint@1907(6), f1_mark_name@1914(6), f1_device_lost@1923(59), f1_grass_list@1985(42), f1_make_grass_twin@2030(46), f1_grass_in_samples@2079(19), f1_free@2099(21)
State: none; kept: f1
Reads: GpuDevice: borrowed, commands, device, gpu, instance, queue; Grass: grass_plain_built; Msaa: msaa_opaque_pass, msaa_samples, msaa_swapped; Samplers: addresses
Calls into: GpuDevice, MeshStore, PipelineCacheFile. Called by: GpuDevice, Grass, MeshDrawList.

## Window

### WindowFit (6 functions, 71 lines, 5 public)
Functions: *ngl_vk_set_window_scaling@9472(5), *ngl_vk_set_window_fit@9478(5), *ngl_vk_window_fit@9484(6), *ngl_vk_fit_rect@9495(28), *ngl_vk_window_rect@9528(18), say_center_fallback@9549(9)
State: none; kept: window_scaling, window_copy_said, window_fit_chosen, window_fit_set, window_integer_stretch_said, window_center_filter_said, window_center_fallback_said, output_center_fallback_said
Reads: RenderTarget: height, target_size_asked, width
Calls into: none. Called by: OutputPass, Swapchain.

### WindowOverlay (4 functions, 117 lines, 1 public)
Functions: window_overlay_free_views@2302(15), window_overlay_free@2319(7), *ngl_vk_set_window_overlay@9606(5), window_overlay_make@9615(90)
State: none; kept: window_overlay
Reads: GpuDevice: device; Swapchain: swap_count, swap_extent, swap_format, swap_images
Calls into: none. Called by: Swapchain.

### WindowReadback (5 functions, 117 lines, 2 public)
Functions: window_readback_free@9707(15), *ngl_vk_set_window_readback@9723(11), *ngl_vk_window_pixels@9735(19), window_format_bytes@9757(17), window_readback_record@9778(55)
State: none; kept: window_readback
Reads: GpuDevice: borrowed, commands, device; Swapchain: surface, swap_extent, swap_format, swap_images, swap_stale, swapchain
Calls into: GpuDevice. Called by: Swapchain.

### WindowColorRamp (3 functions, 124 lines, 1 public)
Functions: *ngl_vk_set_window_table@9441(6), window_ramp_free@13331(16), window_ramp_record@13354(102)
State: table_image, table_memory, table_view, table_upload, table_upload_memory, table_upload_data, table_words, table_ready; kept: window_ramp
Reads: GpuDevice: commands, device; OutputPass: output_layout, output_pass, output_pipeline, output_table_set, output_target_set; RenderTarget: height, target, width; WindowSharpening: window_fx
Calls into: GpuDevice, OutputPass. Called by: Swapchain.

### WindowSharpening (8 functions, 237 lines, 1 public)
Functions: *ngl_vk_set_window_sharpness@9585(8), window_fx_free_images@13458(16), window_fx_free@13477(17), window_fx_point@13496(15), window_fx_make_parts@13514(57), window_fx_make_images@13574(24), window_fx_draw@13602(23), window_fx_record@13633(77)
State: none; kept: window_fx
Reads: GpuDevice: commands, device; RenderTarget: height, target, target_view, width; Samplers: sampler; TextureStore: descriptor_pool, set_layout; WindowColorRamp: window_ramp
Calls into: GpuDevice, MeshPipelines, OutputPass. Called by: Swapchain.

### Swapchain (12 functions, 522 lines, 4 public)
Functions: has_swapchain_extension@1213(4), free_swapchain@2327(21), make_swapchain@2352(148), drop_window@2502(7), *ngl_vk_set_window@2510(12), *ngl_vk_set_present_mode@2524(8), *ngl_vk_window_resized@2533(7), *ngl_vk_showing@2541(4), acquire_window_image@9397(26), window_image_done@9837(36), record_window_copy@9885(158), submit_and_show@11904(91)
State: surface, swapchain, swap_format, swap_extent, swap_count, swap_images, swap_ready, swap_shown, swap_stale, low_showing, low_window_image; kept: window, shown_scale
Reads: Bloom: bloom_on; DepthOfField: blanket_rect_count, dof_on; FrameRecorder: frames_done, overlay_fn, overlay_user; Glow: glow_on, glow_view_count; GpuDevice: commands, device, done, frame_pending, gpu, instance, queue; MeshStore: frame_corner_half, frame_corners_written; PostEffects: after_on, keep_frame, lookup_table, motion_on, post_view_mask, post_view_plus1, tint_on; QuadBatch: drawn, under_count; RenderTarget: height, no_readback, read_back, readback, target, width; SunShadows: shadow_on; WindowColorRamp: window_ramp; WindowFit: window_center_fallback_said, window_center_filter_said, window_copy_said, window_integer_stretch_said, window_scaling; WindowOverlay: window_overlay; WindowReadback: window_readback; WindowSharpening: window_fx
Calls into: DepthProbe, GpuDevice, StartupLog, WindowColorRamp, WindowFit, WindowOverlay, WindowReadback, WindowSharpening, ZProbe. Called by: FrameRecorder, GpuDevice.

## Targets

### RenderTarget (13 functions, 334 lines, 8 public)
Functions: make_target_sized@3137(29), make_target@3167(66), *ngl_vk_set_shown_scale@3890(4), target_limit_of@9110(9), device_target_limit@9120(7), fit_first_target@9133(18), *ngl_vk_set_readback@9307(4), *ngl_vk_set_clear_color@11383(5), *ngl_vk_target_pixels@13069(9), *ngl_vk_max_target_size@13956(7), *ngl_vk_query_target_limit@13968(56), *ngl_vk_target_size@14027(8), *ngl_vk_set_target_size@14036(112)
State: width, height, target, target_memory, target_view, depth, depth_memory, depth_view, render_pass, framebuffer, readback, readback_memory, readback_pixels, opaque_pass, blend_pass, mesh_view, overlay_pass, no_readback, read_back; kept: target_size_asked, clear_color
Reads: GpuDevice: device, gpu; QuadBatch: drawn; SunShadows: soft_depth, soft_depth_memory, soft_depth_view, soft_sampler; Swapchain: shown_scale
Calls into: GpuDevice, MeshPipelines, Msaa. Called by: SizedParts.

### Msaa (25 functions, 738 lines, 4 public)
Functions: msaa_slot@2649(8), msaa_swap_pipelines@2661(10), msaa_twin@2675(32), msaa_free@2709(50), make_msaa_image@2761(40), make_msaa_opaque_pass@2805(49), make_msaa_depth_parts@2859(142), make_msaa_sized@3010(27), msaa_point@3040(4), make_msaa_target@3045(31), msaa_finish@3079(19), msaa_resolve_depth@3104(29), *ngl_vk_set_msaa@3896(4), *ngl_vk_msaa@3901(4), msaa_keep_recipe@3958(28), msaa_make_twins@3989(58), make_water_msaa@4057(65), make_layer_msaa@4131(73), msaa_layer_kind@4207(5), *ngl_vk_set_msaa_layers@6419(4), *ngl_vk_msaa_layer_count@6424(4), msaa_parts_take@13898(21), msaa_parts_put@13920(13), msaa_parts_free@13934(11), msaa_parts_free_new@13947(7)
State: water_msaa_pipeline, msaa_samples, msaa_swapped, msaa_color, msaa_depth, msaa_color_memory, msaa_depth_memory, msaa_color_view, msaa_depth_view, msaa_opaque_pass, msaa_depth_pass, msaa_framebuffer, msaa_depth_framebuffer, msaa_sampler, msaa_set_layout, msaa_pool, msaa_set, msaa_depth_layout, msaa_depth_pipeline, msaa_twin, msaa_mesh_fragment, msaa_coverage, msaa_layers, msaa_layers_drawn, msaa_layers_now, msaa_layer_count, layer_msaa_pipeline; kept: msaa_wanted, msaa_recipe
Reads: Camo: camo_msaa_pipeline; GpuDevice: commands, device, gpu; MeshPipelines: fabric_sets, mesh_cull_pipeline, mesh_pipeline, reversed_depth_built; RenderTarget: blend_pass, depth_view, height, opaque_pass, render_pass, target_view, width; SunShadows: soft_depth
Calls into: GpuDevice, Grass, MeshDrawList, MeshPipelines, MeshStore, PipelineCacheFile. Called by: Camo, MeshDrawList, MeshPipelines, RenderTarget, SizedParts.

### SizedParts (6 functions, 105 lines, 0 public)
Functions: sized_take@13761(16), sized_put@13779(12), sized_free@13793(18), sized_groups_in_use@13821(28), make_sized@13852(20), sized_point@13874(11)
State: none
Reads: DepthOfField: dof_half, dof_quarter_framebuffer, dof_temp_framebuffer; EffectLayer: effect_ready; GpuDevice: device, gpu; Msaa: msaa_depth_view, msaa_framebuffer, msaa_samples; OutputPass: output_target_set; PostEffects: after_image, after_small_image, post_history; RenderTarget: readback, readback_pixels, target_view; Samplers: sampler; ScreenWarp: heat_ready
Calls into: DepthOfField, EffectLayer, GpuDevice, Msaa, PostEffects, RenderTarget, ScreenWarp, SunShadows. Called by: none.

### OutputPass (4 functions, 242 lines, 1 public)
Functions: make_output_parts@13080(49), make_output_pass@13133(51), output_barrier@13186(18), *ngl_vk_output@13205(124)
State: output_format, output_pass, output_layout, output_pipeline, output_target_set, output_table_set, output_commands, output_done, output_pending, output_framebuffer
Reads: GpuDevice: borrowed, command_pool, device; QuadBatch: drawn; RenderTarget: height, target, target_view, width; Samplers: sampler; TextureStore: descriptor_pool, set_layout; WindowColorRamp: table_image, table_memory, table_ready, table_upload, table_upload_data, table_upload_memory, table_view, table_words; WindowFit: output_center_fallback_said
Calls into: GpuDevice, MeshPipelines, WindowFit. Called by: WindowColorRamp, WindowSharpening.

## Textures

### Samplers (15 functions, 410 lines, 5 public)
Functions: *ngl_vk_set_anisotropy@3863(5), *ngl_vk_anisotropy@3869(4), *ngl_vk_set_anisotropy_live@3875(13), make_filters@6868(23), filtered_set@6893(38), make_addresses@6948(32), addressed_set@6983(40), make_aniso_sampler@7028(15), apply_anisotropy@7062(94), aniso_step@7182(4), sampled_sampler@7187(28), sampled_set@7218(95), *ngl_vk_set_anisotropy_floor@7315(6), *ngl_vk_anisotropy_most@7322(9), address_code@7332(4)
State: sampler, aniso_sampler, anisotropy; kept: anisotropy_asked, anisotropy_change_pending, anisotropy_change_frame, anisotropy_fence_misses, anisotropy_floor, anisotropy_floor_asked, anisotropy_on_borrowed_device, filters, addresses, sampled
Reads: FrameRecorder: frames_done, low_frame_open; GpuDevice: anisotropy_feature, device, done, frame_pending, gpu; TexturePool: pool; TextureStore: set_layout, texture_count, textures
Calls into: StartupLog. Called by: FrameRecorder, MeshDrawList, SunShadows.

### TexturePool (8 functions, 174 lines, 0 public)
Functions: pool_make_grey@7883(43), pool_set_grey@7929(17), pool_destroy@7949(25), pool_collect@7977(22), pool_full@8002(7), pool_number@8013(41), pool_give_back@8057(9), pool_made@8068(10)
State: none; kept: pool
Reads: FrameRecorder: frames_done, low_frame_open, recording; GpuDevice: commands, device, done, frame_pending; Samplers: addresses, filters, sampled, sampler; TextureStore: pending, pending_count, texture_count, textures
Calls into: GpuDevice. Called by: FrameRecorder, TextureStore.

### TextureStore (21 functions, 693 lines, 15 public)
Functions: block_format_sampled@995(12), *ngl_vk_texture_free@8079(13), *ngl_vk_texture_used@8093(5), *ngl_vk_set_texture_reuse@8099(7), *ngl_vk_texture_pool@8107(11), *ngl_vk_texture@8119(4), record_texture_uploads@8127(23), flush_textures@8153(19), stage_texture@8175(23), *ngl_vk_set_batched_textures@8199(23), *ngl_vk_take_texture_uploads@8223(10), *ngl_vk_texture_levels@8235(123), *ngl_vk_set_block_textures@8360(5), *ngl_vk_block_textures@8366(4), stage_blocks@8373(22), *ngl_vk_texture_blocks@8399(122), *ngl_vk_texture_rewrite@8527(51), *ngl_vk_texture_cube@8582(121), *ngl_vk_forget@8706(41), *ngl_vk_room@8766(11), make_empty_cube@8786(43)
State: set_layout, descriptor_pool, textures, texture_count, empty_cube, empty_cube_memory, empty_cube_view, empty_cube_set, batch_textures, texture_staging, texture_staging_memory, texture_staging_data, texture_staged, texture_staging_half, pending_count, pending, batched_textures, texture_flushes, block_textures; kept: block_textures_on_borrowed_device, block_textures_asked
Reads: FrameRecorder: frames_done, low_frame_open, recording; GpuDevice: commands, device, done, gpu; MeshStore: corners_used; Samplers: addresses, aniso_sampler, sampler; TexturePool: pool
Calls into: GpuDevice, TexturePool. Called by: FrameRecorder, GpuDevice.

## Scene

### QuadBatch (6 functions, 175 lines, 2 public)
Functions: bind_quad_pipeline@3358(9), make_quad_pipeline@3368(105), free_picture@7795(17), make_picture@7814(26), *ngl_vk_draw_picture@13049(4), *ngl_vk_draw_quads@13054(14)
State: drawn, picture_width, picture_height, picture, picture_memory, picture_view, upload, upload_memory, upload_pixels, set, pipeline_layout, pipeline, quad_layout, quad_pipeline, quad_add_pipeline, quad_bound_added, vertices, vertex_memory, vertex_data, under_count
Reads: GpuDevice: commands, device; RenderTarget: render_pass; Samplers: sampler; TextureStore: set_layout
Calls into: FrameRecorder, GpuDevice, MeshStore, PipelineCacheFile. Called by: none.

### MeshStore (17 functions, 272 lines, 7 public)
Functions: make_geometry_on_gpu@3751(25), record_staged_copies@3779(18), flush_staged@3802(19), stage@3823(33), *ngl_vk_set_geometry_on_gpu@3857(4), *ngl_vk_take_staging@3924(10), mesh_pool_take@5041(7), mesh_pool_start@5049(32), mesh_pool_release@5083(7), mesh_pool_sync@5092(6), mesh_pool_forget@5100(6), mesh_collect@5109(6), *ngl_vk_mesh@5116(33), *ngl_vk_mesh_free@5152(9), *ngl_vk_mesh_pool@5162(24), *ngl_vk_frame_corners@5187(19), *ngl_vk_forget_meshes@8751(14)
State: mesh_corners, mesh_indices, mesh_corner_memory, mesh_index_memory, mesh_corner_data, mesh_index_data, geometry_on_gpu, geometry_in_host_memory, staging, staging_memory, staging_data, staged, staging_half, copy_count, copies, staged_bytes, staging_flushes, corners_used, indices_used, frame_corners_used, frame_corner_half, frame_corners_written, meshes, mesh_count; kept: mesh_pool, mesh_pool_ready, mesh_pool_memory
Reads: FrameRecorder: frames_done, low_frame_open; GpuDevice: commands, device, done, frame_pending; Grass: grass_extra_count, grass_patch_count
Calls into: GpuDevice. Called by: Camo, DeviceLossProbe, FrameRecorder, Grass, MeshPipelines, Msaa, QuadBatch, ScreenWarp.

### MaterialKinds (18 functions, 113 lines, 0 public)
Functions: skin_draw@5211(4), skin_woven@5218(5), metal_draw@5226(5), detail_draw@5234(5), vehicle_draw@5242(4), overlay_draw@5249(5), lens_draw@5258(6), water_draw@5268(6), detail_add_draw@5277(5), grid_draw@5285(5), metal_scratched@5292(4), fabric_draw@5302(18), lookup_draw@5324(8), world_lookup_draw@5337(8), world_normal_draw@5349(10), world_bump_draw@5362(4), world_bump_detail_draw@5369(5), env_scaled_draw@5377(6)
State: none
Reads: MeshPipelines: fabric_sets; TextureStore: texture_count, textures
Calls into: none. Called by: DrawLights, MeshDrawList, SunShadows.

### MeshPipelines (17 functions, 853 lines, 3 public)
Functions: reversed_depth_shaders@917(4), scene_depth_compare@924(4), scene_depth_far@930(4), toward_eye_bias@937(4), make_mesh_vertex@971(5), make_mesh_fragment@980(12), target_pass_dependencies@2557(22), make_half_pass@2583(42), make_pipeline@3234(120), make_mesh_pipeline_parts@4215(365), make_mesh_pipeline@4581(4), make_overlay_pass@10305(42), make_fullscreen_pipeline@10350(98), *ngl_vk_debug_loose_positions@12146(4), apply_reversed_depth@12186(115), *ngl_vk_set_reversed_depth@12303(4), *ngl_vk_reversed_depth@12308(4)
State: mesh_layout, fabric_sets, mesh_pipeline, mesh_cull_pipeline, mesh_blend_pipeline, mesh_add_pipeline, mesh_subtract_pipeline, mesh_premultiplied_pipeline, mesh_multiply_pipeline, mesh_decal_pipeline, mesh_decal_alpha_pipeline, mesh_decal_depth_pipeline, mesh_mark_pipeline, mesh_product_pipeline, mesh_blend_depth_pipeline, mesh_depth_only_pipeline, mesh_alpha_behind_pipeline, mesh_add_behind_pipeline, mesh_subtract_behind_pipeline, mesh_opaque_depth_pipeline; kept: reversed_depth_wanted, reversed_depth_built, reversed_depth_one, reversed_depth_entry, reversed_depth_special, loose_positions_built, loose_positions_wanted
Reads: DrawLights: draw_capacity; GpuDevice: anisotropy_feature, device, gpu; MeshDrawList: draws; MeshStore: geometry_in_host_memory, mesh_corner_data, mesh_corner_memory, mesh_corners, mesh_index_data, mesh_index_memory, mesh_indices; Msaa: msaa_mesh_fragment, msaa_samples; QuadBatch: pipeline, pipeline_layout, set; RenderTarget: overlay_pass, render_pass; Samplers: aniso_sampler, anisotropy, anisotropy_asked, sampler; ScreenWarp: mesh_heat_pipeline; SunShadows: mesh_shadow_pipeline, shadow_pass, shadow_set_layout; TextureStore: descriptor_pool, set_layout; ZProbe: zprobe_built
Calls into: GpuDevice, MeshStore, Msaa, PipelineCacheFile. Called by: Bloom, Camo, DepthOfField, EffectLayer, Glow, Grass, Msaa, OutputPass, PostEffects, RenderTarget, WindowSharpening.

### DrawLights (16 functions, 512 lines, 2 public)
Functions: checked_test@5386(9), resolve_tests@5400(19), lod_dither_marks@5422(8), draw_marks@5433(5), put_tests@5463(11), point_draw_lights@5477(23), grow_draw_slots@5506(35), mesh_tint_word@5544(15), put_tint@5562(23), put_wind@5588(26), place_draw_lights@5619(294), caps_tenth@5921(6), *ngl_vk_draw_light_stats@5934(11), *ngl_vk_set_draw_light_limit@5947(8), slots_note@5956(12), caps_note_meshes@5969(7)
State: draw_lights, draw_light_memory, draw_light_data, draw_slot_capacity, slot_lights_written, draw_capacity; kept: draw_light_limit, c12_lights_placed, caps_light_frames, caps_mesh_frames, slots_peak_said, slots_refused_draws, slots_peak
Reads: EffectLayer: effect_shadow_set; GpuDevice: device; MeshDrawList: add_color_on; SunShadows: shadow_sets; TextureStore: texture_count
Calls into: GpuDevice, MaterialKinds, MeshDrawList, SunShadows. Called by: MeshDrawList.

### MeshDrawList (20 functions, 808 lines, 9 public)
Functions: *ngl_vk_set_meshes@5977(77), inverted@6056(33), *ngl_vk_set_decal_depth_bias@6091(5), write_far_fade_quarters@6113(9), *ngl_vk_set_add_color_on@6357(4), *ngl_vk_set_far_fade@6362(19), *ngl_vk_set_far_fade_models@6384(12), *ngl_vk_set_far_fade_models_quarters@6400(17), *ngl_vk_tail_ready@6431(8), *ngl_vk_tail_count@6440(4), *ngl_vk_set_world_depth_floor@6446(4), packed_toward@6500(21), packed_color@6523(11), push_mesh_draw@6543(124), draw_scissor@6776(4), mesh_viewport@6829(5), tail_water_kind@7339(6), tail_water_pipeline@7346(8), tail_pipelines_now@7356(5), draw_meshes@7362(432)
State: tail_drawn, tail_now, tail_count, decal_depth_constant, decal_depth_slope, draws, draw_count, far_fade_far, far_fade_per_unit, far_fade_models, far_fade_quarters, far_fade_middle, world_floor; kept: add_color_on
Reads: DrawLights: c12_lights_placed, caps_light_frames, draw_capacity, draw_light_data, draw_light_limit, draw_slot_capacity, slot_lights_written; EffectLayer: effect_height, effect_live, effect_shadow_set, effect_width; GpuDevice: commands; MeshPipelines: fabric_sets, mesh_add_behind_pipeline, mesh_add_pipeline, mesh_alpha_behind_pipeline, mesh_blend_depth_pipeline, mesh_blend_pipeline, mesh_cull_pipeline, mesh_decal_alpha_pipeline, mesh_decal_depth_pipeline, mesh_decal_pipeline, mesh_depth_only_pipeline, mesh_layout, mesh_mark_pipeline, mesh_multiply_pipeline, mesh_opaque_depth_pipeline, mesh_pipeline, mesh_premultiplied_pipeline, mesh_product_pipeline, mesh_subtract_behind_pipeline, mesh_subtract_pipeline; MeshStore: frame_corners_used, mesh_corners, mesh_count, mesh_indices, meshes; Msaa: layer_msaa_pipeline, msaa_layer_count, msaa_layers, msaa_layers_drawn, msaa_layers_now, msaa_opaque_pass, msaa_samples, msaa_swapped, water_msaa_pipeline; QuadBatch: set; RenderTarget: height, mesh_view, width; ScreenWarp: heat_live, mesh_heat_pipeline; SunShadows: shadow_layers, shadow_on, shadow_set, shadow_sets, shadow_uniform_data, shadow_uniform_stride, soft_live; TextureStore: empty_cube_set, texture_count, textures
Calls into: Camo, DeviceLossProbe, DrawLights, GpuDevice, Grass, MaterialKinds, Msaa, Samplers, SunShadows. Called by: DrawLights, Msaa, SunShadows.

### SunShadows (15 functions, 581 lines, 4 public)
Functions: soft_depth_point@3482(6), make_layered_depth@3494(66), write_shadow_set@3566(34), make_shadow@3601(139), shadow_alpha_of@5443(17), set_sun_map@6125(33), grow_sun_shadows@6170(148), *ngl_vk_set_sun_shadows@6319(17), *ngl_vk_set_sun_shadow@6338(7), *ngl_vk_set_sun_shadow_fade@6348(4), sun_map_of@6454(4), sun_shadowed_now@6460(4), *ngl_vk_debug_shadow_addressing@6688(4), draw_shadow@6693(73), copy_soft_depth@10231(25)
State: shadow_image, shadow_memory, shadow_view, shadow_views, shadow_pass, shadow_framebuffers, shadow_sampler, shadow_set_layout, shadow_pool, shadow_set, shadow_sets, shadow_uniform, shadow_uniform_memory, shadow_uniform_data, shadow_uniform_stride, shadow_layers, shadow_grow_failed, mesh_shadow_pipeline, shadow_cleared, shadow_on, shadow_light, soft_depth, soft_depth_memory, soft_depth_view, soft_sampler, soft_ready, soft_live, shadow_fade_share; kept: shadow_addressing_on
Reads: DrawLights: draw_light_data, draw_light_memory, draw_lights, draw_slot_capacity, slot_lights_written; EffectLayer: effect_shadow_set; FrameRecorder: low_frame_open, recording; GpuDevice: commands, device, gpu; MeshDrawList: draw_count, draws, far_fade_far, far_fade_models, far_fade_per_unit; MeshPipelines: mesh_layout; MeshStore: mesh_corners, mesh_count, mesh_indices, meshes; OutputPass: output_done, output_pending; QuadBatch: set; RenderTarget: depth, height, width; TextureStore: texture_count, textures
Calls into: DepthProbe, GpuDevice, MaterialKinds, MeshDrawList, Samplers, ZProbe. Called by: DrawLights, MeshDrawList, SizedParts.

### Grass (14 functions, 419 lines, 6 public)
Functions: make_grass_views@4598(39), make_grass_pipeline_parts@4640(137), make_grass_pipeline@4778(4), *ngl_vk_grass_mesh@4783(17), *ngl_vk_set_grass@4801(19), grass_arrays_free@4828(14), *ngl_vk_set_grass_capacity@4843(32), *ngl_vk_add_grass@4878(32), *ngl_vk_set_grass_scissor@4911(7), scissor_within@4920(23), draw_grass_view@4947(52), draw_grass@5005(24), draw_grass_floored@6838(15), *ngl_vk_debug_grass_plain_multiply@12152(4)
State: grass_set_layout, grass_pool, grass_set, grass_layout, grass_pipeline, grass_constants, grass_vertices, grass_indices, grass_constant_memory, grass_vertex_memory, grass_index_memory, grass_constant_data, grass_index_count, grass_blade, grass_patches, grass_capacity, grass_views, grass_patch_count, grass_scissor_x, grass_scissor_y, grass_scissor_width, grass_scissor_height, grass_extra_constants, grass_extra_constant_memory, grass_extra_constant_data, grass_extra_stride, grass_extra_sets, grass_extra, grass_extra_count; kept: grass_plain_built, grass_plain_one, grass_plain_entry, grass_plain_special, grass_plain_wanted
Reads: DeviceLossProbe: f1; GpuDevice: commands, device, gpu; MeshDrawList: world_floor; MeshPipelines: loose_positions_built; QuadBatch: set; RenderTarget: height, mesh_view, render_pass, width; TextureStore: set_layout, texture_count, textures
Calls into: DeviceLossProbe, GpuDevice, MeshPipelines, MeshStore, PipelineCacheFile. Called by: MeshDrawList, Msaa.

### Camo (5 functions, 166 lines, 2 public)
Functions: draw_camo@6788(38), make_camo_pipelines@8928(116), make_camo@9045(4), *ngl_vk_camo_count@9050(4), *ngl_vk_debug_camo_bias@12157(4)
State: camo_pipeline, camo_msaa_pipeline, camo_count; kept: camo_bias_on
Reads: GpuDevice: commands, device; MeshPipelines: loose_positions_built, mesh_layout; MeshStore: mesh_count, meshes; Msaa: msaa_opaque_pass, msaa_samples, msaa_swapped; RenderTarget: render_pass; TextureStore: texture_count, textures; ZProbe: zprobe_built
Calls into: GpuDevice, MeshPipelines, MeshStore, Msaa, PipelineCacheFile. Called by: MeshDrawList.

### EffectLayer (15 functions, 241 lines, 4 public)
Functions: *ngl_vk_set_effect_count@3907(5), *ngl_vk_effect_count@3913(10), effect_count_free@8841(8), make_effect_count@8851(17), effect_count_read@8870(18), effect_count_reset@8890(8), effect_count_begin@8900(7), effect_count_end@8908(9), make_effect_pass@10671(41), make_effect_images@10715(13), make_effect_framebuffer@10730(16), effect_point@10749(6), make_effect_layer@10760(75), *ngl_vk_set_quads_under_effects@11450(4), *ngl_vk_set_effect_depth_share@12314(4)
State: effect_queries, effect_query_flags, effect_query_next, effect_query_frame, effect_query_last, effect_screen_frame, effect_screen_last, effect_count, effect_ready, effect_live, effect_width, effect_height, effect_color, effect_depth, effect_color_memory, effect_depth_memory, effect_color_view, effect_depth_view, effect_fill_pass, effect_pass, effect_framebuffer, effect_pool, effect_color_set, effect_shadow_set, effect_fill_pipeline, effect_back_pipeline; kept: effect_precise_on_borrowed_device, effect_depth_share, effect_count_wanted
Reads: DepthOfField: dof_mix_layout; DrawLights: draw_lights; GpuDevice: commands, device; QuadBatch: under_count; RenderTarget: blend_pass, height, overlay_pass, render_pass, width; SunShadows: shadow_sampler, shadow_set_layout, shadow_uniform, shadow_view, soft_depth, soft_sampler; TextureStore: set_layout
Calls into: GpuDevice, MeshPipelines, ZProbe. Called by: SizedParts.

## Post effects

### DepthOfField (9 functions, 225 lines, 3 public)
Functions: make_dof_blur_pass@10260(41), make_dof_images@10452(19), make_dof_framebuffers@10473(15), dof_point@10490(5), make_dof@10498(41), *ngl_vk_set_blanket_rects@10540(20), *ngl_vk_set_depth_of_field@10561(12), *ngl_vk_set_depth_of_field_bands@10575(8), record_dof@11824(64)
State: dof_half, dof_quarter, dof_temp, dof_half_memory, dof_quarter_memory, dof_temp_memory, dof_half_view, dof_quarter_view, dof_temp_view, dof_width, dof_height, dof_blur_pass, dof_quarter_framebuffer, dof_temp_framebuffer, dof_quarter_set, dof_temp_set, dof_blur_layout, dof_mix_layout, dof_blur_pipeline, dof_mix_pipeline, dof_on, dof_focus, blanket_rect_count, blanket_rects, blanket_amounts, blanket_dims
Reads: GpuDevice: commands, device; RenderTarget: height, render_pass, target, width; Samplers: sampler; SunShadows: shadow_set_layout; Swapchain: shown_scale; TextureStore: descriptor_pool, set_layout
Calls into: GpuDevice, MeshPipelines. Called by: SizedParts.

### PostEffects (22 functions, 419 lines, 10 public)
Functions: make_post_images@10589(32), post_point@10623(6), make_tint@10631(35), reset_tint@11297(6), post_numbers@11306(11), *ngl_vk_set_post_view@11318(22), post_view_scissor@11343(17), post_view_numbers@11363(17), *ngl_vk_set_brightness@11389(8), *ngl_vk_set_motion_blur@11398(8), *ngl_vk_set_color_lookup@11407(8), *ngl_vk_set_film@11418(19), *ngl_vk_keep_last_frame@11440(7), *ngl_vk_set_afterimage@11456(17), *ngl_vk_set_afterimage_small@11475(4), *ngl_vk_set_tint@11480(13), *ngl_vk_set_film_tweak@11497(16), record_history_copy@11516(26), record_post_copy@11545(27), record_film_copy@11576(25), record_after_copy@11605(70), record_this_frame_copy@11679(25)
State: post_copy, post_copy_memory, post_copy_view, post_copy_set, tint_layout, tint_pipeline, post_history, post_history_memory, post_history_view, post_history_set, history_layout_ok, motion_on, history_frame, tint_on, lookup_table, after_image, after_memory, after_view, after_set, after_on, after_share, after_inset, after_frame, after_small_image, after_small_memory, after_small_view, after_small_set, after_small_width, after_small_height, after_small_on, keep_frame, post_view_plus1, post_view_mask, post_view_rect, post_view_tint, post_view_after, tint
Reads: FrameRecorder: frames_done; GpuDevice: commands, device; RenderTarget: height, overlay_pass, render_pass, target, width; Samplers: sampler; SunShadows: shadow_set_layout; Swapchain: shown_scale; TextureStore: descriptor_pool, set_layout
Calls into: GpuDevice, MeshPipelines. Called by: Glow, ScreenWarp, SizedParts.

### Glow (7 functions, 257 lines, 2 public)
Functions: make_glow@10840(77), *ngl_vk_set_glow@10918(11), *ngl_vk_set_glow_views@10932(24), record_glow_part@11250(38), record_glow@11289(6), draw_glow_views@11710(55), draw_glow@11771(46)
State: glow_ready, glow_on, glow_tap, glow_gain, glow_strength, glow_lean, glow_toward, glow_passes, glow_view_count, glow_view_rect, glow_view_lean, glow_view_toward, glow_layout, glow_image, glow_memory, glow_view, glow_framebuffer, glow_pool, glow_set, glow_sampler, glow_first_pipeline, glow_blur_pipeline, glow_add_pipeline
Reads: Bloom: bloom_bleed_pipeline, bloom_on, bloom_sky_bleed; DepthOfField: dof_blur_pass; GpuDevice: commands, device; PostEffects: post_copy_set, tint_pipeline; RenderTarget: height, overlay_pass, render_pass, width; SunShadows: shadow_set, shadow_set_layout, soft_depth; TextureStore: set_layout
Calls into: Bloom, GpuDevice, MeshPipelines, PostEffects. Called by: none.

### Bloom (3 functions, 84 lines, 1 public)
Functions: make_bloom@10959(24), *ngl_vk_set_bloom@10984(21), record_bloom@11208(39)
State: bloom_ready, bloom_on, bloom_tried, bloom_setup, bloom_taps, bloom_blurs, bloom_layout, bloom_first_pipeline, bloom_blur_pipeline, bloom_sky_bleed, bloom_bleed_pipeline
Reads: DepthOfField: dof_blur_pass; Glow: glow_framebuffer, glow_layout, glow_on, glow_ready, glow_set, glow_strength; GpuDevice: commands, device; PostEffects: post_copy_set; RenderTarget: render_pass; SunShadows: shadow_set, shadow_set_layout; TextureStore: set_layout
Calls into: MeshPipelines. Called by: Glow.

### ScreenWarp (6 functions, 175 lines, 1 public)
Functions: make_warp_pipeline@11011(84), make_heat_sized@11098(20), heat_point@11120(4), make_heat@11128(34), *ngl_vk_set_screen_warp@11163(9), draw_warp@11177(24)
State: heat_ready, heat_live, heat_layout_ok, warp_count, warp_corners, heat_mask, heat_mask_memory, heat_mask_view, heat_framebuffer, heat_pool, heat_mask_set, heat_layout, heat_pipeline, mesh_heat_pipeline, warp_buffer, warp_memory, warp_data
Reads: EffectLayer: effect_depth_view, effect_height, effect_pass, effect_ready, effect_width; GpuDevice: commands, device; PostEffects: post_copy_set; RenderTarget: height, overlay_pass, render_pass, width; Samplers: sampler; TextureStore: set_layout
Calls into: GpuDevice, MeshStore, PipelineCacheFile, PostEffects. Called by: SizedParts.

## Debug probes

### DepthProbe (6 functions, 142 lines, 2 public)
Functions: probe_free@10073(14), probe_publish@10090(23), probe_record@10118(68), probe_submitted@10188(8), *ngl_vk_probe_depth@10197(13), *ngl_vk_probe_results@10211(16)
State: probe_points, probe_count, probe_frame, probe_buffer, probe_memory, probe_mapped, probe_next_slot, probe_slot_frame, probe_slot_count, probe_slot_state, probe_slot_on_target, probe_depths, probe_depth_count, probe_depth_frame
Reads: FrameRecorder: frames_done; GpuDevice: commands, device, done, frame_pending; RenderTarget: depth, height, width
Calls into: GpuDevice. Called by: GpuDevice, SunShadows, Swapchain.

### ZProbe (10 functions, 132 lines, 2 public)
Functions: zprobe_device_can@965(4), zprobe_point@12017(15), zprobe_make@12035(20), zprobe_free@12056(10), zprobe_begin_frame@12068(12), zprobe_end_frame@12082(11), zprobe_publish@12095(25), *ngl_vk_debug_zprobe@12121(9), *ngl_vk_zprobe_results@12131(13), zprobe_to_build@12164(13)
State: none; kept: zprobe_built, zprobe_pixel, zprobe_borrowed_stores, zprobe_asked_before_init, zprobe, zprobe_wanted
Reads: EffectLayer: effect_shadow_set; FrameRecorder: frames_done; GpuDevice: borrowed, commands, device, enabled_features; SunShadows: shadow_sets
Calls into: GpuDevice. Called by: EffectLayer, GpuDevice, SunShadows, Swapchain.

## Frame

### FrameRecorder (8 functions, 1060 lines, 5 public)
Functions: make_drawing@9055(50), *ngl_vk_set_overlay@11895(5), draw_recorded@12319(634), draw@12957(11), *ngl_vk_backend@12973(23), *ngl_vk_begin_frame@13005(30), *ngl_vk_end_frame@13036(12), *ngl_vk_shutdown@14149(295)
State: frames_done, low_frame_open, recording; kept: overlay_fn, overlay_user
Reads: GpuDevice: commands, device, done, enabled_features, gpu, instance, queue, queue_family; MeshStore: geometry_on_gpu; RenderTarget: depth, depth_view, height, target, target_view, width; Swapchain: low_showing, low_window_image
Calls into: GpuDevice, MeshStore, Samplers, Swapchain, TexturePool, TextureStore. Called by: QuadBatch.

