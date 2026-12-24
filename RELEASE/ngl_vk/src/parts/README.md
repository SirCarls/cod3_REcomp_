# The renderer's code, in parts

`../ngl_vk.cpp` includes these files in this order. Together they are still one translation unit: the code is
exactly what the single 14,443-line file held, cut between top-level declarations, with nothing reordered or
rewritten. A part is not a module yet: it cannot be compiled alone and it still uses the shared `vk` state block
(part 03). To find something, look in the table, then open only that part.

The renderer is being turned into C++ classes (plan: `../../docs/MODULE-MAP.md`). Each step moves the code of a
few parts into classes, so the parts shrink and then go away. A class has its own two files in a folder beside
this one (`../device/startup_log.h` and `.cpp`), each of which compiles by itself; the one `Renderer` object in
`../renderer.h` owns them, and the parts reach a class through it (`renderer.startup_log.step("...")`). A part
whose code has moved keeps a few lines that say where it went. When you change a part, keep the order of the
includes in `../ngl_vk.cpp`: later parts use what earlier ones declare.

| File | Lines | What is in it |
|---|---|---|
| `01_shader_code.inc` | 120 | the SPIR-V of every shader |
| `02_limits_and_formats.inc` | 173 | the sizes, formats and bit layouts used throughout, and the CHECK macro |
| `03_renderer_state.inc` | 563 | all of the renderer's state: the big `vk` block and the settings kept across a restart |
| `04_depth_direction.inc` | 54 | which way depth runs (normal or reversed) and what follows from it |
| `05_gpu_resources.inc` | 323 | making buffers, images and shaders, choosing the GPU, the command buffer |
| `06_startup_log.inc` | 11 | moved: the timed log of the renderer's start is the class `StartupLog`, `../device/startup_log.h` (the frame clock `now_ns` is still here) |
| `07_pipeline_cache_file.inc` | 2 | moved: the pipeline cache kept in a file between runs is the class `PipelineCacheFile`, `../device/pipeline_cache_file.h` |
| `08_device_loss_probe.inc` | 467 | the F1 debug probe that reports why a device was lost |
| `09_frame_submit.inc` | 146 | submitting a frame, waiting for the GPU, making the device |
| `10_window_swapchain.inc` | 279 | the window: its surface, swapchain and present mode |
| `11_target_passes.inc` | 102 | the render passes of the picture's two halves |
| `12_msaa_target.inc` | 486 | multisampling: its images, passes and depth resolve |
| `13_render_target.inc` | 100 | the picture being drawn into and its depth |
| `14_pipeline_builders.inc` | 240 | building a pipeline, and the 2D quad pipelines |
| `15_sun_shadow_build.inc` | 267 | the sun's shadow maps: images, pass and sets |
| `16_geometry_staging.inc` | 116 | vertex and index memory on the GPU and the copies into it |
| `17_startup_settings.inc` | 78 | settings a game chooses before or between frames (anisotropy, MSAA, scale) |
| `18_msaa_pipeline_twins.inc` | 278 | the multisampled twins of the mesh, water and layer pipelines |
| `19_mesh_pipelines.inc` | 373 | the mesh pipelines |
| `20_grass.inc` | 444 | grass: pipelines, patches and drawing |
| `21_mesh_store.inc` | 179 | mesh numbers and their room in the vertex and index memory |
| `22_material_kinds.inc` | 175 | questions about one draw: is it skin, metal, water, glass and so on |
| `23_draw_lights.inc` | 572 | each draw's lights, tint, wind and alpha tests written for the shader |
| `24_mesh_list.inc` | 141 | taking the frame's list of mesh draws from the game |
| `25_sun_shadow_maps.inc` | 368 | the sun's shadow maps per view, the far fade and related settings |
| `26_mesh_draw_push.inc` | 389 | what one mesh draw pushes to the shader; the shadow, camo and grass draws |
| `27_samplers.inc` | 478 | samplers by filter, address mode and anisotropy |
| `28_mesh_draw_pass.inc` | 463 | drawing the frame's meshes |
| `29_pictures_and_texture_pool.inc` | 284 | the whole-screen picture, and reuse of freed texture numbers |
| `30_textures.inc` | 705 | textures: making, uploading, rewriting, cube maps, forgetting |
| `31_effect_count_and_camo.inc` | 271 | the empty cube map, the effect pixel count and the camo pipelines |
| `32_startup.inc` | 303 | starting the renderer on its own device or a borrowed one |
| `33_window_copy.inc` | 705 | image layout changes, and copying the picture to the window |
| `34_depth_probe.inc` | 165 | reading depth back at chosen points |
| `35_depth_of_field.inc` | 356 | depth of field and the menus' blur |
| `36_tint_and_effect_layer.inc` | 252 | the tint pass's images and the effect layer |
| `37_glow_bloom_warp.inc` | 460 | sky glow, bloom and the heat warp |
| `38_post_settings.inc` | 218 | settings of the post effects (tint, film, motion blur, afterimage) |
| `39_post_copies.inc` | 375 | the copies the post effects need, and recording glow and depth of field |
| `40_submit_and_show.inc` | 107 | ending a frame: submit it and show it in the window |
| `41_zprobe_and_depth_direction.inc` | 323 | the one-pixel debug probe and switching the depth direction |
| `42_frame_recording.inc` | 650 | recording one whole frame |
| `43_frame_calls.inc` | 110 | the frame calls a game makes (begin, end, draw quads) and the backend |
| `44_output_pass.inc` | 251 | the final picture drawn into an image owned by someone else |
| `45_window_ramp_and_sharpening.inc` | 381 | the window's colour table and its sharpening passes |
| `46_target_resize.inc` | 438 | changing the picture's size while running |
| `47_shutdown.inc` | 296 | shutting the renderer down |
