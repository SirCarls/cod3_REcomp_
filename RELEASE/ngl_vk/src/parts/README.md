# The renderer's code, in parts

`../ngl_vk.cpp` includes these files in this order. Together they are still one translation unit: the code is
what the single 14,443-line file held, cut between top-level declarations. A part is not a module yet: it cannot
be compiled alone and it still uses the shared `vk` state block (part 03). To find something, look in the table,
then open only that part.

The renderer is being turned into C++ classes (plan: `../../docs/MODULE-MAP.md`). Each step moves the code of a
few parts into classes, so the parts shrink and then go away. A class has its own two files in a folder beside
this one (`../device/startup_log.h` and `.cpp`), each of which compiles by itself; the one `Renderer` object in
`../renderer.h` owns them, and the parts reach a class through it (`renderer.startup_log.step("...")`). A part
whose code has moved keeps a few lines that say where it went. When you change a part, keep the order of the
includes in `../ngl_vk.cpp`: later parts use what earlier ones declare.

| File | What is in it |
|---|---|
| `01_shader_code.inc` | the SPIR-V of every shader; the ones that classes use have their names in `../shader_code.h` |
| `02_limits_and_formats.inc` | the sizes and bit layouts used throughout (the pictures' formats are in `../picture_formats.h`, the CHECK macro in `../vulkan_check.h`) |
| `03_renderer_state.inc` | all of the renderer's state: the big `vk` block and the settings kept across a restart |
| `04_depth_direction.inc` | the switches that proofs of the depth work used; which way depth runs moved: the class `DepthDirection`, `../scene/depth_direction.h` |
| `05_gpu_resources.inc` | which build of the mesh shaders a pipeline is made with; the rest moved: making buffers and images and choosing the GPU are the class `GpuDevice`, `../device/gpu_device.h` |
| `06_startup_log.inc` | moved: the timed log of the renderer's start is the class `StartupLog`, `../device/startup_log.h`; the clock is `../device/monotonic_clock.h` |
| `07_pipeline_cache_file.inc` | moved: the pipeline cache kept in a file between runs is the class `PipelineCacheFile`, `../device/pipeline_cache_file.h` |
| `08_device_loss_probe.inc` | the call that switches the F1 debug probe on; the probe itself moved: the classes `DeviceLossProbe` and `GrassTwin`, `../probes/device_loss_probe.h` and `../probes/grass_twin.h` |
| `09_frame_submit.inc` | how long the CPU waited for the GPU, for the game's frame log; the rest moved: submitting a frame is the class `FrameCommands`, `../device/frame_commands.h`, waiting for the last one and what is read then `LastFrame`, `../device/last_frame.h`, making the device `GpuDevice` |
| `10_window_swapchain.inc` | the calls a game makes about its window; the window itself moved: the class `Swapchain`, `../window/swapchain.h` |
| `11_target_passes.inc` | the render passes of the picture's two halves |
| `12_msaa_target.inc` | multisampling: its images, passes and depth resolve |
| `13_render_target.inc` | the picture being drawn into and its depth |
| `14_pipeline_builders.inc` | what a draw without a texture reads; building pipelines moved: the 2D quads' are the class `QuadBatch`'s, `../quads/quad_batch.h`, those of passes over the whole picture the class `FullscreenPipelines`', `../post/fullscreen_pipelines.h` |
| `15_sun_shadow_build.inc` | the sun's shadow maps: images, pass and sets |
| `16_geometry_staging.inc` | how the meshes are drawn, in words; their memory on the GPU and the copies into it moved: the class `GeometryBuffers`, `../meshes/geometry_buffers.h` |
| `17_startup_settings.inc` | settings a game chooses before or between frames (anisotropy, MSAA, scale) |
| `18_msaa_pipeline_twins.inc` | the multisampled twins of the mesh, water and layer pipelines |
| `19_mesh_pipelines.inc` | the mesh pipelines |
| `20_grass.inc` | grass: pipelines, patches and drawing |
| `21_mesh_store.inc` | what a game calls to make meshes and give them back; the meshes themselves moved: the class `MeshStore`, `../meshes/mesh_store.h`, and those beside it |
| `22_material_kinds.inc` | moved: what a draw is made of (skin, metal, water, glass and so on) is told by the class `MaterialKinds`, `../scene/material_kinds.h` |
| `23_draw_lights.inc` | each draw's lights, tint, wind and alpha tests written for the shader |
| `24_mesh_list.inc` | taking the frame's list of mesh draws from the game |
| `25_sun_shadow_maps.inc` | the sun's shadow maps per view, the far fade and related settings |
| `26_mesh_draw_push.inc` | what one mesh draw pushes to the shader; the shadow and grass draws |
| `26b_lamp_shadow_draws.inc` | drawing the lamps' shadow maps; the lamps themselves are the class `LampLights`, `../scene/lamp_lights.h` |
| `27_samplers.inc` | the two calls for the anisotropy of draws that tell their own sampling; the samplers moved: the classes `Samplers`, `DrawFilters`, `DrawAddressing`, `DrawSampling` and `Anisotropy`, `../textures/` |
| `28_mesh_draw_pass.inc` | drawing the frame's meshes |
| `29_pictures_and_texture_pool.inc` | moved: the whole-screen picture is the class `GamePicture`, `../quads/game_picture.h`, the reuse of texture numbers the class `TextureNumbers`, `../textures/texture_numbers.h` |
| `30_textures.inc` | what a game calls to make, rewrite and give back textures, and forgetting them with the meshes; the textures themselves moved: the class `TextureStore`, `../textures/texture_store.h`, and those beside it |
| `31_effect_count_and_camo.inc` | the empty cube map, the effect pixel count and the camos' pipelines |
| `32_startup.inc` | starting the renderer on its own device or a borrowed one |
| `33_window_copy.inc` | the calls for the window's fit, scaling, overlay and read-back; the work moved: the classes `WindowCopy`, `WindowFit`, `WindowOverlay` and `WindowReadback`, `../window/` |
| `34_depth_probe.inc` | the two calls that read depth back at chosen points; the rest moved: the class `DepthProbe`, `../probes/depth_probe.h` |
| `35_depth_of_field.inc` | depth of field and the menus' blur |
| `36_tint_and_effect_layer.inc` | the tint pass's images and the effect layer |
| `37_glow_bloom_warp.inc` | sky glow, bloom and the heat warp |
| `38_post_settings.inc` | settings of the post effects (tint, film, motion blur, afterimage) |
| `39_post_copies.inc` | the copies the post effects need, and recording glow and depth of field |
| `40_submit_and_show.inc` | ending a frame: submit it and show it in the window |
| `41_zprobe_and_depth_direction.inc` | switching the depth direction, and the debug calls; the one-pixel probe itself moved: the class `PixelProbe`, `../probes/pixel_probe.h` |
| `42_frame_recording.inc` | recording one whole frame |
| `43_frame_calls.inc` | the frame calls a game makes (begin, end, draw quads) and the backend |
| `44_output_pass.inc` | the call that draws the final picture into an image owned by someone else; the work moved: the class `PictureOutput`, `../window/picture_output.h` |
| `45_window_ramp_and_sharpening.inc` | moved: the window's color table and its sharpening are the classes `WindowColorTable`, `ColorTablePass` and `WindowSharpening`, `../window/` |
| `46_target_resize.inc` | changing the picture's size while running |
| `47_shutdown.inc` | shutting the renderer down |
