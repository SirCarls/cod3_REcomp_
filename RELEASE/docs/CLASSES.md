# The classes of the project

Start here if you are about to change code, also when you know nothing about the project yet. This page lists the classes
of the games and the shared code: what each one is for, its base class, which of our other classes it uses, its file and
who uses it. The setup tool's and the project tools' classes have a page of their own, `CLASSES-TOOLS.md`, which isn't
part of a release. How far each
game is from being native is in [NATIVE_STATUS.md](NATIVE_STATUS.md).

## How our classes are written

1. One class has one job, in a small file that a person can read on its own.
2. Names say what a thing is, in plain words: `SceneCameras`, `HoldTimer`. No `v2`, `tmp`, `Impl` or `Manager2`.
3. The first sentence of the comment above a class says its job. This page shows that sentence.
4. Code that more than one game needs goes into a shared class (`ngl_vk`, `xplat`, `inputkit`, `glyphkit`,
   `x360_native`, `f2`, `menukit`), never copied per game.
5. No loose global variables: a value belongs to the object that uses it.
6. Time comes from the game's one clock class. Nothing counts frames, so everything works at any frame rate.
7. Console memory is read in one place per kind of record; the rest of the code sees normal PC values. No fixed addresses
   in new logic.
8. Math that the console did must give the console's bits: ask the oracles, real consoles, first
   (`ORACLES.md`, not part of a release).
9. Fix the cause, not the symptom. No special case for one level, map or resolution.
10. Code from other projects is only read for ideas, never copied. Credit it in [SOURCES.md](SOURCES.md).

## What is still old style

- **The shared renderer** (`ngl_vk`) is C, in about 50 parts. It becomes 37 classes in 15 steps; the plan and every function's
  future class are in [MODULE-MAP.md](../ngl_vk/docs/MODULE-MAP.md).
- **Big Red One and Finest Hour** (`bro/src`, `fh/src`) are almost all C. They follow after the renderer.
- **Call of Duty 3's drawing** (`game/ngl_side`) is 41 parts, still built as one piece, with few classes so far:
  [game/ngl_side/README.md](../COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/README.md) says what is where.
- **World at War, Call of Duty 4, Call of Duty 2, Black Ops and Classic** are mostly free functions in long files.
- Many classes have no comment yet. The tables mark them **no comment yet**; adding that one sentence is a good first job.

## Who is changing what right now

As of 2026-12-22, 16:30 PST. This part gets old quickly, so also read the newest lines of `dev/agents/BOARD.md` before you
edit, and write a CLAIM line there with the files you take. Leave these alone unless you agreed it with that work:

| Files | Work going on |
|---|---|
| `ngl_vk/src/device/`, `src/meshes/`, new `scene/{savings,whole_draws,draw_plan}.*`, `scene/growing_list.h`, parts `01`, `02`, `03`, `05`, `09`, `12`, `15`, `18`, `19`, `23`, `24`, `26`, `26b`, `28`, `36`, `40` to `42`, `47`, `mesh.frag`, `CMakeLists.txt`, `renderer.h`, `ngl_vk.cpp`, `ngl_vk_functions.h`, `readback_and_tuning.h`, `game/ngl_side` parts `02`, `26` and `30` | Being changed since 12-23 11:25 PST, more parts since 15:00: split-screen speed, less work for the graphics card behind four switches (small edits, laid over the newest files right before landing); later two frames in flight |
| `ngl_vk/`, light flare and cube picture code | Being changed since 12-23: exact console math in games |
| `recomp/src/game/ngl_side/hd_pictures/`, parts `01`, `11` and `23`, `recomp/src/game/texture_loading/` | HD textures without freezes: map changes, the settings file, the game's own textures |
| `recomp/src/game/split_screen/`, `recomp/src/game/mp/`, `fx_timing.cpp`, `render_job.*` | Split screen: light of shots in every view, then soldiers' shadows, lamp glow and aiming blur; speed (muzzle flash and tracers are in since 16:09) |
| Everything in `recomp/src/game/` that reads the game's memory | Native memory: one step of 277 files, not landed yet (`game/records/`, `ngl_side/records/`) |
| `COD_3_WAW_Setup-tool/patches/` | Exact console math without input checks; Black Ops' colors and light flares |
| `recomp_bo1/` | Black Ops' graphics |
| `recomp/src/game/fmod_*`, sound and clock files | Cutscene sound and the clock class |
| `recomp/src/f2/`, `recomp/src/menukit/`, `recomp/src/ui/menus/` | The official menu look, the server browser, mouse, hold and sensitivity options |
| `inputkit/`, `glyphkit/` | Console controllers, button pictures |
| `COD_3_WAW_Setup-tool/c3w/`, `setup.bat`, `data/` | Pinned downloads with several places, the player's own zips; camos and gloves from every game's discs (`c3w/converters/`); discs and map packs |
| `dev/agents/garlic-queue-app/` | garlic-queue, and the graphics checks of its Xbox 360 program |

(`recomp...` is short for `COD_3_WAW_Setup-tool/recomp...`.)

## How to renew the tables

Whoever adds, renames or removes a class, or changes its base or its job, does this in the same job (10 seconds, it only
reads the sources and writes the two pages):

```
python3 -I -B dev/tools/class_map/class_map.py --project . --write
```

Never edit the tables by hand: a wrong or missing job sentence is fixed in the comment above the class (or at
the top of a header named after it, as `gpu_device.h` is after `GpuDevice`). The script reads
text, it doesn't compile. So "uses" and "used in" are found by name and can be wrong for a very common name such as
`Note` or `Table`, and a plain struct that only holds data is left out unless it has a header of its own.

<!-- generated: start (a script writes this part, don't edit it by hand) -->
Read from the sources 2026-12-24 09:24 UTC.

| Area | Classes | Classes without a comment | C, C++ and Python files | Files without any class |
|---|---|---|---|---|
| Shared renderer (ngl_vk) | 63 | 0 | 184 | 126 |
| Shared by all games: clocks, network, platform (xplat) | 3 | 2 | 37 | 35 |
| Shared by all games: mouse and controllers (inputkit) | 7 | 4 | 20 | 14 |
| Shared by all games: button pictures (glyphkit) | 2 | 0 | 22 | 20 |
| Shared by the Xbox 360 games: console parts done natively | 40 | 10 | 35 | 11 |
| Shared by the Xbox 360 games: native renderers | 7 | 0 | 13 | 6 |
| Shared by all games: F2 window and menus | 23 | 10 | 35 | 21 |
| Call of Duty 3: drawing | 88 | 13 | 76 | 21 |
| Call of Duty 3: everything else | 354 | 53 | 604 | 367 |
| World at War | 38 | 3 | 67 | 35 |
| Call of Duty 4 | 9 | 5 | 27 | 18 |
| Call of Duty 2 | 9 | 2 | 43 | 36 |
| Black Ops | 2 | 0 | 12 | 10 |
| Call of Duty Classic | 2 | 0 | 23 | 21 |
| Big Red One | 7 | 3 | 119 | 115 |
| Finest Hour | 5 | 2 | 77 | 73 |

## Base classes and their sub-classes

| Base class | File | Sub-classes |
|---|---|---|
| `Adapter` | `COD_3_WAW_Setup-tool/recomp/src/menukit/menukit.h` | BroAdapter, Cod3Adapter, FakeAdapter, FhAdapter |
| `AssetConverter` | `COD_3_WAW_Setup-tool/recomp/src/x360_native/layout/native_assets.h` | MeshConverter |
| `GameArms` | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/game_arms.h` | FrontSceneArms |
| `GunChoices` | `COD_3_WAW_Setup-tool/recomp/src/game/camo/gun_choices.h` | ArmsChoices, CamoChoices |
| `MemorySource` | `COD_3_WAW_Setup-tool/recomp/src/guest_memory/spare_memory.h` | SpareMemory |
| `MeshMaker` | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/mesh_maker.h` | RendererMeshes |
| `NativeAsset` | `COD_3_WAW_Setup-tool/recomp/src/x360_native/layout/native_assets.h` | NativeMesh |
| `RowProvider` | `COD_3_WAW_Setup-tool/recomp/src/menukit/menukit.h` | AimRows, ControllerRows, FakeProvider, FovRows, GameRows, KbmRows, MovementRows, PortRows, SettingRows, SettingRows, SettingRows, VideoRows |
| `TextureMaker` | `COD_3_WAW_Setup-tool/recomp/src/game/camo/texture_maker.h` | RendererTextures |

## Shared renderer (ngl_vk)

Its own map, with the plan for the parts that are not classes yet: [MODULE-MAP.md](../ngl_vk/docs/MODULE-MAP.md).

| Class | Its job | Base | Uses our classes | File | Used in |
|---|---|---|---|---|---|
| `FrameCommands` | The renderer's command buffer: what a frame's work is recorded into, how it is handed to the GPU, and how the CPU knows the GPU has done it. |  | GpuDevice, GpuFrameTimer | `ngl_vk/src/device/frame_commands.h:21` | frame_commands.cpp, last_frame.h, geometry_buffers.h and 23 more |
| `GpuBuffer` | A buffer with its memory. |  |  | `ngl_vk/src/device/gpu_buffer.h:8` | gpu_device.h, gpu_device_resources.cpp, growing_buffer.h and 12 more |
| `GpuDevice` | The graphics device: Vulkan's instance, the GPU, the device with its one queue, and what is made straight from the device (buffers, images, shader modules). |  | DeviceLossProbe, GpuBuffer, GpuImage, StartupLog | `ngl_vk/src/device/gpu_device.h:24` | frame_commands.cpp, frame_commands.h, gpu_device.cpp and 43 more |
| `GpuFrameTimer` | Times the GPU's work on each part of each frame with time stamps. |  | GpuDevice | `ngl_vk/src/device/gpu_frame_timer.h:18` | frame_commands.h, gpu_frame_timer.cpp |
| `GpuImage` | An image with its memory and a view of all of it. |  |  | `ngl_vk/src/device/gpu_image.h:8` | gpu_device.h, gpu_device_resources.cpp, shown_picture.h and 10 more |
| `GrowingBuffer` | A buffer that the CPU fills anew for each frame and the GPU reads, as large as a frame has needed so far. |  | GpuBuffer, GpuDevice | `ngl_vk/src/device/growing_buffer.h:10` | growing_buffer.cpp, sea_water.h |
| `LastFrame` | The frame the GPU may still be drawing. |  | DepthProbe, FrameCommands, PixelProbe | `ngl_vk/src/device/last_frame.h:13` | last_frame.cpp, geometry_buffers.h, renderer.h and 4 more |
| `PipelineCacheFile` | The pipeline cache kept in a file between runs. |  |  | `ngl_vk/src/device/pipeline_cache_file.h:35` | pipeline_cache_file.cpp, fullscreen_pipelines.h, grass_twin.h and 5 more |
| `StartupLog` | The timed log of the renderer's start: the steps of ngl_vk_init and ngl_vk_init_on_device, on stderr. |  |  | `ngl_vk/src/device/startup_log.h:20` | gpu_device.cpp, gpu_device.h, startup_log.cpp and 2 more |
| `FrameCorners` | Corners that a game hands over for one frame only: a skinned mesh's, moved by its bones (ngl_vk_frame_corners). |  | GeometryBuffers | `ngl_vk/src/meshes/frame_corners.h:13` | gloves_system.cpp, mesh_maker.h, ngl_renderer_meshes.cpp and 10 more |
| `GeometryBuffers` | The two buffers that the corners and the triangles (indices) of every mesh are in, and how they get there. |  | FrameCommands, GpuBuffer, GpuDevice, LastFrame | `ngl_vk/src/meshes/geometry_buffers.h:23` | frame_corners.cpp, frame_corners.h, geometry_buffers.cpp and 5 more |
| `MeshNumbers` | Which mesh numbers are in use, and where each mesh is in the corners' and the indices' buffer. |  | MeshRoom | `ngl_vk/src/meshes/mesh_numbers.h:18` | mesh_numbers.cpp, mesh_store.cpp, mesh_store.h |
| `MeshRoom` | One kind of room that all meshes share (their corners' buffer, or their indices'), as a line of units from 0 up. |  |  | `ngl_vk/src/meshes/mesh_room.h:21` | mesh_numbers.cpp, mesh_numbers.h, mesh_room.cpp |
| `MeshStore` | The meshes: triangles a game hands over once and draws as often as it likes, by their numbers (ngl_vk_mesh). |  | FrameCommands, GeometryBuffers, GpuDevice, MeshNumbers | `ngl_vk/src/meshes/mesh_store.h:14` | mesh_store.cpp, renderer.h, cut_outs.h and 1 more |
| `FullscreenPipelines` | Pipelines for the passes that work on a whole picture: one triangle over the viewport (shaders/quad.vert), and a fragment shader that reads its pictures through descriptor sets. |  | DepthDirection, GpuDevice, PipelineCacheFile, ShaderCode | `ngl_vk/src/post/fullscreen_pipelines.h:13` | 35_depth_of_field.inc, 36_tint_and_effect_layer.inc, 37_glow_bloom_warp.inc and 10 more |
| `ShownPicture` | The picture at the size it is shown at, for a 3D scene that is drawn at another size (ngl_vk_set_scene_scale). |  | FrameCommands, FullscreenPipelines, GpuDevice, GpuImage, PictureSetLayout, PictureSets and 2 more | `ngl_vk/src/post/shown_picture.h:26` | 32_startup.inc, 46_target_resize.inc, shown_picture.cpp and 1 more |
| `DepthProbe` | The picture's depth at chosen points, read back for the game (ngl_vk.h, ngl_vk_probe_depth and ngl_vk_probe_results). |  | FrameCommands, GpuBuffer, GpuDevice | `ngl_vk/src/probes/depth_probe.h:24` | last_frame.h, depth_probe.cpp, renderer.h |
| `DeviceLossProbe` | Finds out why a graphics device was lost (ngl_vk.h, ngl_vk_set_f1_probe): the validation layer with its messages on stderr, the driver's fault report, and markers in the commands that tell how far ... |  |  | `ngl_vk/src/probes/device_loss_probe.h:20` | gpu_device.h, device_loss_probe.cpp, grass_twin.h and 1 more |
| `GrassTwin` | The grass drawn into the multisampled half of the picture with a multisampled twin of its pipeline, instead of with one sample after the resolve: what the device-loss probe tries out (ngl_vk.h, ... |  | DeviceLossProbe, GpuBuffer, GpuDevice, PipelineCacheFile | `ngl_vk/src/probes/grass_twin.h:18` | 20_grass.inc, grass_twin.cpp, renderer.h |
| `PixelProbe` | Every fragment that lands on one pixel of the picture, noted down by the shaders for whoever hunts a flickering or missing surface (ngl_vk.h, ngl_vk_debug_zprobe and ngl_vk_zprobe_results; a debug ... |  | FrameCommands, GpuBuffer, GpuDevice | `ngl_vk/src/probes/pixel_probe.h:23` | last_frame.h, pixel_probe.cpp, renderer.h |
| `GamePicture` | The picture a game hands over as pixels with a frame, already drawn: a film's, say. |  | FrameCommands, FullscreenPipelines, GpuBuffer, GpuDevice, GpuImage, PictureSetLayout and 2 more | `ngl_vk/src/quads/game_picture.h:20` | 32_startup.inc, game_picture.cpp, renderer.h |
| `QuadBatch` | The 2D quads of a frame (ngl_vk_draw_quads): triangles in the pixels of the game's own screen, drawn over each other in the order the game hands them over. |  | FrameCommands, GpuBuffer, GpuDevice, PictureSetLayout, PipelineCacheFile | `ngl_vk/src/quads/quad_batch.h:23` | 43_frame_calls.inc, quad_batch.cpp, renderer.h |
| `Renderer` | The renderer: the one object that owns every part of it. |  | Anisotropy, CamoPaint, ColorTablePass, CutOuts, DepthDirection, DepthProbe and 35 more | `ngl_vk/src/renderer.h:50` | ngl_vk.cpp |
| `CamoPaint` | The weapon camos: a gun drawn with a camo's pictures in place of its own color and shine (ngl_vk.h camo_texture). |  | FrameCommands, GpuDevice, PipelineCacheFile, Samplers, TextureStore | `ngl_vk/src/scene/camo_paint.h:20` | 28_mesh_draw_pass.inc, 31_effect_count_and_camo.inc, 41_zprobe_and_depth_direction.inc and 3 more |
| `CutOuts` | Closed shapes that keep something out of themselves (ngl_vk/cut_outs.h): which pixels show a surface inside one, as a picture of marks for the shaders of what has to stay out. |  | DepthDirection, FrameCommands, GeometryBuffers, GpuDevice, GpuImage, MeshStore and 3 more | `ngl_vk/src/scene/cut_outs.h:24` | renderer.h, cut_outs.cpp, sea_water.h |
| `DepthDirection` | Which way the scene's depth runs: standard, 0 near and 1 far, or reversed, 1 near and 0 far, which leaves more of a float's precision for the distance ([rexglue-native thread2] rz; ... |  |  | `ngl_vk/src/scene/depth_direction.h:18` | 12_msaa_target.inc, 18_msaa_pipeline_twins.inc, fullscreen_pipelines.h and 4 more |
| `GrowingList` | A list whose room grows to the largest it has held and stays, so a frame that is no larger than an earlier one takes no memory. |  |  | `ngl_vk/src/scene/growing_list.h:12` | lamp_lights.h |
| `HeightFog` | The fog that thins with height (ngl_vk.h fog_thinning, fog_distance) of one mesh draw, written as the two vec4s mesh.vert reads in the draw's slot (FOG_HEIGHT_FLOATS_AT). |  |  | `ngl_vk/src/scene/height_fog.h:10` | 24_mesh_list.inc, height_fog.cpp |
| `LampLights` | The frame's lamps: lights with a place, a reach and a shadow map of their own (ngl_vk.h ngl_vk_set_lamps). |  | GpuBuffer, GpuDevice, GpuImage, GrowingList, Squares | `ngl_vk/src/scene/lamp_lights.h:20` | 26b_lamp_shadow_draws.inc, renderer.h, lamp_lights.cpp |
| `Squares` | How many squares the maps' picture has, across and down. |  |  | `ngl_vk/src/scene/lamp_lights.h:70` | lamp_lights.cpp |
| `Material` | What one mesh draw is made of (skin, gun metal, glass, water, ...) and which of its maps count; MaterialKinds fills it in. |  |  | `ngl_vk/src/scene/material_kinds.h:14` | 23_draw_lights.inc, 24_mesh_list.inc, 28_mesh_draw_pass.inc and 1 more |
| `MaterialKinds` | Tells the material of a draw. |  | Material, TextureStore | `ngl_vk/src/scene/material_kinds.h:65` | renderer.h, material_kinds.cpp |
| `SceneCopy` | A copy of the picture as it is when only the opaque scene has been drawn, for what shows that scene through itself while it is drawn over it (water). |  | FrameCommands, GpuDevice, GpuImage | `ngl_vk/src/scene/scene_copy.h:12` | scene_copy.cpp, sea_water.h |
| `SeaWater` | The sea as World at War draws it (ngl_vk/sea_water.h): the far sheet and the moving tiles near the eye, between the opaque scene and everything blended. |  | CutOuts, DepthDirection, DrawSampling, FrameCommands, GeometryBuffers, GpuDevice and 7 more | `ngl_vk/src/scene/sea_water.h:29` | renderer.h, sea_water.cpp |
| `ShaderCode` | The renderer's shaders, as SPIR-V. |  |  | `ngl_vk/src/shader_code.h:10` | question_list.cpp, question_list.h, question_runner.cpp and 5 more |
| `Anisotropy` | Anisotropic filtering as the player chooses it: a texture with smaller levels that is seen at a slope is read with several samples along the slope, so it stays sharp farther away. |  | DrawAddressing, FrameCommands, GpuDevice, Samplers, TextureStore | `ngl_vk/src/textures/anisotropy.h:25` | renderer.h, anisotropy.cpp |
| `DrawAddressing` | What a draw can choose for its textures past their edge (ngl_vk_mesh_draw's address field): the texture repeated, or a transparent black border. |  | GpuDevice, PictureSetLayout, Samplers, TextureSetTable, TextureStore | `ngl_vk/src/textures/draw_addressing.h:22` | renderer.h, anisotropy.h, draw_addressing.cpp and 1 more |
| `DrawFilters` | The filter a draw can choose for its textures (ngl_vk_mesh_draw's filter field): the nearest texel, or the four around the point blended, both in the nearest level. |  | GpuDevice, PictureSetLayout, Samplers, TextureSetTable, TextureStore | `ngl_vk/src/textures/draw_filters.h:20` | renderer.h, draw_filters.cpp |
| `DrawSampling` | How a draw's textures are read when it tells the game's own sampling for each of them (ngl_vk_mesh_draw's sampling bytes): the filter between texels and between levels, the anisotropy, and what is ... |  | DrawAddressing, FrameCommands, GpuDevice, PictureSetLayout, Texture, TextureSetTable and 2 more | `ngl_vk/src/textures/draw_sampling.h:26` | renderer.h, sea_water.h, draw_sampling.cpp |
| `Way` | One way of reading a texture that a draw can ask for: what lies past the edge, the filters and the anisotropy. |  |  | `ngl_vk/src/textures/draw_sampling.h:52` | draw_sampling.cpp |
| `PictureSetLayout` | The layout of a descriptor set that hands a shader one picture; PictureSets makes its sets with it. |  | GpuDevice | `ngl_vk/src/textures/picture_sets.h:16` | shown_picture.h, game_picture.h, quad_batch.h and 10 more |
| `PictureSets` | Descriptor sets that each hand a shader one picture, together with the sampler it is read through. |  | GpuDevice, PictureSetLayout | `ngl_vk/src/textures/picture_sets.h:30` | shown_picture.h, game_picture.h, renderer.h and 6 more |
| `Samplers` | How the shaders read a texture between its texels, between its levels and past its edge. |  | GpuDevice | `ngl_vk/src/textures/samplers.h:25` | 05_material_pass_binding.inc, 09_debug_show_nodes.inc, 19_tree_draws_and_texture_census.inc and 15 more |
| `SolidPicture` | A picture of a single texel, all one color: what a shader reads where a draw has no picture of its own. |  | FrameCommands, GpuDevice, GpuImage | `ngl_vk/src/textures/solid_picture.h:11` | 31_effect_count_and_camo.inc, renderer.h, solid_picture.cpp and 2 more |
| `StagingBuffer` | A buffer the CPU writes and the GPU copies from, for one copy: it is freed when this object ends, so the copy must have been waited for by then. |  | GpuBuffer, GpuDevice, TexturePixels | `ngl_vk/src/textures/staging_buffer.h:14` | staging_buffer.cpp, texture_store.cpp, texture_uploads.cpp and 1 more |
| `Texture` | One texture as the GPU has it, and the limits all textures share. |  | GpuImage | `ngl_vk/src/textures/texture.h:15` | 11_textures_and_cubes.inc, hd_pictures.inc, plain_meshes.inc and 11 more |
| `TextureNumbers` | Which texture numbers are in use, given back, or free. |  |  | `ngl_vk/src/textures/texture_numbers.h:21` | texture_numbers.cpp, texture_store.h |
| `TexturePixels` | The pixels a game hands over for a texture: its levels, largest first (a cube's: six faces a level), and where each of them lies in the buffer the GPU copies them from. |  |  | `ngl_vk/src/textures/texture_pixels.h:14` | staging_buffer.cpp, staging_buffer.h, texture_pixels.cpp and 4 more |
| `TextureSetTable` | Further descriptor sets for the textures, for draws that want one read in another way than its own set reads it. |  | GpuDevice, PictureSetLayout, PictureSets, Texture | `ngl_vk/src/textures/texture_set_table.h:17` | draw_addressing.h, draw_filters.h, draw_sampling.h and 1 more |
| `TextureStore` | The textures games make: each has a number, an image on the GPU and a descriptor set that hands it to the shaders. |  | FrameCommands, GpuDevice, LastFrame, PictureSets, Samplers, SolidPicture and 4 more | `ngl_vk/src/textures/texture_store.h:28` | 28_mesh_draw_pass.inc, renderer.h, camo_paint.h and 6 more |
| `TextureUploads` | How a texture's pixels get into its image on the GPU. |  | FrameCommands, GpuBuffer, GpuDevice, LastFrame, StagingBuffer, TexturePixels | `ngl_vk/src/textures/texture_uploads.h:26` | renderer.h, texture_store.h, texture_uploads.cpp |
| `ColorTablePass` | Draws a picture through a color table into another image: each of its red, green and blue is looked up in the table (a game's gamma ramp: its brightness, as its console's display showed it). |  | Canvas, FullscreenPipelines, GpuBuffer, GpuDevice, GpuImage, PictureSetLayout and 2 more | `ngl_vk/src/window/color_table_pass.h:24` | 32_startup.inc, renderer.h, color_table_pass.cpp and 4 more |
| `PlainColorTable` | The color table that changes nothing. |  | ColorTablePass | `ngl_vk/src/window/picture_output.cpp:9` | its own file |
| `PictureOutput` | The finished picture drawn into an image of the program that ngl_vk runs in, which owns the device and shows its frames itself (ngl_vk.h, ngl_vk_output: Call of Duty 3 under the SDK's presenter). |  | ColorTablePass, FrameCommands, GpuDevice, WindowFit | `ngl_vk/src/window/picture_output.h:19` | 44_output_pass.inc, renderer.h, picture_output.cpp |
| `Swapchain` | The window the finished frames are shown in: its surface and its swapchain, whose pictures are shown in turn. |  | GpuDevice, StartupLog, WindowOverlay, WindowPictures, WindowReadback | `ngl_vk/src/window/swapchain.h:24` | 10_window_swapchain.inc, 32_startup.inc, renderer.h and 1 more |
| `WindowColorTable` | The color table a game puts between its picture and the window (ngl_vk_set_window_table: Big Red One's gamma ramp, the game's brightness as the Xbox's display showed it). |  | ColorTablePass, FrameCommands, GpuDevice, GpuImage | `ngl_vk/src/window/window_color_table.h:19` | renderer.h, window_color_table.cpp, window_copy.h |
| `WindowCopy` | The end of a frame that is shown: its finished picture copied into the window's, to its place there and black around it, by the player's fit and scaling, through the color table and the sharpening ... |  | FrameCommands, Showing, WindowColorTable, WindowFit, WindowOverlay, WindowPictures and 2 more | `ngl_vk/src/window/window_copy.h:20` | renderer.h, window_copy.cpp |
| `Showing` | How a picture is shown: said on stderr whenever it changes, so that a run's log tells where the picture went. |  |  | `ngl_vk/src/window/window_copy.h:33` | window_copy.cpp |
| `WindowFit` | Where the finished picture goes in the window (or in the image a game shows itself) and how it is scaled into it: the player's two choices, and the arithmetic that places a picture by them. |  |  | `ngl_vk/src/window/window_fit.h:14` | 33_window_copy.inc, renderer.h, picture_output.h and 2 more |
| `WindowOverlay` | What a game draws over its window itself, after the frame's picture is placed there: at the window's resolution, so it is never scaled with the picture (the F2 window; ngl_vk.h, ... |  | FrameCommands, GpuDevice, WindowPictures | `ngl_vk/src/window/window_overlay.h:18` | renderer.h, swapchain.h, window_copy.h and 1 more |
| `WindowPictures` | The pictures of a window, which are drawn into and shown in turn. |  |  | `ngl_vk/src/window/window_pictures.h:24` | swapchain.cpp, swapchain.h, window_copy.cpp and 5 more |
| `WindowReadback` | The picture the window shows, copied out for the host: the proof of what the player sees, the bars, the stretch, the centering and the window overlay included (ngl_vk.h, ngl_vk_set_window_readback). |  | FrameCommands, GpuBuffer, GpuDevice, LastFrame, WindowPictures | `ngl_vk/src/window/window_readback.h:19` | renderer.h, swapchain.h, window_copy.h and 1 more |
| `WindowSharpening` | The window's picture through AMD FidelityFX CAS or FSR 1 (ngl_vk.h, NGL_VK_SCALE_CAS and NGL_VK_SCALE_FSR): drawn at the size it has in the window, which the window copy then copies in one to one. |  | FrameCommands, FullscreenPipelines, GpuDevice, GpuImage, PictureSetLayout, PictureSets and 1 more | `ngl_vk/src/window/window_sharpening.h:22` | 32_startup.inc, shown_picture.h, renderer.h and 2 more |

## Shared by all games: clocks, network, platform (xplat)

| Class | Its job | Base | Uses our classes | File | Used in |
|---|---|---|---|---|---|
| `SettingStartValue` | What one yes/no setting starts with; every other setting keeps the game's own start value. |  |  | `xplat/include/xplat/setting_start_value.hpp:15` | bo1_effect_limit.cpp, waw_effect_limit.cpp |
| `UsageError` | **no comment yet** | Exception |  | `xplat/tools/glslc_glslang.py:34` | its own file |
| `Options` | **no comment yet** |  |  | `xplat/tools/glslc_glslang.py:39` | make_menu_sans.py, make_title_fonts.py |

## Shared by all games: mouse and controllers (inputkit)

| Class | Its job | Base | Uses our classes | File | Used in |
|---|---|---|---|---|---|
| `Tracker` | **no comment yet** |  |  | `inputkit/include/inputkit/activity.h:50` | rumble_hold.h, activity.cpp |
| `MotionQueue` | **no comment yet** |  |  | `inputkit/include/inputkit/mouse.h:61` | mouse_look.h, mouse_test.cpp, bo1_mouse.cpp and 6 more |
| `ButtonBinds` | **no comment yet** |  |  | `inputkit/include/inputkit/pad_binds.h:50` | hud_overlay.cpp, pad_binds.cpp |
| `PointerCapture` | inputkit - holding the mouse pointer for mouse look, in the ports built on the ReXGlue SDK (World at War, Call of Duty 4, Call of Duty 2; header only, so inputkit itself needs no SDK). |  |  | `inputkit/include/inputkit/rex/pointer_capture.h:20` | bo1_mouse.h, cod2_pc_input.h, cod4_mouse.h and 2 more |
| `RumbleHold` | inputkit - no vibration on the first controller while the keyboard and mouse are in use, in the ports built on the ReXGlue SDK (Call of Duty 2, World at War, Call of Duty 4; header only, so ... |  | Tracker | `inputkit/include/inputkit/rex/rumble_hold.h:47` | rumble.cpp, cod4_rumble.cpp, waw_rumble.cpp |
| `ActivityListener` | A window listener that only watches: every key, mouse button, wheel step and mouse motion goes to a RumbleHold, and nothing is marked handled, so the game's own listeners below it get every event ... | rex::ui::WindowInputListener | RumbleHold | `inputkit/include/inputkit/rex/rumble_hold.h:181` | cod4_rumble.cpp, waw_rumble.cpp |
| `Table` | **no comment yet** |  |  | `inputkit/include/inputkit/weapon_sens.h:32` | f2_accel.cpp, aim_sensitivity.cpp, diagnostics.cpp and 14 more |

## Shared by all games: button pictures (glyphkit)

| Class | Its job | Base | Uses our classes | File | Used in |
|---|---|---|---|---|---|
| `Canvas` | glyphkit - the drawing surface the glyph sets are written against. |  |  | `glyphkit/src/canvas.h:53` | canvas.cpp, font.cpp, glyphkit.cpp and 11 more |
| `Page` | A page to place glyphs on. |  |  | `glyphkit/tools/sheet.cpp:70` | its own file |

## Shared by the Xbox 360 games: console parts done natively

| Class | Its job | Base | Uses our classes | File | Used in |
|---|---|---|---|---|---|
| `GammaLayout` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/x360_native/gpu/d3d_gamma.h:12` | its own file |
| `D3dGamma` | Shared by every Xbox 360 title's port - [x360-native-gpu-mem] Native 256-entry gamma ramp reader from the guest Direct3D device copy (256 big-endian uint16_t per R/G/B channel, top 10 bits -> ... |  | GammaLayout | `COD_3_WAW_Setup-tool/recomp/src/x360_native/gpu/d3d_gamma.h:37` | 23_shadows_and_painter.inc, d3d_gamma.cpp |
| `D3dRingLayout` | Verified Direct3D device field offsets for one Xbox 360 title (decimal offsets from GPU-MATRIX.md). |  |  | `COD_3_WAW_Setup-tool/recomp/src/x360_native/gpu/d3d_no_hardware.h:13` | its own file |
| `D3dNoHardware` | Manages Xbox 360 Direct3D's no-hardware mode so native Vulkan/DX12 renderers write zero packets to the Xenos ring. |  | D3dRingLayout | `COD_3_WAW_Setup-tool/recomp/src/x360_native/gpu/d3d_no_hardware.h:55` | d3d_bypass.cpp, d3d_no_hardware.cpp |
| `D3dQueries` | x360_native/gpu/d3d_queries.h - Shared Xbox 360 Direct3D occlusion/event query responder. |  |  | `COD_3_WAW_Setup-tool/recomp/src/x360_native/gpu/d3d_queries.h:46` | d3d_queries.cpp |
| `SkipDrawStats` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/x360_native/gpu/d3d_skip_draws.h:39` | d3d_skip_draws.cpp |
| `D3dSkipDraws` | x360_native/gpu/d3d_skip_draws.h - Shared Xbox 360 Direct3D draw-skip gate for native renderers. |  | SkipDrawStats | `COD_3_WAW_Setup-tool/recomp/src/x360_native/gpu/d3d_skip_draws.h:49` | d3d_skip_draws.cpp |
| `StoredLevel` | The bytes one level of a texture takes in the console's memory. |  |  | `COD_3_WAW_Setup-tool/recomp/src/x360_native/gpu/stored_level.h:15` | game_packed_texture.inc, game_texture_reader.inc, xenos_texture.cpp |
| `PhysicalSpan` | Safe, bounded view over Xbox 360 physical GPU memory (512 MiB by default). |  |  | `COD_3_WAW_Setup-tool/recomp/src/x360_native/gpu/xenos_texture.h:18` | xenos_texture.cpp, xenos_vertex.cpp, xenos_vertex.h and 3 more |
| `XenosTexture` | x360_native/gpu/xenos_texture.h - Shared Xbox 360 Xenos texture fetch-constant decoder. |  | PhysicalSpan | `COD_3_WAW_Setup-tool/recomp/src/x360_native/gpu/xenos_texture.h:67` | xenos_texture.cpp, native_side.cpp, cod4_native_side.cpp and 1 more |
| `XenosVertex` | x360_native/gpu/xenos_vertex.h - Shared Xbox 360 Xenos packed vertex format decoders. |  | PhysicalSpan | `COD_3_WAW_Setup-tool/recomp/src/x360_native/gpu/xenos_vertex.h:13` | xenos_vertex.cpp, cod4_native_side.cpp |
| `Vec128` | vec128: the 16 bytes exactly as in guest memory (lane 0 first, each 32-bit lane big-endian). |  |  | `COD_3_WAW_Setup-tool/recomp/src/x360_native/guest_mem.h:56` | its own file |
| `GuestPtr` | A typed guest pointer: a 32-bit guest address plus the memory base. |  | Vec128 | `COD_3_WAW_Setup-tool/recomp/src/x360_native/guest_mem.h:72` | its own file |
| `AccessTrap` | DRAFT, Linux x86-64 analysis builds only (never shipped, never on by default). |  |  | `COD_3_WAW_Setup-tool/recomp/src/x360_native/layout/access_trap.h:28` | its own file |
| `GuestView` | iw::layout::GuestView: bounded, bit-exact big-endian reads of one guest range. |  |  | `COD_3_WAW_Setup-tool/recomp/src/x360_native/layout/guest_view.h:15` | native_assets.h, ngl_mesh.h |
| `GuestImage` | The other direction, for the round-trip check: native value -> the guest's big-endian bytes. |  |  | `COD_3_WAW_Setup-tool/recomp/src/x360_native/layout/guest_view.h:58` | native_assets.h, ngl_mesh.h |
| `NativeAsset` | Base of every native asset. |  |  | `COD_3_WAW_Setup-tool/recomp/src/x360_native/layout/native_assets.h:36` | ngl_mesh.h |
| `AssetConverter` | One asset type's converter: reads guest bytes, builds the native object, and can write the guest image of what it read (round trip) so the check compares every byte it claims to understand. |  | GuestImage, GuestView, NativeAsset | `COD_3_WAW_Setup-tool/recomp/src/x360_native/layout/native_assets.h:57` | ngl_mesh.h |
| `AssetTypeState` | **no comment yet** |  | AssetConverter | `COD_3_WAW_Setup-tool/recomp/src/x360_native/layout/native_assets.h:69` | its own file |
| `AssetRegistry` | **no comment yet** |  | AssetTypeState, GuestImage, GuestView, NativeAsset | `COD_3_WAW_Setup-tool/recomp/src/x360_native/layout/native_assets.h:87` | its own file |
| `NativeGrassBlockEntry` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/x360_native/layout/native_grass_cache.h:31` | grass_native.cpp |
| `NativeGrassCache` | Direct-mapped, generation-stamped, zero-allocation cache (one thread-local instance per calling thread). |  | NativeGrassBlockEntry | `COD_3_WAW_Setup-tool/recomp/src/x360_native/layout/native_grass_cache.h:81` | grass_native.cpp |
| `NativeMeshEntry` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/x360_native/layout/native_mesh_cache.h:25` | addmesh_native.cpp |
| `NativeMeshCache` | Direct-mapped, generation-stamped, zero-allocation cache (designed as one thread-local instance per calling thread). |  | NativeMeshEntry | `COD_3_WAW_Setup-tool/recomp/src/x360_native/layout/native_mesh_cache.h:124` | addmesh_native.cpp |
| `NativeLod` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/x360_native/layout/ngl_mesh.h:28` | its own file |
| `NativeMesh` | **no comment yet** | NativeAsset | NativeLod | `COD_3_WAW_Setup-tool/recomp/src/x360_native/layout/ngl_mesh.h:48` | its own file |
| `MeshConverter` | **no comment yet** | AssetConverter | GuestImage, GuestView, NativeAsset, NativeLod, NativeMesh | `COD_3_WAW_Setup-tool/recomp/src/x360_native/layout/ngl_mesh.h:99` | its own file |
| `HandleTable64` | x360_native/mem/handle_table64.h - Generation-checked 32-bit guest handle <-> 64-bit native pointer bridge. |  |  | `COD_3_WAW_Setup-tool/recomp/src/x360_native/mem/handle_table64.h:39` | handle_table64.cpp |
| `NativeArena64` | Reserve-once, commit-on-demand, decommit-on-reset native 64-bit linear arena. |  |  | `COD_3_WAW_Setup-tool/recomp/src/x360_native/mem/native_arena64.h:56` | native_arena64.cpp |
| `List` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/x360_native/native_group.h:43` | camo_system.h, gloves_system.h, ngl_camo.cpp and 7 more |
| `NativeGroup` | Shared by every Xbox 360 title's port (CoD3, CoD2, CoD4, World at War, Black Ops, Classic) - [native-convert] One class for what each of CoD3's native1201 group files repeats by hand ... |  |  | `COD_3_WAW_Setup-tool/recomp/src/x360_native/native_group.h:53` | its own file |
| `FirstWarnings` | Lets only the first warnings of a kind through, so that many damaged messages can't fill the log. |  |  | `COD_3_WAW_Setup-tool/recomp/src/x360_native/network/first_warnings.h:10` | player_places_mp.cpp |
| `TitleTable` | Shared by every Xbox 360 title's port - [native-convert] Per-game address tables for the shared native layer: one class, one table per program. |  |  | `COD_3_WAW_Setup-tool/recomp/src/x360_native/title_table.h:28` | its own file |
| `BlockArena` | Shared by every game's port - [acct2-decomp] (continuing memory-360's work for more games): one range of guest addresses handed out in blocks, with a record of what each block is for. |  |  | `COD_3_WAW_Setup-tool/recomp/src/guest_memory/block_arena.h:23` | block_arena.cpp, iw_zone.cpp |
| `GraphicsNames` | guest_memory - [overnight-1215] DRAFT, not built into any title yet. |  |  | `COD_3_WAW_Setup-tool/recomp/src/guest_memory/graphics_names.h:39` | its own file |
| `GuestWords` | Shared by every Xbox 360 game's port - [clock-effects-audit] : single values of the game's memory, which keeps them big-endian as on the console. |  |  | `COD_3_WAW_Setup-tool/recomp/src/guest_memory/guest_words.h:20` | device_registers.h, detail_log.cpp, detail_log.h and 14 more |
| `SizesBack` | Puts the game's own sizes back when the game's function is left, however it is left. |  |  | `COD_3_WAW_Setup-tool/recomp/src/guest_memory/iw_zone.cpp:119` | its own file |
| `RoomBlocksGuard` | hands one zone's room blocks back unless the game's function returned. |  |  | `COD_3_WAW_Setup-tool/recomp/src/guest_memory/iw_zone.cpp:144` | its own file |
| `MemorySource` | Where memory outside the game's pool comes from. |  |  | `COD_3_WAW_Setup-tool/recomp/src/guest_memory/spare_memory.h:20` | its own file |
| `SpareMemory` | Shared by every Xbox 360 game's port - [clock-effects-audit] : the console's memory that a game's own pool leaves over. | MemorySource |  | `COD_3_WAW_Setup-tool/recomp/src/guest_memory/spare_memory.h:28` | spare_memory.cpp, water_hooks.cpp |

## Shared by the Xbox 360 games: native renderers

| Class | Its job | Base | Uses our classes | File | Used in |
|---|---|---|---|---|---|
| `CpuUpload` | An upload buffer on the window's device, filled with the picture (as the window takes it: A2B10G10R10, each 8-bit value widened) and copied into the window's picture on its graphics queue; a copy ... |  | WindowPainter | `COD_3_WAW_Setup-tool/recomp/src/native_renderer/cpu_upload.h:18` | cpu_upload.cpp, native_window.cpp |
| `DeviceRegisters` | Reads the chip's registers as Direct3D's device holds them at one draw. |  | GuestWords, Texture | `COD_3_WAW_Setup-tool/recomp/src/native_renderer/device_registers.h:60` | its own file |
| `HandOverLog` | Counts the pictures handed to the window and dropped, and every 600 handed ones logs how long those took: the pictures a second the window got and the frames a second the game made. |  |  | `COD_3_WAW_Setup-tool/recomp/src/native_renderer/hand_over_log.h:13` | hand_over_log.cpp, native_window.cpp |
| `NativeWindow` | The window a native renderer's pictures go to, with the GPU emulation off. |  |  | `COD_3_WAW_Setup-tool/recomp/src/native_renderer/native_window.h:28` | native_window.cpp |
| `WindowDevice` | The window's side of Vulkan, for ngl_vk to draw on: the running game's presenter and device, and the hold on the window's graphics queue, which the SDK guards with a mutex ... |  |  | `COD_3_WAW_Setup-tool/recomp/src/native_renderer/window_device.h:18` | native_window.cpp, window_device.cpp |
| `WindowPainter` | Paints handed-over pictures on a thread of its own. |  |  | `COD_3_WAW_Setup-tool/recomp/src/native_renderer/window_painter.h:16` | cpu_upload.cpp, cpu_upload.h, native_window.cpp and 1 more |
| `WindowSize` | Keeps the window's size as the window's events give it (on the UI thread) for the drawing thread to read: both halves in one word, so a reader never pairs a new width with an old height. | rex::ui::WindowListener |  | `COD_3_WAW_Setup-tool/recomp/src/native_renderer/window_size.h:18` | native_window.cpp, window_size.cpp |

## Shared by all games: F2 window and menus

| Class | Its job | Base | Uses our classes | File | Used in |
|---|---|---|---|---|---|
| `Code` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/f2/crosshair_cs2_code.h:61` | crosshair_cs2_code.cpp, f2_crosshair_cs2.cpp, 19_tree_draws_and_texture_census.inc and 2 more |
| `SpeedSample` | (owner: "Just wanna make sure the mouse hz doesn't cause ANY problems", "check for up to 16k hz"; helpers/mousehz/MOUSEHZ.md M2). |  |  | `COD_3_WAW_Setup-tool/recomp/src/f2/f2_accel.h:64` | f2_accel.cpp, mouse_look.cpp |
| `SpeedMeter` | **no comment yet** |  | SpeedSample | `COD_3_WAW_Setup-tool/recomp/src/f2/f2_accel.h:69` | mouse_look.cpp |
| `CommandQueue` | Console commands from the UI thread (the CONSOLE page, a row that sets one of the game's dvars) to the game's frame hook, which runs them through the game's Cbuf_AddText. |  |  | `COD_3_WAW_Setup-tool/recomp/src/f2/f2_common.h:33` | f2_common.cpp, bo1_f2.cpp, cod2_f2.cpp and 3 more |
| `TestScript` | A test run's steps for the window: "<seconds>:<step>\|...", the seconds counted from the first UI frame. |  | CommandQueue, Overlay | `COD_3_WAW_Setup-tool/recomp/src/f2/f2_common.h:183` | f2_common.cpp, pc_menu.cpp, bo1_f2.cpp and 4 more |
| `ConsoleLog` | The last lines the game printed: a ring of fixed slots, so adding a line doesn't allocate once the slots have grown to their longest line. |  |  | `COD_3_WAW_Setup-tool/recomp/src/f2/f2_console.h:23` | f2_console.cpp, cod2_f2.cpp, cod4_f2.cpp and 2 more |
| `Greyed` | A row the game can't feed yet: greyed, with the reason. |  |  | `COD_3_WAW_Setup-tool/recomp/src/f2/f2_crosshair_cs2.cpp:1470` | its own file |
| `HasPalette` | The theme with the player's colors in it. | std::false_type |  | `COD_3_WAW_Setup-tool/recomp/src/f2/f2_custom_colors.h:102` | its own file |
| `HoldTimer` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/f2/f2_hold.h:19` | f2_pad.h |
| `PadShortcut` | **no comment yet** |  | HoldTimer | `COD_3_WAW_Setup-tool/recomp/src/f2/f2_pad.h:26` | f2_pad.cpp, f2_window.cpp, f2_window.h and 2 more |
| `SettingsWindow` | **no comment yet** | rex::ui::ImGuiDialog | PadShortcut | `COD_3_WAW_Setup-tool/recomp/src/f2/f2_window.h:51` | f2_window.cpp, cod3_app.cpp, cod3mp_app.cpp and 1 more |
| `Overlay` | The always-on part: watches the controllers for Back + Start, feeds them to the window while it is open, shows a small "hold to open the settings" hint while the hold fills, and opens / closes the ... | rex::ui::ImGuiDialog, rex::ui::WindowInputListener | PadShortcut, SettingsWindow | `COD_3_WAW_Setup-tool/recomp/src/f2/f2_window.h:80` | f2_common.cpp, f2_common.h, f2_window.cpp and 8 more |
| `RowProvider` | One per prefix ("port", "video", "dvar", "game", ...). |  |  | `COD_3_WAW_Setup-tool/recomp/src/menukit/menukit.h:55` | menukit_data.cpp, menukit_nav.cpp, menukit_selftest.cpp and 4 more |
| `Adapter` | One per game and program. |  | RowProvider | `COD_3_WAW_Setup-tool/recomp/src/menukit/menukit.h:70` | menukit_data.cpp, menukit_nav.cpp, menukit_selftest.cpp and 5 more |
| `Navigator` | **no comment yet** |  | Adapter | `COD_3_WAW_Setup-tool/recomp/src/menukit/menukit.h:131` | menukit_nav.cpp, menukit_selftest.cpp, cod3_menukit.cpp and 2 more |
| `Value` | A value: a string, an array of values or an inline table of string fields. |  |  | `COD_3_WAW_Setup-tool/recomp/src/menukit/menukit_data.cpp:30` | its own file |
| `Section` | One [table] or [[table]] of the file, with its keys in order. |  | Value | `COD_3_WAW_Setup-tool/recomp/src/menukit/menukit_data.cpp:44` | its own file |
| `Reader` | **no comment yet** |  | Section, Value | `COD_3_WAW_Setup-tool/recomp/src/menukit/menukit_data.cpp:60` | its own file |
| `FakeProvider` | **no comment yet** | menukit::RowProvider |  | `COD_3_WAW_Setup-tool/recomp/src/menukit/menukit_selftest.cpp:44` | its own file |
| `FakeAdapter` | **no comment yet** | menukit::Adapter | FakeProvider, RowProvider | `COD_3_WAW_Setup-tool/recomp/src/menukit/menukit_selftest.cpp:86` | its own file |
| `Scanner` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/menukit/menukit_settings.cpp:37` | its own file |
| `SettingStore` | What a port gives for its settings: text in and out, as its F2 rows and its settings file hold them. |  |  | `COD_3_WAW_Setup-tool/recomp/src/menukit/menukit_settings.h:66` | menukit_settings.cpp |
| `SettingRows` | The "setting:" provider. | RowProvider | Adapter, SettingStore | `COD_3_WAW_Setup-tool/recomp/src/menukit/menukit_settings.h:79` | menukit_settings.cpp |

## Call of Duty 3: drawing

Where to find what: [game/ngl_side/README.md](../COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/README.md).

| Class | Its job | Base | Uses our classes | File | Used in |
|---|---|---|---|---|---|
| `FrameCornerUse` | how near a frame comes to ngl_vk's room for the frame's own corners. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/03_guest_memory_reads.inc:453` | its own file |
| `Direct3DBufferHeader` | a Direct3D buffer's 32-byte header (the vertex or index buffer object a surface points at; its fetch constant is at +0x18). |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/03_guest_memory_reads.inc:615` | 15_marks_and_world_lights.inc, plain_meshes.inc |
| `FieldEnd` | a field of the game's data that a reader is about to read, named by its LAST byte (object + 0x83 for the word at +0x80; at + 15 for a 16-byte vector). |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/03_guest_memory_reads.inc:662` | 10_list_send_and_strings.inc, 15_marks_and_world_lights.inc, 16_surface_corners.inc and 2 more |
| `Solid` | a generic surface node (or an old material class's, side90) and its scene |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/04_xenos_texture_decode.inc:693` | arms_model.h, gloves_system.h, 08_sun_and_model_lights.inc and 8 more |
| `DrawnOffsets` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/05_material_pass_binding.inc:60` | 08_sun_and_model_lights.inc, 33_model_light_keep_and_draw_hooks.inc |
| `KeepSteps` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/05_material_pass_binding.inc:90` | 33_model_light_keep_and_draw_hooks.inc |
| `DrawSceneScope` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/05_material_pass_binding.inc:992` | 22_solid_draws.inc |
| `HelperLap` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/08_sun_and_model_lights.inc:890` | 18_trees_leaves_grass.inc, 33_model_light_keep_and_draw_hooks.inc |
| `ModelLightLock` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/08_sun_and_model_lights.inc:940` | 33_model_light_keep_and_draw_hooks.inc |
| `CornerLitDraw` | a draw whose corners already carry its whole light, as the game's old simple classes are lit (cdSimple: mounted guns, parts of vehicles, props; cdSimpleUVAnim: tank treads; cdPropeller). |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/08_sun_and_model_lights.inc:1434` | 22_solid_draws.inc |
| `SetLightMemory` | the memory a light set's nodes and their data are kept in, for the readers that follow the active light list (the bullet marks', cdWorld's moving lights, cdSimple's light record). |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/08_sun_and_model_lights.inc:1485` | 15_marks_and_world_lights.inc, 16_surface_corners.inc |
| `SunCarry` | Where the last take's walk ended, to take one list twice (the early solids' check) |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/08_sun_and_model_lights.inc:1947` | 25_frame_limits_and_flicker.inc, 26_frame_dump.inc |
| `DrawScope` | SolidDraws' scope for one draw, by its index in the census (the walk's) |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/08_sun_and_model_lights.inc:2149` | 22_solid_draws.inc |
| `DrawnScope` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/08_sun_and_model_lights.inc:2201` | 22_solid_draws.inc |
| `Timed` | counted in g_frame_made, however it returns |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/11_textures_and_cubes.inc:337` | its own file |
| `Shape` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/14_mesh_build.inc:190` | 15_marks_and_world_lights.inc, 16_surface_corners.inc, 17_skinning_and_pose_watch.inc and 3 more |
| `FourBytesNormalized` | a vertex element declared D3DDECLTYPE_UBYTE4N, as the vertex fetch hands it to the shader. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/15_marks_and_world_lights.inc:915` | its own file |
| `FlagProgram` | the two flag programs. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/16_surface_corners.inc:744` | 22_solid_draws.inc |
| `SurfaceSkin` | SkinPosition for every corner of one surface, with each bone's two matrices (its inverse bind and the object's pose) read from guest memory and multiplied once per surface instead of once per ... |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/17_skinning_and_pose_watch.inc:100` | 18_trees_leaves_grass.inc |
| `Reasons` | why draws are left out (and what the drawn ones are), counted only on the frames that log it (g_quiet is false on the dump frames). |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/18_trees_leaves_grass.inc:1405` | cheat_watch.cpp, cheat_watch.h, 19_tree_draws_and_texture_census.inc and 5 more |
| `SolidLap` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/20_lights_and_draw_watch.inc:874` | 22_solid_draws.inc |
| `Note` | One surface of the native take: read when made, counted when it goes out of scope (a continue included) |  | Solid | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/21_water_and_primitive_census.inc:723` | button_prompts.cpp, button_prompts.h, camo_system.cpp and 44 more |
| `View` | **no comment yet** |  | FrameMap, LightTracks, LodCrossfade, ViewCut | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/21_water_and_primitive_census.inc:907` | cgame_view_shape.cpp, material_values.h, model_draw.cpp and 11 more |
| `CasterPlaceHash` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/21_water_and_primitive_census.inc:1313` | 22_solid_draws.inc, solid_part.inc |
| `TailSpanNote` | made at the top of the loop's body: notes the node's draws whatever way the body ends |  | Solid | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/21_water_and_primitive_census.inc:1360` | 22_solid_draws.inc |
| `SceneScale` | The Resolution scale, cod3_render_percent: the share of the shown picture's width and height the 3D world is drawn at. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/23_shadows_and_painter.inc:673` | its own file |
| `OutputTimes` | The time the drawing thread spends in ngl_vk_output, most of it waiting for the last one to finish on the GPU |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/23b_picture_queue.inc:13` | its own file |
| `SplitScreenEcho` | (cod3_native_split_screen_echo): a concussion's echo with two to four players on one screen. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/24_menu_blur_vulkan_start_post_effects.inc:1458` | 26_frame_dump.inc |
| `MultiplayerRainWatch` | cod3mp's rain. |  | Note | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/24_menu_blur_vulkan_start_post_effects.inc:1496` | 26_frame_dump.inc |
| `ScreenEchoOption` | the other screen trail, a concussion's echo (hit, fall, explosion). |  | SplitScreenEcho | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/24_menu_blur_vulkan_start_post_effects.inc:1514` | 26_frame_dump.inc |
| `ScreenEchoRate` | (cod3_fix_screen_echo_rate): the screen echo for the time one frame lasts. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/24_menu_blur_vulkan_start_post_effects.inc:1535` | 26_frame_dump.inc |
| `SolidsAtSend` | **no comment yet** |  | DrawListCheck, FrameGate, SunCarry | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/25_frame_limits_and_flicker.inc:1169` | 26_frame_dump.inc, 27_shader_saves_and_sky_draws.inc, 32_vulkan_check_and_frame_hooks.inc |
| `ConstantNamePlaces` | The kept tables, 256 places for each thread that asks: nobody waits while another looks a name up. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/27_shader_saves_and_sky_draws.inc:893` | its own file |
| `KeyHash` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/31_host_draw_logs.inc:30` | button_prompts.cpp, 08_sun_and_model_lights.inc, text_language.cpp and 1 more |
| `EffectCornerReader` | Turns each corner's words into the PC's byte order once. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/effect_corner_reader.inc:8` | 27_shader_saves_and_sky_draws.inc, effect_corners.inc |
| `SameRounding` | Gives a thread another one's rounding for as long as it lives, so that both get the same numbers. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/effect_corners.inc:24` | its own file |
| `EffectCorners` | The corners of one effect draw. |  | EffectCornerReader, SameRounding | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/effect_corners.inc:37` | 27_shader_saves_and_sky_draws.inc |
| `FrontSceneArms` | The glove classes (game/gloves, through game/ngl_gloves.h) never read the game's memory; this class does it for them. | cod3::gloves::GameArms | SpaceMap, Surface, Vec3 | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/front_scene_arms.inc:12` | 22_solid_draws.inc |
| `GamePackedTexture` | Puts a stored texture's blocks in reading order and in the PC's byte order. |  | StoredLevel | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/game_packed_texture.inc:14` | pictures_ahead.inc |
| `GameTextureReader` | Finds the levels of a DXT texture from its fetch constant and copies them. |  | StoredLevel | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/game_texture_reader.inc:30` | pictures_ahead.inc |
| `GraphicsMemory` | Says how much of the graphics card's memory HD pictures may fill. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/hd_pictures/graphics_memory.inc:13` | hd_pictures.inc |
| `AlphaRule` | What is done to the alpha of a cut-out picture (leaves, nets, grass cards). |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/hd_pictures/hd_picture_recipe.inc:16` | 11_textures_and_cubes.inc, hd_pictures.inc, pictures_ahead.inc |
| `OriginalAlpha` | The alpha of the game's own picture, which its HD copy has to respect: a pack must not make a wall or a soldier see-through. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/hd_pictures/hd_picture_recipe.inc:44` | 11_textures_and_cubes.inc, hd_pictures.inc, pictures_ahead.inc |
| `PackPictureFile` | A pack's DDS file: its header checked, and the largest level that isn't too large for us found. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/hd_pictures/hd_picture_recipe.inc:79` | its own file |
| `HdPictureRecipe` | All that is needed to make one HD picture. |  | OriginalAlpha, PackPictureFile, PreparedTexture, StopSignal | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/hd_pictures/hd_picture_recipe.inc:146` | hd_pictures.inc, pictures_ahead.inc |
| `HdPictures` | Gives a draw its HD picture, or the game's own texture until that is loaded. |  | AlphaRule, GraphicsMemory, HdPictureRecipe, OriginalAlpha, PackRules, PicturesAhead and 8 more | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/hd_pictures/hd_pictures.inc:30` | 11_textures_and_cubes.inc, 26_frame_dump.inc, 30_resource_forgetting_and_worker.inc and 1 more |
| `CopyRoom` | How many bytes of the game's textures may wait as copies to be looked at. |  | Share | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/hd_pictures/pictures_ahead.inc:15` | its own file |
| `Share` | One copy's part of the room, held for as long as it lives. |  | CopyRoom | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/hd_pictures/pictures_ahead.inc:18` | its own file |
| `PicturesAhead` | Asks for HD pictures as soon as the game loads their textures, before anything draws them. |  | AlphaRule, CopyRoom, GamePackedTexture, GameTextureReader, HdPictureRecipe, OriginalAlpha and 5 more | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/hd_pictures/pictures_ahead.inc:40` | hd_pictures.inc |
| `PackRules` | Which of the packs' pictures may be used now. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/hd_pictures/texture_pack.inc:24` | hd_pictures.inc, pictures_ahead.inc |
| `TexturePack` | The HD pack and the player's own pack, read once and never changed, so any thread may ask. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/hd_pictures/texture_pack.inc:48` | 30_resource_forgetting_and_worker.inc, hd_pictures.inc, pictures_ahead.inc |
| `LookSource` | CoD3 has its lit shaders twice: "standard_12" reads the sun's shadow map, "NoShadows_12" is the same shader without it. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/look_source.inc:32` | 07_material_pass_readers.inc, 22_solid_draws.inc |
| `OddLightNotes` | the console draws an object whatever its lights hold (SimpleUploadOf's note); such a light is still worth a line in the log, because it tells where the value came from: the light itself, or the ... |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/odd_light_notes.inc:11` | 16_surface_corners.inc |
| `PassConstantTable` | a level file gives each shader of a pass a table of runs of registers, such as "registers 18 to 26 take the light block from +0xF0 on". |  | List | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/pass_constant_table.inc:21` | its own file |
| `Material` | What the game keeps for one strip's look (0x28 bytes in the list's own memory, filled by 0x820D3F28) |  | Texture | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/plain_meshes.inc:35` | its own file |
| `Triangles` | One strip's triangles, three corners each, in the form ngl_vk takes corners in |  | Direct3DBufferHeader | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/plain_meshes.inc:67` | its own file |
| `CornersInOrder` | ngl_vk draws a mesh's corner numbers over corners made for one frame. |  | RendererTurn | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/plain_meshes.inc:180` | 30_resource_forgetting_and_worker.inc |
| `PlainMesh` | One plain mesh node of a scene's list |  | CornersInOrder, FrameCorners, Material, Texture, Triangles | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/plain_meshes.inc:210` | 22_solid_draws.inc |
| `Tally` | What became of the plain meshes, for the log (cod3_debug_ngl_side): the drawn ones by the player's part of the screen they were drawn in, so that a view without them shows, and the others by their ... |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/plain_meshes.inc:331` | 22_solid_draws.inc, 25_frame_limits_and_flicker.inc, hd_pictures.inc |
| `GameTexture` | What the logs and the checks by name say about a texture. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/records/game_texture.inc:20` | 05_material_pass_binding.inc, 06_foliage_and_stale_blocks.inc, 11_textures_and_cubes.inc and 8 more |
| `MaterialMaps` | The color map is the texture whose sampler names it so (side33; a set's look by the surface's frame, side49 and side86), else the first DXT1 or DXT3 texture that isn't the lightmap (the DXT5 ones ... |  | Samplers, TextureList, TextureSlot | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/records/material_maps.inc:10` | its own file |
| `RecordShelf` | The game's records that a drawing thread has already read while it makes one frame's solids. |  | FrameAnswers | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/records/record_shelf.h:17` | texture_list.inc |
| `SamplerParameter` | a sampler parameter's +0x28 points at its sampler state as the effect's own text ("Texture=<Normal_Map_ Texture>; AddressU = Wrap; ..."), so the texture variable's name tells the maps apart. |  | ConsolePlaces, TextAnswers | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/records/sampler_parameter.inc:26` | 06_foliage_and_stale_blocks.inc, 19_tree_draws_and_texture_census.inc, 20_lights_and_draw_watch.inc and 3 more |
| `TextAnswers` | the names of the level's textures and samplers say what they are for. |  | FrameAnswers | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/records/text_answers.inc:22` | 05_material_pass_binding.inc, 19_tree_draws_and_texture_census.inc, sampler_parameter.inc |
| `TextureSlot` | One texture of a material, in the PC's byte order. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/records/texture_list.inc:8` | 06_foliage_and_stale_blocks.inc, 09_debug_show_nodes.inc, 19_tree_draws_and_texture_census.inc and 5 more |
| `TextureList` | A material's texture list (material +0x30), made by the game's 0x82156170 (multiplayer 0x8216E068): the number of textures, the number of the material's other values, then the textures, 0x20 bytes ... |  | Record, RecordShelf, SamplerParameter, TextureSlot | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/records/texture_list.inc:29` | 06_foliage_and_stale_blocks.inc, 07_material_pass_readers.inc, 09_debug_show_nodes.inc and 6 more |
| `Record` | The only place where the list's bytes are read |  | SamplerParameter, TextureSlot | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/records/texture_list.inc:60` | its own file |
| `SceneCameras` | One frame's scenes. |  | Note, Reasons, Solid | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/scene_cameras.inc:15` | 22_solid_draws.inc, solid_part.inc |
| `SkyGlowNode` | the sky glow's node of one view. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/sky_glow_node.inc:19` | ngl_side.cpp |
| `DrawListCheck` | Compares two makings of the same frame's draws word for word, for the debug settings that make them twice. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/solid_threads/draw_list_check.inc:10` | 25_frame_limits_and_flicker.inc, solid_runs.inc |
| `DrawNotes` | Notes that ngl_vk's draw has no room for, each kept under the draw's number in the frame's list. |  | Note | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/solid_threads/draw_notes.inc:11` | 08_sun_and_model_lights.inc, 22_solid_draws.inc, solid_part.inc and 1 more |
| `SolidRunScope` | Tells this thread's FrameAnswers which making of the solids it works on. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/solid_threads/frame_answers.h:19` | solid_answers.h, solid_runs.inc |
| `FrameAnswers` | A small table from keys to answers, for one thread. |  | SolidRunScope | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/solid_threads/frame_answers.h:43` | 06_foliage_and_stale_blocks.inc, 20_lights_and_draw_watch.inc, 21_water_and_primitive_census.inc and 5 more |
| `ImpactMarkLog` | The "im1" line (cod3_debug_ngl_side, every 5 s of real time, so the same at every frame limit and with no picture frame needed): the impact-mark nodes the lists held, how many were drawn and how ... |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/solid_threads/impact_mark_log.inc:15` | 22_solid_draws.inc |
| `LentCubes` | The reflection cubes a level's surfaces lend to those whose material names none. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/solid_threads/lent_cubes.h:12` | solid_part.inc, solid_runs.inc |
| `LogCount` | A total kept for one of the log's lines only. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/solid_threads/log_count.h:11` | 08_sun_and_model_lights.inc, 22_solid_draws.inc |
| `RendererTurn` | The renderer and the caches of its textures, cubes and meshes serve one thread at a time. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/solid_threads/renderer_turn.h:11` | 03_guest_memory_reads.inc, 11_textures_and_cubes.inc, 14_mesh_build.inc and 4 more |
| `SharedAnswers` | One table for all threads. |  | FrameAnswers | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/solid_threads/solid_answers.h:22` | its own file |
| `SolidAnswers` | The answers to one question (Question is a name for it, each question has tables of its own): first this thread's, without a lock, then those of the other threads. |  | FrameAnswers, SharedAnswers, SolidRunScope | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/solid_threads/solid_answers.h:53` | 06_foliage_and_stale_blocks.inc, 11_textures_and_cubes.inc, 14_mesh_build.inc |
| `SolidPart` | What a run of neighbouring solids leaves beside its draws and their notes. |  | LentCubes, SunsSeen | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/solid_threads/solid_part.inc:29` | 22_solid_draws.inc, solid_runs.inc |
| `SolidRuns` | Making the draws of a frame's solids was the longest part of a split-screen frame: with four players some 4000 of them, 7 microseconds each, one after another on one thread. |  | DrawListCheck, DrawNotes, LentCubes, Reasons, SolidPart, SolidRunScope and 1 more | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/solid_threads/solid_runs.inc:15` | its own file |
| `SolidWorkers` | The threads that help the drawing thread make a frame's solids. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/solid_threads/solid_workers.h:26` | solid_runs.inc |
| `SunsSeen` | While the solids are made, their suns are noted here. |  | Note | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/solid_threads/suns_seen.inc:10` | 08_sun_and_model_lights.inc, solid_part.inc |
| `TreeViewDetail` | the detail number (SpeedTree's LOD: 1 near to 0 far) of the tree instances in ONE view. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/tree_view_detail.inc:17` | 19_tree_draws_and_texture_census.inc |
| `WorldLightGates` | the gate byte of a world surface's lights of kinds 1, 3 and 4: the byte the Renders of cdWorld and WorldBlend find on their stack (oldclasses batch 3's note, at WorldLightsOf). |  | Slot, Surface, View | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/world_light_gates.inc:20` | ngl_side.cpp, 22_solid_draws.inc |
| `Surface` | **no comment yet** |  | Slot | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side/world_light_gates.inc:61` | 22_solid_draws.inc, front_scene_arms.inc |
| `CompareDrawer` | The presenter's drawer: the latest native picture right of the line | rex::ui::UIDrawer |  | `COD_3_WAW_Setup-tool/recomp/src/render/native_compare.cpp:110` | its own file |
| `CompareKeys` | The keys (render/native_compare.h) | rex::ui::WindowInputListener |  | `COD_3_WAW_Setup-tool/recomp/src/render/native_compare.cpp:232` | its own file |

## Call of Duty 3: everything else

| Class | Its job | Base | Uses our classes | File | Used in |
|---|---|---|---|---|---|
| `ConsoleKeyListener` | Intercepts the console keys before ImGui or the game see them. | rex::ui::WindowInputListener | CutsceneSkip, GameConsole | `COD_3_WAW_Setup-tool/recomp/src/cod3_app.h:20` | its own file |
| `MouseLookListener` | Raw relative mouse motion for cod3::MouseLook while the game holds the mouse. | rex::ui::WindowInputListener | CutsceneSkip | `COD_3_WAW_Setup-tool/recomp/src/cod3_app.h:77` | cod3_app.cpp |
| `Cod3App` | cod3 - Call of Duty 3 (Xbox 360) static recompilation, host application. | rex::ReXApp | ConsoleKeyListener, FilmLayer, GameConsoleDialog, HudOverlay, MouseLookListener | `COD_3_WAW_Setup-tool/recomp/src/cod3_app.h:99` | cod3_app.cpp, main.cpp |
| `MpConsoleKeyListener` | The console keys (~, Shift+~) and F2, before ImGui or the game see them. | rex::ui::WindowInputListener |  | `COD_3_WAW_Setup-tool/recomp/src/cod3mp_app.h:39` | cod3mp_app.cpp |
| `MpMouseLookListener` | Raw relative mouse motion for cod3::MouseLook while the game holds the mouse. | rex::ui::WindowInputListener |  | `COD_3_WAW_Setup-tool/recomp/src/cod3mp_app.h:51` | cod3mp_app.cpp |
| `Cod3MpApp` | cod3mp - Call of Duty 3's multiplayer program (codmp_xenonf.xex), host application. | rex::ReXApp | GameConsoleDialog, HudOverlay, MpConsoleKeyListener, MpMouseLookListener | `COD_3_WAW_Setup-tool/recomp/src/cod3mp_app.h:65` | cod3mp_app.cpp, main_mp.cpp |
| `Saved` | What AddMesh may write, saved for the check: the allocator top, the node and its parameter copy (from the top before the call, rounded up to 64), the static scaled matrix and its flag. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/addmesh_native.cpp:627` | its own file |
| `Stat` | A mean with its least and most. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ai_shots.cpp:674` | its own file |
| `BulletScope` | Around Bullet_Fire (0x82567A58; its hook is in ai_census.cpp): an AI shot with the player within 2000 units is followed through its trace and logged when it ends. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ai_shots.h:13` | ai_census.cpp, ai_shots.cpp |
| `UsercmdScope` | Around one usercmd (ClientThink_real's hook in ai_census.cpp): the 10 s lines, and what runs inside a usercmd is told apart from what runs in the game update. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ai_shots.h:31` | ai_census.cpp, ai_shots.cpp |
| `ShootScope` | cod3_debug_ai_accuracy: around 0x823ED9B8 (ActorCmd_Shoot / ShootAt; its hook is in ai_aim.cpp), what became of the shot command. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ai_shots.h:48` | ai_aim.cpp, ai_shots.cpp |
| `KeyboardWatch` | **no comment yet** | rex::ui::WindowInputListener |  | `COD_3_WAW_Setup-tool/recomp/src/game/button_prompts.cpp:355` | its own file |
| `NamedSlots` | **no comment yet** | rex::input::DeviceAssignment | KbmSlots | `COD_3_WAW_Setup-tool/recomp/src/game/button_prompts.cpp:659` | its own file |
| `FrameLatch` | An overlay element in one place (a crosshair, a countdown, the menu's preview): Note() where the game asks for it (its draw hook); Holds() where the overlay draws it: the latch is on, the game's ... |  | Note | `COD_3_WAW_Setup-tool/recomp/src/game/button_prompts.h:199` | button_prompts.cpp, hud_overlay.cpp |
| `BackgroundReader` | A thread for slow work such as reading and preparing files, so that it never happens on the thread that draws: the drawing thread asks for a piece of work, carries on, and picks the result up in a ... |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/camo/background_reader.h:21` | camo_reading_thread.h, arms_reader.h |
| `Bc7Bits` | A BC7 block's 128 bits, read from the lowest bit up. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/camo/block_decoder.cpp:13` | its own file |
| `BlockDecoder` | Turns block-compressed pixels (BC1, BC2, BC3, BC7) into plain RGBA8. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/camo/block_decoder.h:17` | block_decoder.cpp, picture_preparer.cpp |
| `ColourLine` | The two pixels of a block that lie furthest apart along the main direction of its colours. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/camo/block_encoder.cpp:15` | its own file |
| `EndColourFit` | The two end colours that fit a block best once each pixel's share of the second end is known (least squares). |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/camo/block_encoder.cpp:78` | its own file |
| `Bc1ColourBlock` | A BC1 colour block being built: two end colours of 5, 6 and 5 bits, the two colours between them, and the entry each pixel takes. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/camo/block_encoder.cpp:115` | its own file |
| `Mode6End` | One end colour of a BC7 mode 6 block: four channels of 7 bits that share one extra low bit. |  | Channel | `COD_3_WAW_Setup-tool/recomp/src/game/camo/block_encoder.cpp:163` | its own file |
| `Mode6Block` | A BC7 mode 6 block being built: one pair of end colours for the whole block and a 4-bit step for every pixel. |  | Channel, Mode6End | `COD_3_WAW_Setup-tool/recomp/src/game/camo/block_encoder.cpp:191` | its own file |
| `BlockEncoder` | Packs plain RGBA8 pixels into 4 x 4 blocks (BC1, BC2, BC3, BC7). |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/camo/block_encoder.h:16` | block_encoder.cpp, picture_preparer.cpp |
| `CamoChoices` | Which camo each player's guns wear (gun_choices.h has the text form). | GunChoices |  | `COD_3_WAW_Setup-tool/recomp/src/game/camo/camo_choices.h:10` | camo_choices.cpp, camo_index.h, camo_system.cpp and 2 more |
| `CamoFile` | One .c3camo file, checked. |  | CamoSpeeds | `COD_3_WAW_Setup-tool/recomp/src/game/camo/camo_file.h:34` | camo_file.cpp, camo_loader.cpp |
| `CamoFolder` | Where the camo files are: <game folder>/data/cod3/camos. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/camo/camo_folder.h:10` | camo_folder.cpp, ngl_camo.cpp |
| `CamoIndex` | The list of imported camos (or of imported arms, which are listed the same way), for the F2 menu: index.tsv in their folder, one a line, "id <tab> name". |  | CamoChoices, GunChoices | `COD_3_WAW_Setup-tool/recomp/src/game/camo/camo_index.h:25` | camo_index.cpp, camo_system.h, gloves_system.h |
| `CamoLayer` | One camo as it is drawn in one frame: its textures and how far each part of it has moved. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/camo/camo_layer.h:10` | camo_store.cpp, camo_store.h, camo_system.cpp and 5 more |
| `CamoLimits` | The largest things a .c3camo file may hold. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/camo/camo_limits.h:9` | camo_file.cpp, camo_loader.cpp |
| `PreparedCamo` | One camo ready for the drawing thread to turn into textures. |  | CamoMaps, CamoSpeeds, GpuPicture | `COD_3_WAW_Setup-tool/recomp/src/game/camo/camo_loader.h:20` | camo_loader.cpp, camo_reading_thread.cpp, camo_reading_thread.h and 2 more |
| `CamoLoader` | Reads one .c3camo file and prepares everything in it for the GPU. |  | PreparedCamo | `COD_3_WAW_Setup-tool/recomp/src/game/camo/camo_loader.h:31` | camo_loader.cpp, camo_reading_thread.cpp, arms_reader.cpp |
| `CamoMaps` | The maps of one camo, laid out the same way while they are pictures (PreparedCamo) and when they are the renderer's textures (LiveCamo). |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/camo/camo_maps.h:17` | camo_loader.h, camo_store.cpp, camo_store.h |
| `CamoMotion` | How a moving camo moves: its pattern slides over the gun, its glow slides behind the pattern in two copies, and a flip book shows one frame after another. |  | CamoSpeeds, Slide | `COD_3_WAW_Setup-tool/recomp/src/game/camo/camo_motion.h:13` | camo_motion.cpp, camo_store.cpp, camo_store.h |
| `CamoReadingThread` | The thread that reads camo files. |  | BackgroundReader | `COD_3_WAW_Setup-tool/recomp/src/game/camo/camo_reading_thread.h:22` | camo_reading_thread.cpp, camo_store.h |
| `CamoSpeeds` | How fast the parts of a moving camo move, as its file says. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/camo/camo_speeds.h:11` | camo_file.h, camo_loader.h, camo_motion.cpp and 1 more |
| `LiveCamo` | One camo as textures. |  | CamoLayer, CamoMaps, CamoMotion | `COD_3_WAW_Setup-tool/recomp/src/game/camo/camo_store.h:30` | camo_store.cpp, camo_system.cpp, gloves_system.cpp and 1 more |
| `CamoStore` | The camos that are textures right now, on the drawing thread. |  | CamoReadingThread, GpuPicture, LiveCamo, PreparedCamo, TextureMaker, Upload and 1 more | `COD_3_WAW_Setup-tool/recomp/src/game/camo/camo_store.h:61` | camo_store.cpp, camo_system.cpp, camo_system.h and 1 more |
| `Upload` | the camo being turned into textures, a few pictures a frame |  | LiveCamo, PreparedCamo | `COD_3_WAW_Setup-tool/recomp/src/game/camo/camo_store.h:84` | its own file |
| `CamoSystem` | Everything the game's camos need, as one object: which camo each gun wears, the camos loaded as textures, the list for the menu and the guns seen so far. |  | CamoChoices, CamoIndex, CamoLayer, CamoStore, GunChoices, List and 3 more | `COD_3_WAW_Setup-tool/recomp/src/game/camo/camo_system.h:35` | camo_system.cpp, ngl_camo.cpp |
| `Checksum` | The checksum a .c3camo file carries for its header and for its data (CRC-32, the one zip and PNG use). |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/camo/checksum.h:9` | camo_file.cpp, checksum.cpp, arms_file.cpp |
| `GpuPicture` | One camo map ready to become a texture: all its levels, down to 1 x 1, in the form the renderer takes. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/camo/gpu_picture.h:11` | camo_loader.cpp, camo_loader.h, camo_store.cpp and 6 more |
| `BlockSupport` | Which block formats the renderer on this machine takes as they are stored. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/camo/gpu_picture.h:29` | camo_store.cpp, picture_preparer.h, texture_maker.h and 2 more |
| `GunChoices` | What each player's guns wear (a camo), or what the player wears with each gun (a pair of arms). |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/camo/gun_choices.h:18` | camo_choices.h, camo_index.h, camo_system.h and 5 more |
| `PicturePreparer` | Turns one stored map into a GpuPicture, at full size. |  | GpuPicture | `COD_3_WAW_Setup-tool/recomp/src/game/camo/picture_preparer.h:27` | camo_loader.cpp, picture_preparer.cpp |
| `LevelMath` | Sizes of a picture's levels. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/camo/pixel_format.h:39` | block_decoder.cpp, block_encoder.cpp, camo_file.cpp and 2 more |
| `SeenGuns` | The guns drawn in first person this session, for the F2 menu's per-gun rows. |  | Note | `COD_3_WAW_Setup-tool/recomp/src/game/camo/seen_guns.h:13` | camo_system.h, seen_guns.cpp |
| `Slide` | A picture that slides, by real time. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/camo/slide.h:16` | camo_motion.h |
| `TextureMaker` | What the camo code needs from the renderer, and nothing more. |  | BlockSupport, GpuPicture | `COD_3_WAW_Setup-tool/recomp/src/game/camo/texture_maker.h:17` | camo_store.cpp, camo_store.h, camo_system.cpp and 4 more |
| `UploadPacer` | How much may be handed to the renderer in one frame. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/camo/upload_pacer.h:12` | camo_store.h |
| `WearLog` | Says in the log, once, that a player's gun wears a camo. |  | Note | `COD_3_WAW_Setup-tool/recomp/src/game/camo/wear_log.h:12` | camo_system.h, wear_log.cpp, gloves_system.h |
| `CheatWatch` | cod3 - "CHEATS USED" watermark. |  | Reasons | `COD_3_WAW_Setup-tool/recomp/src/game/cheat_watch.h:36` | cheat_guard.cpp, cheat_watch.cpp, engine.cpp and 2 more |
| `PlayerTurn` | While it lives, the client code works for one local player. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/client_look.cpp:80` | its own file |
| `FlagWhile` | Sets a flag while it lives, also when a game error leaves the game's code early. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/client_look.cpp:104` | its own file |
| `KeepUpReport` | How well the client game keeps up with the game (cod3_debug_client_look). |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/client_look.cpp:125` | its own file |
| `ClientLook` | Lets the client game look at the game between the updates of a long frame, so that no sound or effect is missed. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/client_look.h:21` | client_look.cpp, frame_step.cpp, server_step_mp.cpp and 1 more |
| `Frames` | How many of the console's frames have gone by, for steps that must be made whole: what is left over counts for the next picture. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/console_frame.h:30` | effects_clock.cpp, fmod_resampler.cpp |
| `ConsoleSingle` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/console_math.h:23` | 16_surface_corners.inc, world_pass_math.h |
| `ConsoleVector` | **no comment yet** |  | Operands | `COD_3_WAW_Setup-tool/recomp/src/game/console_math.h:36` | addmesh_native.cpp, blend_native.cpp, model_light.cpp and 4 more |
| `Operands` | as the SDK's functions take them |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/console_math.h:64` | its own file |
| `ConsoleLane` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/console_math.h:76` | 15_marks_and_world_lights.inc, 16_surface_corners.inc, world_pass_math.h |
| `ConsolePlaces` | cod3 - where the console's programs keep what native code still has to ask them for. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/console_places.h:14` | sampler_parameter.inc, surface_passes.cpp |
| `Rng` | The check: arguments of every kind, both ways |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/crt_math_native.cpp:1315` | its own file |
| `Rng` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/crt_native.cpp:723` | its own file |
| `Writer` | The output as it is made (in o->buf). |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/crt_printf_native.cpp:290` | its own file |
| `Rng` | The check: random formats, the game's code against the native version |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/crt_printf_native.cpp:771` | its own file |
| `Rng` | The check: random strings, the game's code against the native version |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/crt_strtol_native.cpp:386` | its own file |
| `CutsceneSkip` | cod3 - skipping cutscenes. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/cutscene_skip.h:83` | cod3_app.h, cutscene_skip.cpp, engine.cpp and 2 more |
| `EvidenceKeyHash` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/decomp_trace.cpp:207` | its own file |
| `Resolver` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/decomp_trace.cpp:358` | its own file |
| `MarkerDialog` | **no comment yet** | rex::ui::ImGuiDialog |  | `COD_3_WAW_Setup-tool/recomp/src/game/decomp_trace.cpp:659` | its own file |
| `MarkerKeyListener` | **no comment yet** | rex::ui::WindowInputListener | GameConsole | `COD_3_WAW_Setup-tool/recomp/src/game/decomp_trace.cpp:753` | its own file |
| `EffectsClock` | The effects' clock in the game's memory, kept exact here. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/effects_clock.cpp:43` | its own file |
| `RainSplashes` | The splashes of the rain on the ground. |  | Frames | `COD_3_WAW_Setup-tool/recomp/src/game/effects_clock.cpp:71` | its own file |
| `EffectsPicture` | The part of the game's picture that both belong to. |  | EffectsClock, RainSplashes | `COD_3_WAW_Setup-tool/recomp/src/game/effects_clock.cpp:100` | its own file |
| `Engine` | cod3 - bridge between host code (UI thread) and the game's Q3 engine (guest main thread). |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/engine.h:39` | cod3_app.cpp, cod3mp_app.cpp, aim_assist.cpp and 30 more |
| `FlickeringLight` | One of the game's moving lights that flickers. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/flickering_lights.cpp:37` | its own file |
| `LightList` | The game's list of moving lights. |  | FlickeringLight | `COD_3_WAW_Setup-tool/recomp/src/game/flickering_lights.cpp:66` | its own file |
| `FlickerSpeed` | Rolls the die for a picture's length instead of for a picture. |  | FlickeringLight, LightList | `COD_3_WAW_Setup-tool/recomp/src/game/flickering_lights.cpp:96` | its own file |
| `MixComparison` | One call laid out on the scratch block: made up at random, or copied from a call in play. |  | Random | `COD_3_WAW_Setup-tool/recomp/src/game/fmod_mix_check.h:19` | fmod_mix_check.cpp, fmod_mix_native.cpp |
| `ReadRanges` | Everything a call reads, to compare with what it writes. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/fmod_mix_connection.cpp:36` | its own file |
| `ConnectionReader` | Reads a call's arguments one by one, as the console code does, and picks its path. |  | ReadRanges | `COD_3_WAW_Setup-tool/recomp/src/game/fmod_mix_connection.cpp:58` | its own file |
| `Resampler` | A run over one call's frames. |  | Frames, ResampleCall | `COD_3_WAW_Setup-tool/recomp/src/game/fmod_resampler.cpp:83` | its own file |
| `ResampleCall` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/fmod_resampler.h:60` | fmod_resampler.cpp, fmod_resampler_check.cpp, fmod_resampler_check.h and 1 more |
| `ResampleComparison` | One call laid out on the scratch block: made up at random, or copied from a call in play. |  | Random, ResampleCall | `COD_3_WAW_Setup-tool/recomp/src/game/fmod_resampler_check.h:17` | fmod_resampler_check.cpp, fmod_resampler_native.cpp |
| `ViewReference` | The un-zoomed FOV a view is compared with while the game's CG_CalcFov works that view out. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/fov.h:113` | cgame_view_shape.cpp, fov.cpp |
| `FrameGate` | The gate between the game's thread and the native renderer's worker, in the middle of one frame. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/frame_gate.h:17` | 25_frame_limits_and_flicker.inc |
| `Timer` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/frame_rate.cpp:64` | its own file |
| `FrameRate` | Holds the frame rate limit and measures the frames. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/frame_rate.h:67` | cheat_watch.cpp, frame_rate.cpp, menu_video_rows.cpp and 7 more |
| `ClockReport` | Compares real time, the game's clock and the steps run (cod3_debug_game_clock). |  | FrameTime | `COD_3_WAW_Setup-tool/recomp/src/game/frame_step.cpp:67` | its own file |
| `GuestTable` | The recompiled functions by host address: guest address and the host function's start, for naming code without symbols (Windows) and adding the Xbox 360 address everywhere. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/function_profiler.cpp:449` | its own file |
| `ThreadRunWatch` | Whether a thread has run since the last look, so the sampler skips one that only waits. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/function_profiler.cpp:494` | its own file |
| `FunctionProfiler` | cod3 - the in-engine function profiler: which functions one thread spends its CPU time in, found by sampling, with no outside tools (owner, : "I want this to be in-engine"). |  | Busy | `COD_3_WAW_Setup-tool/recomp/src/game/function_profiler.h:60` | diagnostics.cpp, function_profiler.cpp, thread_profiler.cpp |
| `ConsoleRuleReport` | What the console's rule would have answered at the same moments. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/game_time.cpp:35` | its own file |
| `ArmJoint` | The joints of a pair of arms that an arms file knows, and their numbers in it: 18 on each side, the left arm's first. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/arm_joint.h:8` | arms_file.cpp, arms_model.h, arms_mover.cpp and 4 more |
| `ArmsChoices` | Which pair of arms each player wears, for every gun or for one gun alone (game/camo/gun_choices.h has the text form): "p1 *=viewmodel_usa_marine_arms_0123abcd; p1 ... | camo::GunChoices |  | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/arms_choices.h:11` | arms_choices.cpp, gloves_system.cpp, gloves_system.h and 1 more |
| `ByteWalk` | Walks through a file's bytes. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/arms_file.cpp:14` | its own file |
| `ArmsFileReading` | One file being read. |  | ArmJoint, ArmsLimits, ArmsModel, ByteWalk, Checksum, Vec3 | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/arms_file.cpp:53` | its own file |
| `ArmsFile` | Reads a .c3arms file, which the setup tool writes from the player's own games (c3w/converters/gloves/arms_file.py; docs/formats/camos_and_arms.md has the layout as a table). |  | ArmsModel | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/arms_file.h:16` | arms_file.cpp, arms_reader.cpp, arms_store.cpp |
| `ArmsLimits` | The largest things a .c3arms file may hold. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/arms_limits.h:10` | arms_file.cpp, arms_model.h, arms_mover.cpp and 2 more |
| `ArmsModel` | A pair of first-person arms, as an arms file holds it. |  | ArmJoint, Vec3 | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/arms_model.h:33` | arms_file.cpp, arms_file.h, arms_mover.cpp and 10 more |
| `ArmsMover` | Moves the corners of a pair of worn arms with the game's skeleton, once for every picture. |  | ArmsModel, ArmsRig, DrawnCorner, JointDriver, SpaceMap | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/arms_mover.h:19` | arms_mover.cpp, fitted_arms.cpp, fitted_arms.h and 1 more |
| `ArmsReader` | Reads arms files on a thread of its own, so that the thread that draws never waits for a disk. |  | BackgroundReader | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/arms_reader.h:21` | arms_reader.cpp, arms_store.h |
| `ArmsRig` | How the game's skeleton moves a pair of worn arms: a driver for every joint of the arms. |  | ArmsModel, GameSkeleton, HandFit, WornArm | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/arms_rig.h:25` | arms_mover.cpp, arms_mover.h, arms_rig.cpp and 1 more |
| `LiveArms` | **no comment yet** |  | ArmsModel, FittedArms | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/arms_store.h:22` | arms_store.cpp, gloves_system.cpp, gloves_system.h |
| `ArmsStore` | The pairs of arms that are in memory right now, on the drawing thread. |  | ArmsReader, LiveArms, MeshMaker | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/arms_store.h:37` | arms_store.cpp, gloves_system.h |
| `DrawnCorner` | One corner of the arms as the renderer draws it: ngl_vk's mesh corner, float for float (NGL_VK_CORNER_FLOATS; the game's door to the gloves checks that the two stay the same). |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/drawn_corner.h:9` | arms_mover.cpp, arms_mover.h, arms_store.cpp and 5 more |
| `FittedArms` | One pair of worn arms laid on each of the game's skeletons it has met: the campaign has one, and in split screen every player's soldier has a skeleton of its own. |  | ArmsModel, ArmsMover, GameArms | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/fitted_arms.h:17` | arms_store.h, fitted_arms.cpp |
| `FrontSide` | Which way round the front of the arms winds on the screen, so that their back can be left out. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/front_side.h:8` | front_side.cpp, ngl_gloves.cpp |
| `GameArmFinder` | Finds the two arms in the skeleton of the game's own arms. |  | GameSkeleton | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/game_arm_finder.h:25` | arms_rig.cpp, game_arm_finder.cpp |
| `GameArms` | The game's own first-person arms, as they are drawn right now. |  | SpaceMap | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/game_arms.h:21` | fitted_arms.cpp, fitted_arms.h, gloves_system.cpp and 4 more |
| `GameSkeleton` | The skeleton that moves the game's own arms, at rest. |  | Vec3 | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/game_skeleton.h:18` | arms_rig.cpp, arms_rig.h, fitted_arms.cpp and 4 more |
| `GlovesSystem` | Everything the game's gloves need, as one object: which pair of arms each player wears with each gun, the pairs and their pictures in memory, the list for the menu. |  | ArmsChoices, ArmsStore, CamoIndex, CamoStore, DrawnCorner, GameArms and 9 more | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/gloves_system.h:64` | gloves_system.cpp, ngl_gloves.cpp |
| `HandFit` | Lays one hand of the worn arms on one hand of the game's skeleton at rest. |  | Finger, GameSkeleton, SpaceMap, Turn, Vec3, WornArm | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/hand_fit.h:21` | arms_rig.cpp, arms_rig.h, hand_fit.cpp |
| `Finger` | One finger of the game with the worn fingers it moves: one, or several where the game's hand has fewer fingers. |  | Vec3 | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/hand_fit.h:38` | hand_fit.cpp |
| `JointDriver` | What moves the corners that hang on one joint of the worn arms: a bone of the game, once the joint's part of the arms has been laid on the game's skeleton at rest. |  | SpaceMap, Turn, Vec3 | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/joint_driver.h:15` | arms_mover.cpp, arms_mover.h, arms_rig.cpp and 1 more |
| `JointPairing` | Which bone of a game's finger is which joint of a worn finger. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/joint_pairing.h:17` | hand_fit.cpp, joint_pairing.cpp |
| `KnownArms` | Which of the game's models are its first-person arms. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/known_arms.h:14` | gloves_system.h |
| `MeshMaker` | What the glove classes need from the renderer for shapes, and nothing more (game/camo/texture_maker.h is the same for pictures). |  | DrawnCorner, FrameCorners | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/mesh_maker.h:12` | arms_store.cpp, arms_store.h, gloves_system.cpp and 2 more |
| `Palm` | How a palm lies: where the wrist is, which way the hand points, and which way its fingers stand side by side. |  | Turn, Vec3 | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/palm.h:11` | hand_fit.cpp |
| `SpaceMap` | A map from one space into another, as the game keeps its bones' poses: it can turn, stretch and move. |  | Vec3 | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/space_map.h:10` | arms_mover.cpp, arms_mover.h, game_arms.h and 6 more |
| `Turn` | A rotation. |  | Vec3 | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/turn.h:9` | arms_rig.cpp, hand_fit.cpp, hand_fit.h and 7 more |
| `Vec3` | A place or a direction in space. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/vec3.h:9` | arms_file.cpp, arms_model.h, arms_mover.cpp and 17 more |
| `WornArm` | One arm of the pair the player wears, by its joints. |  | ArmsModel, Vec3 | `COD_3_WAW_Setup-tool/recomp/src/game/gloves/worn_arm.h:19` | arms_rig.cpp, arms_rig.h, hand_fit.cpp and 2 more |
| `RegisterReader` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/gpu_wait.cpp:86` | its own file |
| `Plan` | **no comment yet** |  | NativeGrassCache, Slot | `COD_3_WAW_Setup-tool/recomp/src/game/grass_native.cpp:242` | its own file |
| `Call` | Calling guest functions A Call runs on its own copy of the PPC register file (only r1/r13/fpscr are inherited from the caller), so it never disturbs the state of the hook that issues it. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/guest.h:88` | button_prompts.cpp, client_look.cpp, coronas.cpp and 58 more |
| `Pages` | Guest pages known readable during one check (the heap's lock is held, and the heap only gives memory back under it). |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/heap_check.cpp:200` | its own file |
| `Checker` | **no comment yet** |  | Pages | `COD_3_WAW_Setup-tool/recomp/src/game/heap_check.cpp:237` | its own file |
| `HeapLock` | The heap's own lock, held while a check reads it (unless the heap or the call says the heap isn't serialized, as its own functions decide). |  | Call | `COD_3_WAW_Setup-tool/recomp/src/game/heap_check.cpp:348` | its own file |
| `Rect` | geometry |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/hud_area.h:100` | button_prompts.cpp, hud_area.cpp, 23_shadows_and_painter.inc and 1 more |
| `Area` | One view's HUD area for this frame: what the 2D hooks map with. |  | Rect | `COD_3_WAW_Setup-tool/recomp/src/game/hud_area.h:141` | hud_area.cpp, model_user.cpp, model_user.h and 2 more |
| `WorldScope` | While a cgame function that places items on the world runs (its hooks: cgame_view_shape / ultrawide), the items it draws are world-placed (Area::MapWorldX). |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/hud_area.h:196` | hud_area.cpp, ultrawide.cpp, hud_overlay.cpp |
| `TextItemScope` | While a text made of several strings is drawn (a prompt's words with a button between them, the lines of a wrapped hint): the box around all of it, in the units the game laid it out in. |  | Rect | `COD_3_WAW_Setup-tool/recomp/src/game/hud_area.h:209` | button_prompts.cpp, hud_area.cpp |
| `Listener` | **no comment yet** | rex::ui::WindowInputListener, rex::ui::WindowListener | Engine, GameConsole | `COD_3_WAW_Setup-tool/recomp/src/game/keybinds/binds.cpp:670` | its own file |
| `PlayerButtons` | cod3mp keeps the buttons of each local client apart and copies the client's set into the game's kbuttons around its pad poll and its frame. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/keybinds/binds.cpp:1546` | its own file |
| `KbmSlots` | The SDK's SlotAssignment (controller N plays as player N, input_player_order), with the keyboard and mouse (the synthetic device of family kKeyboardMouse) moved from user 0 to KbmPad()'s user, at ... |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/keybinds/binds.h:123` | button_prompts.cpp, binds.cpp |
| `Player` | per player (game main thread) |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/keybinds/pad_binds.cpp:101` | its own file |
| `DeadZoneSwap` | For one call of the dead zone function (the hooks at the end of this file). |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/keybinds/pad_binds.cpp:402` | its own file |
| `ButtonBinds` | One button's actions, in order; Action::kCount = empty. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/keybinds/pad_model.h:70` | its own file |
| `VehicleReads` | Remembers a vehicle's reads of its controls, by the game's clock. |  | Note | `COD_3_WAW_Setup-tool/recomp/src/game/keybinds/vehicle_reads.h:19` | binds.cpp |
| `AreaAssets` | Says whether an asset was loaded with one area of the level, from the game's own books. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/level_areas/area_assets.h:13` | area_assets.cpp, model_copies.cpp, model_copies.h and 3 more |
| `LoadedAreas` | Which areas of the level are loaded, from the records of the game's own loader. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/level_areas/loaded_areas.h:12` | loaded_areas.cpp, model_copies.cpp, model_user.cpp and 1 more |
| `ModelCopies` | Finds copies of the models of an area that goes, in the areas that stay. |  | AreaAssets | `COD_3_WAW_Setup-tool/recomp/src/game/level_areas/model_copies.h:23` | model_copies.cpp, model_user.cpp, model_user.h and 2 more |
| `ModelUser` | One thing in the level, and every place where it keeps the address of a model. |  | Area, AreaAssets, ModelCopies | `COD_3_WAW_Setup-tool/recomp/src/game/level_areas/model_user.h:19` | model_user.cpp, unloaded_area_models.cpp, unloaded_area_models.h |
| `UnloadedAreaModels` | Sees to it that nothing that stays in the level uses the models of one area any more, before the game frees them. |  | AreaAssets, ModelCopies, ModelUser | `COD_3_WAW_Setup-tool/recomp/src/game/level_areas/unloaded_area_models.h:26` | unloaded_area_models.cpp |
| `Profile` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/machine_profile.h:31` | machine_profile.cpp, movesync.cpp, movesync.h and 1 more |
| `ThreadBudget` | What the plan (dev/agents/hw-scaling/PLAN.md section 5) would give each kind of work on this machine. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/machine_profile.h:67` | machine_profile.cpp |
| `MaterialValues` | View: U32(address), big-endian guest memory (cod3::modellight::GuestView) |  | View | `COD_3_WAW_Setup-tool/recomp/src/game/material_values.h:24` | ngl_census.cpp, 08_sun_and_model_lights.inc |
| `MenuBlur` | Hands the blur behind open menus from the main thread to the render job, one list at a time, and draws it there. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/menu_blur.h:24` | menu_blur.cpp, ngl_census.cpp |
| `MenuBlurWatch` | Counts the frames in which an open menu lost the blur behind it, for each player. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/menu_blur_watch.h:21` | 24_menu_blur_vulkan_start_post_effects.inc |
| `HoldRows` | The Options pages' rows SPRINT BUTTON, USE ON CONTROLLER and USE ON KEYBOARD, for the player whose page it is. |  | Note | `COD_3_WAW_Setup-tool/recomp/src/game/menu_hold_rows.h:15` | menu_hold_rows.cpp, menu_port_rows.cpp |
| `DrawMemory` | DrawMemory: the generated code's memory macros (model_draw.inc calls these in place of REX_LOAD_* / REX_STORE_ and the REX_RAW_ADDR loads and stores) |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/model_draw.cpp:63` | its own file |
| `FloatMode` | The host's float mode for the duration of one Compute: vector steps with flushing, scalar steps without, as the generated code runs them; the caller's mode (including its rounding) comes back at ... |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/model_light.cpp:49` | its own file |
| `GuestView` | Read-only access to guest memory (big-endian). |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/model_light.h:83` | its own file |
| `Block` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/model_light.h:159` | crt_native.cpp, crt_printf_native.cpp, model_light.cpp and 6 more |
| `FilterCore` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/mouse_filter_core.h:43` | mouse_filter.cpp |
| `MouseLook` | cod3 - raw mouse aim with World at War style sensitivity. |  | MotionQueue | `COD_3_WAW_Setup-tool/recomp/src/game/mouse_look.h:26` | cod3_app.cpp, cod3mp_app.cpp, fov.cpp and 9 more |
| `EventClock` | SDL's event timestamps as one clock, SDL's tick clock (SDL_GetTicksNS, nanoseconds since SDL started): - Windows (raw input: each read's reports spread over its time, SDL_windowsevents.c) and ... |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/mouse_look.h:106` | mouse_look.cpp |
| `Tracer` | The game's player trace (the player's box, clip mask and entity). |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/movement/mantle.h:38` | mantle.cpp, tracer_native.cpp |
| `Mantles` | **no comment yet** |  | Tracer | `COD_3_WAW_Setup-tool/recomp/src/game/movement/mantle.h:59` | mantle.cpp |
| `Program` | cod3 - the movement code's view of one game program (campaign or multiplayer). |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/movement/program.h:101` | hooks_mp.cpp, hooks_sp.cpp, program_current.h and 11 more |
| `MoveRules` | What one player's movement follows now. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/movement/rules.h:85` | hooks_mp.cpp, hooks_sp.cpp, rules.cpp and 2 more |
| `SprintRestart` | CoD4 sprint: once the stamina runs out, the sprint button has to be let go before the next sprint, so holding it doesn't start a short sprint each time a quarter of the stamina has come back (the ... |  | MoveRules | `COD_3_WAW_Setup-tool/recomp/src/game/movement/rules.h:155` | hooks_sp.cpp, rules.cpp |
| `PlayerPreferences` | **no comment yet** |  | Slot | `COD_3_WAW_Setup-tool/recomp/src/game/movement/rules.h:182` | hooks_sp.cpp, rules.cpp |
| `SprintChoice` | What each player picked for the sprint button: hold only, or tap or hold. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/movement/sprint_choice.h:15` | menu_hold_rows.cpp, settings.cpp, sprint_choice.cpp and 4 more |
| `SprintInput` | cod3 - what the campaign's sprint, hold breath and binoculars buttons mean at each press. |  | PlayerView | `COD_3_WAW_Setup-tool/recomp/src/game/movement/sprint_input.h:28` | sprint_input.cpp, sprint_sp.cpp |
| `SprintLatch` | Turns a tap of one player's sprint button into a sprint that lasts until they stop, aim, fire or tap again. |  | PlayerView | `COD_3_WAW_Setup-tool/recomp/src/game/movement/sprint_latch.h:43` | sprint_latch.cpp, sprint_log.cpp, sprint_log.h and 2 more |
| `SprintLog` | Writes each change of a player's sprint to the log, for tests (cod3_debug_sprint). |  | Note, PlayerView, SprintChoice, SprintLatch | `COD_3_WAW_Setup-tool/recomp/src/game/movement/sprint_log.h:13` | sprint_log.cpp, sprint_mp.cpp, sprint_sp.cpp and 2 more |
| `SplitScreenSprint` | Multiplayer: gives each split-screen player a sprint button of their own. |  | PlayerView, SprintLog, TapSprint | `COD_3_WAW_Setup-tool/recomp/src/game/movement/sprint_mp.cpp:31` | its own file |
| `CampaignSprint` | The campaign: the one player's sprint button. |  | Call, PlayerView, SprintInput, SprintLog, TapSprint | `COD_3_WAW_Setup-tool/recomp/src/game/movement/sprint_sp.cpp:33` | its own file |
| `CharactersLeftOut` | For its lifetime, the pmove_t's tracemask without the `characters` bits it had; afterwards exactly those bits are set again (anything else the call did to the mask stays). |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/movement/stuck_fix.h:54` | hooks_sp.cpp |
| `TapSprint` | Carries out one player's taps on the game's own sprint button. |  | PlayerView, Program, SprintLatch, SprintLog | `COD_3_WAW_Setup-tool/recomp/src/game/movement/tap_sprint.h:19` | sprint_mp.cpp, sprint_sp.cpp, tap_sprint.cpp |
| `LocalPlayersInSession` | The session this PC is in and its players' places there, read from the game's memory as the game lays them out. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/mp/local_players_in_session.h:16` | round_start_mp.cpp, test_late_session_mp.cpp |
| `TurnReport` | The turn rate while turning, for the tests (cod3mp_debug_stick_turn). |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/mp/long_frame_input_mp.cpp:47` | its own file |
| `ModeClock` | **no comment yet** |  | FrameTime, RealPaceClock | `COD_3_WAW_Setup-tool/recomp/src/game/mp/mode_clock_mp.h:11` | frame_step.cpp, mode_clock_mp.cpp |
| `FirstPersonGun` | What the game keeps about the gun in one local player's hands. |  | LocalPlayers | `COD_3_WAW_Setup-tool/recomp/src/game/mp/new_gun_start_mp.cpp:38` | its own file |
| `PacketPart` | One part of a received packet, read from front to back and never past its end. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/mp/packet_sizes.h:18` | packet_sizes_mp.cpp |
| `PacketSize` | Says whether a packet holds the protected part it names. |  | PacketPart | `COD_3_WAW_Setup-tool/recomp/src/game/mp/packet_sizes.h:54` | packet_sizes_mp.cpp |
| `DataPieceSizes` | Says whether a data piece holds the bytes it names. |  | PacketPart | `COD_3_WAW_Setup-tool/recomp/src/game/mp/packet_sizes.h:63` | packet_sizes_mp.cpp |
| `DataPieceArguments` | What the game hands its reader of a data piece: the packet's two parts in its memory, and how far each was read. |  | DataPieceSizes, PacketPart | `COD_3_WAW_Setup-tool/recomp/src/game/mp/packet_sizes_mp.cpp:21` | its own file |
| `RefusedPackets` | Tells in the log about the first refused packets only, so that many of them can't fill it. |  | Note | `COD_3_WAW_Setup-tool/recomp/src/game/mp/packet_sizes_mp.cpp:38` | its own file |
| `PlayerPlaces` | Says whether a number names one of the game's places for players. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/mp/player_places.h:12` | player_places_mp.cpp |
| `PeerSlot` | One of the session's 24 peer slots, as the game lays it out. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/mp/refill_alive_mp.cpp:60` | its own file |
| `RunningAnimation` | The game's note of the animation a gun is running. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/mp/running_gun_animation_mp.cpp:42` | its own file |
| `OwnRecords` | The records of the players after the first, in the game's memory. |  | RunningAnimation | `COD_3_WAW_Setup-tool/recomp/src/game/mp/running_gun_animation_mp.cpp:55` | its own file |
| `CurrentPlayersTurn` | While it lives, the game's record holds the animation of the player the game works for now. |  | LocalPlayers, OwnRecords, RunningAnimation | `COD_3_WAW_Setup-tool/recomp/src/game/mp/running_gun_animation_mp.cpp:79` | its own file |
| `WaitingGunLog` | For tests: tells when a player's gun has to wait before it can stand idle, and when the wait is over. |  | Note | `COD_3_WAW_Setup-tool/recomp/src/game/mp/running_gun_animation_mp.cpp:129` | its own file |
| `SceneListInUse` | While it lives, the game adds lights to the scene's own list. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/mp/split_screen_lights.cpp:44` | its own file |
| `SplitScreenLights` | Gives every player's view the short lights that it can see, not only the first player's. |  | View | `COD_3_WAW_Setup-tool/recomp/src/game/mp/split_screen_lights.h:20` | fx_timing.cpp, split_screen_lights.cpp |
| `LateSession` | **no comment yet** |  | LocalPlayersInSession | `COD_3_WAW_Setup-tool/recomp/src/game/mp/test_late_session_mp.cpp:36` | its own file |
| `PlayerView` | What one frame shows of a local player, read from the game's memory. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/mp/test_team_gate_mp.h:29` | sprint_input.cpp, sprint_input.h, sprint_latch.cpp and 8 more |
| `AfterFailure` | What happens to the players after a failure (cod3_test_team_gate_follow seconds, 0: the run ends at once). |  | PlayerView | `COD_3_WAW_Setup-tool/recomp/src/game/mp/test_team_gate_mp.h:44` | test_team_gate_mp.cpp |
| `TeamGate` | **no comment yet** |  | AfterFailure, PlayerView | `COD_3_WAW_Setup-tool/recomp/src/game/mp/test_team_gate_mp.h:63` | test_autojoin_mp.cpp, test_team_gate_mp.cpp |
| `RadioPlacedDuringCall` | For the length of one call: when the fix is on and the byte is clear, it reads as set; afterwards it is clear again (unless something in the call changed it, which nothing in these three functions ... |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/mp/title_update_hq_mp.cpp:52` | its own file |
| `FlashLight` | The one-frame light of a flash effect, in the game's light list. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/muzzle_light.cpp:64` | its own file |
| `FlashHold` | The flash effects held past their one frame. |  | FlashLight | `COD_3_WAW_Setup-tool/recomp/src/game/muzzle_light.cpp:128` | its own file |
| `Record` | One captured call: registers at construction, Add() the read set, written when it goes out of scope. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/native_capture.h:37` | its own file |
| `ScratchBlock` | The scratch block, while the object lives. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/native_check.h:29` | fmod_mix_native.cpp, fmod_resampler_native.cpp, native_check.cpp |
| `NativeVersion` | One native version: whether it may run, and which of its calls are compared. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/native_check.h:52` | fmod_mix_native.cpp, fmod_resampler_native.cpp, native_check.cpp |
| `StartUpCheck` | One file's start-up comparisons. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/native_check.h:91` | fmod_mix_native.cpp, fmod_resampler_native.cpp, native_check.cpp |
| `KeepFloatState` | The rounding and flush state a comparison starts from, put back when it ends. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/native_check.h:105` | fmod_mix_native.cpp, fmod_resampler_native.cpp, native_check.cpp |
| `Random` | Random numbers for made-up calls, the same ones in every run. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/native_check.h:122` | fmod_mix_check.cpp, fmod_mix_check.h, fmod_mix_native.cpp and 4 more |
| `NativeOutput` | The native version's own copy of an output on the scratch block, taken before either version runs. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/native_check.h:143` | fmod_mix_check.cpp, fmod_resampler_check.cpp, native_check.cpp |
| `ReportTimer` | Says when a report is due: a minute after the first call, then every ten minutes. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/native_check.h:159` | fmod_mix_native.cpp, fmod_resampler_native.cpp, native_check.cpp |
| `Reader` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/native_memory.cpp:255` | its own file |
| `KeyHash` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/native_memory_shadow.cpp:165` | its own file |
| `CurrentArenaSwap` | The game's current arena set to another for the length of one call into the game's allocator, and put back however that call is left. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/native_memory_shadow.cpp:771` | its own file |
| `InsideAllocator` | This thread is inside the game's allocator on the hooks' behalf (t_depth), for the length of one call. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/native_memory_shadow.cpp:786` | its own file |
| `FilmLayer` | Draws the film over the game's picture (behind every other ImGui window), letterboxed, with the game's own text lines of the film screens drawn again over it. | rex::ui::ImGuiDialog |  | `COD_3_WAW_Setup-tool/recomp/src/game/native_movies.h:50` | cod3_app.cpp, cod3_app.h, native_movies.cpp |
| `FrameTimer` | Real time from one frame to the next. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_camo.cpp:58` | its own file |
| `Camos` | Everything the camos keep, made the first time it is asked for and kept until the program ends. |  | CamoFolder, CamoSystem, FrameTimer, RendererTextures | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_camo.cpp:75` | its own file |
| `Gloves` | Everything the gloves keep, made the first time it is asked for and kept until the program ends. |  | GlovesSystem, RendererMeshes, RendererTextures | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_gloves.cpp:41` | its own file |
| `WornDraw` | Turns one surface of the worn arms into a draw that stands where the game's surface would have stood. |  | FrontSide | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_gloves.cpp:72` | its own file |
| `RendererMeshes` | **no comment yet** | gloves::MeshMaker | DrawnCorner, FrameCorners | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_renderer_meshes.h:11` | ngl_gloves.cpp, ngl_renderer_meshes.cpp |
| `RendererTextures` | **no comment yet** | camo::TextureMaker | BlockSupport, GpuPicture | `COD_3_WAW_Setup-tool/recomp/src/game/ngl_renderer_textures.h:12` | ngl_camo.cpp, ngl_gloves.cpp, ngl_renderer_textures.cpp |
| `PackageStack` | One stack as the game's code uses it: packages from +0, how many are on it at +0x200. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/package_stack_per_thread.cpp:49` | its own file |
| `StacksByThread` | The stacks of the fix: one for each thread that has asked a package manager for one. |  | PackageStack | `COD_3_WAW_Setup-tool/recomp/src/game/package_stack_per_thread.cpp:58` | its own file |
| `SlowGameStacks` | For tests: the game's own six stacks, given out as the game does, but with the moment between "it is empty" and "it is mine" drawn out until the owner uses the stack again; and telling of every ... |  | PackageStack | `COD_3_WAW_Setup-tool/recomp/src/game/package_stack_per_thread.cpp:81` | its own file |
| `FillHooks` | The fill's calls the port doesn't transcribe |  | Block, PassMemory | `COD_3_WAW_Setup-tool/recomp/src/game/pass_values.cpp:273` | its own file |
| `PassMemory` | The fill's memory: the bytes written by the call, in 16-byte lines, by a small open-addressed table. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/pass_values.h:85` | pass_values.cpp |
| `MenuInput` | UI thread: the window's mouse and keyboard while a menu is up. | rex::ui::WindowInputListener |  | `COD_3_WAW_Setup-tool/recomp/src/game/pc_menu.cpp:355` | its own file |
| `Box` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/pc_menu.cpp:548` | its own file |
| `PerfMonitor` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/perf_stats.h:66` | perf_stats.cpp, hud_overlay.cpp |
| `PictureQueue` | The order and the bookkeeping, without a thread or a clock of its own. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/picture_queue.h:33` | 23b_picture_queue.inc, picture_queue.cpp, window_pictures.h |
| `PicturePainter` | Shows a PictureQueue's pictures on a thread of its own, each at its time. |  | PictureQueue | `COD_3_WAW_Setup-tool/recomp/src/game/picture_queue.h:79` | 23b_picture_queue.inc, picture_queue.cpp, window_pictures.cpp and 1 more |
| `OldFilmScope` | Clears the thread's marks when the end of the scene returns. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/post_effects.cpp:302` | its own file |
| `SceneViewScope` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/post_effects.cpp:576` | its own file |
| `StringPlacement` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/prompt_placement.h:25` | button_prompts.cpp, button_prompts.h, ultrawide.cpp |
| `BenchPhase` | What one phase of a kind measured. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/qte_actions.cpp:1989` | its own file |
| `Bench` | **no comment yet** |  | BenchPhase | `COD_3_WAW_Setup-tool/recomp/src/game/qte_actions.cpp:2039` | its own file |
| `RowboatModel` | The receiver's state machine, one game frame at a time (game scale, y up). |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/qte_math.h:83` | qte_actions.cpp |
| `FrameRateMeter` | Frames a second from the game's frame times: the average of the last 32. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/qte_math.h:216` | qte_actions.cpp |
| `SwirlMeter` | Swirl progress, as the game measures it (for the demo and the test) Each frame the sampler compares the stick's direction with the last one: (1 - cos dθ), signed by the turning direction ... |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/qte_math.h:247` | its own file |
| `ToggleMeter` | Toggle rate, as the game measures it (for the demo and the test) Flips are counted in 1 s windows (up to five kept); the rate is the flips over the windows' time (at least 1 s) times the action's ... |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/qte_math.h:296` | qte_actions.cpp |
| `LodFade` | The fade between two levels of detail of one drawn thing in one view. |  | Note | `COD_3_WAW_Setup-tool/recomp/src/game/render_fade.h:38` | its own file |
| `Ease` | A value eased toward the game's by real time. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/render_fade.h:98` | its own file |
| `Ease3` | Three components eased together (a place or a color), one cut test for the whole vector. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/render_fade.h:121` | its own file |
| `LevelMorph` | A tessellation or patch level drawn between two whole levels: the drawn level moves toward the game's at a fixed rate (levels per second), so a change of one level takes 1000 / rate ms at any ... |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/render_fade.h:146` | 21_water_and_primitive_census.inc |
| `SwapEase` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/render_fade.h:196` | 21_water_and_primitive_census.inc |
| `ViewSlots` | Which views were in the last picture, and where: a view (the caller's index, 0..kViews-1, by its player's part of the screen) is fresh when it was not in the last picture or its part changed (a ... |  | Note, Slot | `COD_3_WAW_Setup-tool/recomp/src/game/render_fade.h:284` | 21_water_and_primitive_census.inc |
| `ViewCut` | A cut in one view: its eye moved farther than cut_units between two drawn frames (a teleport, a camera cut, a respawn; server_step's kMaxSmoothedMove, 128 units, is the same bound for one update), ... |  | Note | `COD_3_WAW_Setup-tool/recomp/src/game/render_fade.h:335` | 21_water_and_primitive_census.inc |
| `FrameMap` | A fixed-size table, key -> value, by open addressing: made once (Init), then no allocation. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/render_fade.h:353` | 21_water_and_primitive_census.inc |
| `LightTracks` | Piece 2: the point lights of one view (place 0-2, 1 / range 3, color 4-6, 7 as given, ngl_vk's point_light), each followed from frame to frame. |  | SwapEase | `COD_3_WAW_Setup-tool/recomp/src/game/render_fade.h:432` | 21_water_and_primitive_census.inc |
| `LodCrossfade` | Piece 1: the level-of-detail crossfade of one view. |  | FrameMap, LodFade, Node, Note | `COD_3_WAW_Setup-tool/recomp/src/game/render_fade.h:510` | 21_water_and_primitive_census.inc |
| `RenderJob` | Runs the job's end notice, waits for the job safely, and measures both. |  | Busy | `COD_3_WAW_Setup-tool/recomp/src/game/render_job.h:22` | d3d_bypass.cpp, ngl_census.cpp, render_job.cpp and 1 more |
| `Busy` | While one lives, this thread runs the job or waits for it. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/render_job.h:54` | function_profiler.cpp, function_profiler.h, render_job.cpp and 1 more |
| `RenderLock` | How often this thread has taken the game's render lock and not given it back (campaign 0x8213D0C0 and 0x8213D120, cod3mp 0x82156148 and 0x821561A8). |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/render_job.h:81` | ngl_census.cpp, render_job.cpp |
| `RegisterReader` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/render_job_timing.cpp:68` | its own file |
| `RenderPlan` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/render_resolution.h:78` | cod3_app.cpp, cod3mp_app.cpp, diagnostics.cpp and 7 more |
| `SceneTime` | Where the scene's time is right now: the game's time for the frame, and how much has gone by since. |  | FrameTime | `COD_3_WAW_Setup-tool/recomp/src/game/scene_time.h:16` | sound_start.cpp, sound_sync_log.cpp, sound_sync_log.h |
| `ScriptFiber` | cod3 - host fibers for the game's script threads. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/script_fiber.h:17` | script_fiber.cpp, script_threads.cpp |
| `Voice` | One of the sound library's fixed number of voices, read from the game's memory. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/sound_library.h:19` | sound_start.cpp, sound_sync_log.cpp |
| `Sound` | One sound the game wants to be heard, read from the sound library's memory. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/sound_library.h:80` | sound_start.cpp, cod3_menukit.cpp |
| `Channel` | FMOD's own functions for a channel. |  | Call | `COD_3_WAW_Setup-tool/recomp/src/game/sound_library.h:132` | block_encoder.cpp, sound_start.cpp, sound_sync_log.cpp |
| `SoundMixer` | Mixes as many blocks as are due by real time, with the library's own code. |  | Call, MixerPace, SoundPaceLog | `COD_3_WAW_Setup-tool/recomp/src/game/sound_mixer.cpp:80` | its own file |
| `SoundPaceLog` | Logs once a second whether the mixer keeps up with the sound output. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/sound_pace_log.h:18` | sound_mixer.cpp, sound_pace_log.cpp |
| `SoundStart` | Starts every sound in the frame that asks for it: it runs the sound library's update at the end of the frame, as often as the frame's new sounds need, where the original takes one step a frame. |  | Call, Channel, FrameRate, FrameTime, SceneTime, Sound and 2 more | `COD_3_WAW_Setup-tool/recomp/src/game/sound_start.cpp:75` | its own file |
| `SoundSyncLog` | Logs how far each playing sound is from its scene. |  | SceneTime | `COD_3_WAW_Setup-tool/recomp/src/game/sound_sync_log.h:18` | sound_start.cpp, sound_sync_log.cpp |
| `FullDetail` | Says whether what the console left out for two or more players is shown. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/split_screen/full_detail.h:16` | its own file |
| `PlayerSet` | Some of the players on this screen. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/split_screen/gun_effect_views.h:23` | gun_effect_views.cpp |
| `GunEffectViews` | Makes a shot's flash and smoke for the shooter and for the others, and shows each set only to its own players. |  | PlayerSet | `COD_3_WAW_Setup-tool/recomp/src/game/split_screen/gun_effect_views.h:37` | gun_effect_views.cpp |
| `LocalPlayers` | Which of the players on this screen the game works for now, and which of them a soldier in the world is. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/split_screen/local_players.h:16` | unloaded_area_models.cpp, new_gun_start_mp.cpp, running_gun_animation_mp.cpp and 10 more |
| `OwnValue` | A value the game remembers from picture to picture, kept apart for each player on this screen. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/split_screen/own_value.h:30` | own_value.cpp, view_values.cpp, vehicle_camera.cpp |
| `FallTest` | Puts the asked player above the level, on the game's own thread. |  | Engine, PlayerMover | `COD_3_WAW_Setup-tool/recomp/src/game/split_screen/test_fall.cpp:29` | its own file |
| `FallSetting` | Connects the setting to the test when the program starts. |  | FallTest | `COD_3_WAW_Setup-tool/recomp/src/game/split_screen/test_fall.cpp:63` | its own file |
| `MeetingTest` | Brings the players together, on the game's own thread. |  | Engine, LocalPlayers, PlayerMover | `COD_3_WAW_Setup-tool/recomp/src/game/split_screen/test_meeting.cpp:36` | its own file |
| `MeetingSetting` | Connects the setting to the test when the program starts. |  | MeetingTest | `COD_3_WAW_Setup-tool/recomp/src/game/split_screen/test_meeting.cpp:104` | its own file |
| `TracerCount` | Counts the bullet tracers the game makes and draws, for the log. |  | ViewTime | `COD_3_WAW_Setup-tool/recomp/src/game/split_screen/tracer_count.h:19` | tracer_count.cpp, view_values.cpp |
| `TracerViews` | Has the tracers of the players' bullets made, and leaves them out of the shooter's own view. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/split_screen/tracer_views.h:21` | tracer_count.cpp, tracer_views.cpp |
| `UprightPicture` | A picture whose sides run along the screen's sides, with its corners in either of the game's two orders. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/split_screen/upright_picture.h:20` | 24_menu_blur_vulkan_start_post_effects.inc |
| `ViewClockWatch` | Checks that all views of one picture show the same moment of the game, for the log. |  | ViewTime | `COD_3_WAW_Setup-tool/recomp/src/game/split_screen/view_clock_watch.h:15` | view_clock_watch.cpp, view_values.cpp |
| `ViewOwners` | Which of the players on this screen each quarter of the picture belongs to. |  | LocalPlayers | `COD_3_WAW_Setup-tool/recomp/src/game/split_screen/view_owners.h:20` | 12_depth_order_and_draw_distance.inc, 21_water_and_primitive_census.inc, 26_frame_dump.inc |
| `ViewValues` | The views' values, one of each for the program. |  | OwnValue, ViewClockWatch | `COD_3_WAW_Setup-tool/recomp/src/game/split_screen/view_values.cpp:49` | its own file |
| `WorkingFor` | While this lives the game works for `player`; then again for the one it worked for before. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/split_screen/working_for.h:12` | gun_effect_views.cpp, tracer_views.cpp |
| `SurfacePasses` | cod3 - leaves out the part of a surface's draw that only the console's graphics chip used. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/surface_passes.h:15` | surface_passes.cpp, viewmodel_flip.cpp |
| `TestHold` | For tests: holds a thread up for a set time, as a busy PC would. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/test_hold.h:15` | frame_step.cpp, sound_mixer.cpp |
| `PlayerMover` | Moves a player of this screen the way the game's own setviewpos command does. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/test_player_mover.h:21` | test_fall.cpp, test_meeting.cpp, test_player_mover.cpp |
| `KeyHash` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/text_copy_check.cpp:179` | its own file |
| `KeepKey` | Around a re-layout of the same words (button_prompts.cpp's RefreshPlain / Refresh at draw time: the button names of a text change, its key doesn't): the words it shows afterwards are taken as the ... |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/text_rekey.h:41` | button_prompts.cpp, text_rekey.cpp |
| `LookupListener` | Takes the first texture that is looked up on this thread while it lives. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/texture_announcements.cpp:18` | its own file |
| `PreparedTexture` | Every size the renderer needs, largest first. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/texture_loading/prepared_texture.h:13` | hd_picture_recipe.inc, hd_pictures.inc, texture_loader.cpp and 1 more |
| `StopSignal` | Lets a long step stop early once nobody wants its result any more. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/texture_loading/texture_loader.h:23` | hd_picture_recipe.inc, hd_pictures.inc, pictures_ahead.inc and 1 more |
| `ReadyTexture` | One texture of a request. |  | PreparedTexture | `COD_3_WAW_Setup-tool/recomp/src/game/texture_loading/texture_loader.h:61` | hd_pictures.inc, texture_loader.cpp |
| `TextureLoader` | Reads and unpacks textures on helper threads, most urgent first, and hands them over ready to draw. |  | ReadyTexture | `COD_3_WAW_Setup-tool/recomp/src/game/texture_loading/texture_loader.h:82` | hd_pictures.inc, pictures_ahead.inc, texture_loader.cpp |
| `TextureMemory` | Keeps count of the graphics memory that such textures take, and says which to give back when it is full. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/texture_loading/texture_memory.h:15` | hd_pictures.inc, texture_memory.cpp |
| `UploadAllowance` | Says how many bytes of textures may go to the graphics card now. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/texture_loading/upload_allowance.h:14` | texture_loader.cpp |
| `CodePlace` | An address of code as "file+0xoffset", which a build's symbols turn back into a function. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/thread_places.h:18` | its own file |
| `ThreadStart` | Where a thread began: "ntdll.dll+0x1234". |  | CodePlace | `COD_3_WAW_Setup-tool/recomp/src/game/thread_places.h:39` | thread_profiler.cpp |
| `ThreadCalls` | The calls a running thread is in, read while it stands still for a moment. |  | CodePlace | `COD_3_WAW_Setup-tool/recomp/src/game/thread_places.h:60` | thread_profiler.cpp |
| `ThreadProfiler` | cod3 - the in-engine thread profiler: which thread limits the frame rate, found inside the game, with no outside tools (owner, ). |  | Table | `COD_3_WAW_Setup-tool/recomp/src/game/thread_profiler.h:152` | diagnostics.cpp, engine.cpp, function_profiler.cpp and 3 more |
| `Slot` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/trace/trace_abi.h:62` | ai_shots.cpp, crt_printf_native.cpp, decomp_trace.cpp and 20 more |
| `Watch` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/tracer_native.cpp:191` | its own file |
| `TracerStart` | Says whether a tracer's flight has started at the moment it is drawn. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/tracer_start.h:18` | tracer_views.cpp, tracer_native.cpp, tracer_start.cpp |
| `TurnTime` | cod3 - [acct2-main] the view's turn by the frame's real time (owner 14:26 "you should be able to run any of these at any framerate without problems"; FRAMERATE-AUDIT-item 5, C4). |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/turn_time.h:23` | aim_sensitivity.cpp, mouse_look.cpp, server_step_mp.cpp and 1 more |
| `ScreenDrawScope` | While it lives, 2D counts as the screen's own although the game is still inside RE_RenderScene. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ultrawide.cpp:719` | its own file |
| `EdgeFill` | A quad's corners before cod3_edge_fill moved them, put back after the list's copy (the game keeps some quads between frames: the movie, menu panels). |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/ultrawide.cpp:945` | its own file |
| `LastPress` | Which device each local player last pressed Use on. |  | Note | `COD_3_WAW_Setup-tool/recomp/src/game/use_hold.h:73` | use_hold.cpp |
| `UseHoldCheck` | Answers the game's question "was Use held long enough?" for each player, in real time. |  | HoldClock | `COD_3_WAW_Setup-tool/recomp/src/game/use_hold_check.h:14` | use_hold.cpp, use_hold_check.cpp |
| `HoldClock` | Knows how long each player's Use button is, or was, really down. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/use_hold_clock.h:19` | use_hold_check.h, use_hold_clock.cpp |
| `ShareForThisPicture` | Holds, while it lives, the share for a picture of this length in the settings of a vehicle's kind. |  | ViewTime | `COD_3_WAW_Setup-tool/recomp/src/game/vehicle_camera.cpp:65` | its own file |
| `TurnShare` | How far a driver's view turns towards its aim in this picture. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/vehicle_camera.cpp:90` | its own file |
| `TurnLog` | Sums up a second of the driver's view for the log: how far its pitch was from its aim, and how often it went past it. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/vehicle_camera.cpp:106` | its own file |
| `ViewTime` | The moment of the game that a picture is drawn at, the same for every view of it. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/view_time.h:15` | own_value.cpp, tracer_count.cpp, tracer_count.h and 4 more |
| `WindowPictures` | Keeps finished pictures in Vulkan images of their own and puts each on the window at its show time. |  | PicturePainter, PictureQueue, Slot | `COD_3_WAW_Setup-tool/recomp/src/game/window_pictures.h:26` | its own file |
| `Arena` | The arena being filled for one view (the game thread only). |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/world_pass.cpp:345` | its own file |
| `Walker` | The walk (0x8242C900) with the picture's planes. |  |  | `COD_3_WAW_Setup-tool/recomp/src/game/world_pass.cpp:783` | its own file |
| `Timeline` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/movesync/movesync.h:194` | movesync.cpp, msnet.cpp, msnet.h |
| `Agreement` | Peer-to-peer agreement. |  |  | `COD_3_WAW_Setup-tool/recomp/src/movesync/movesync.h:277` | movesync.cpp, msnet.cpp, msnet.h |
| `MotionChecker` | Tolerances cover the position updates' rounding (1 unit, a direction byte) and their arrival jitter. |  |  | `COD_3_WAW_Setup-tool/recomp/src/movesync/movesync.h:392` | movesync.cpp, msnet.cpp |
| `CommandClock` | the authority's clock for each client (client-server games) A client that runs its clock fast (a timescale speed hack) asks for more movement time than really passed. |  |  | `COD_3_WAW_Setup-tool/recomp/src/movesync/movesync.h:451` | movesync.cpp |
| `PeerView` | **no comment yet** |  | MotionChecker, Slot, Timeline | `COD_3_WAW_Setup-tool/recomp/src/movesync/movesync.h:501` | movesync.cpp, msnet.cpp, msnet.h |
| `Node` | **no comment yet** |  | Agreement, PeerView, Timeline, View | `COD_3_WAW_Setup-tool/recomp/src/movesync/msnet.h:97` | render_fade.h, msnet.cpp |
| `Board` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp/src/movesync/overhead.h:105` | overhead.cpp |
| `DetailLog` | Writes to the log what detail split screen has and how full the lists behind it get. |  | GuestWords | `COD_3_WAW_Setup-tool/recomp/src/split_screen/detail_log.h:48` | detail_log.cpp |
| `FullDetail` | What a game is told where it decides detail: with full detail on, that one player plays. |  |  | `COD_3_WAW_Setup-tool/recomp/src/split_screen/full_detail.h:12` | its own file |
| `NamedScripts` | Finds where a list of named script functions start in the level that is loaded. |  | ScriptFunctions | `COD_3_WAW_Setup-tool/recomp/src/split_screen/named_scripts.h:27` | named_scripts.cpp |
| `RecordPerPlayer` | Keeps a record of the game, which has room for one, once for each player. |  | GuestWords | `COD_3_WAW_Setup-tool/recomp/src/split_screen/record_per_player.h:17` | record_per_player.cpp |
| `ScriptFunctions` | Which script function an address of the compiled scripts is in. |  |  | `COD_3_WAW_Setup-tool/recomp/src/split_screen/script_functions.h:22` | named_scripts.h, script_functions.cpp |
| `ScriptQuestionLog` | Writes to the log each script function that asks whether the screen is split, once. |  |  | `COD_3_WAW_Setup-tool/recomp/src/split_screen/script_question_log.h:16` | script_question_log.cpp |
| `ViewClip` | One view's part of the screen, for 2D triangles. |  |  | `COD_3_WAW_Setup-tool/recomp/src/split_screen/view_clip.h:19` | its own file |
| `ViewLog` | Writes to the log where the renderer puts each view and which 2D draws cover much of one. |  | View | `COD_3_WAW_Setup-tool/recomp/src/split_screen/view_log.h:18` | view_log.cpp |
| `PicturePart` | A rectangle of the picture's pixels, from its left and top edge up to, not including, its right and bottom one. |  |  | `COD_3_WAW_Setup-tool/recomp/src/split_screen/view_places.h:30` | view_places.cpp |
| `ViewPlaces` | Where each player's view is in the picture, from its rectangle in the scene. |  | PicturePart | `COD_3_WAW_Setup-tool/recomp/src/split_screen/view_places.h:37` | view_places.cpp |
| `ScriptedInputDriver` | **no comment yet** | rex::input::InputDriver |  | `COD_3_WAW_Setup-tool/recomp/src/test_input.h:44` | cod3_app.cpp, cod3mp_app.cpp, binds.cpp and 3 more |
| `FrameTime` | One frame's time. |  |  | `COD_3_WAW_Setup-tool/recomp/src/timing/game_clock.h:37` | frame_step.cpp, mode_clock_mp.cpp, mode_clock_mp.h and 4 more |
| `GameClock` | The game's one clock: it reads the timer once a frame and says how much game time the frame is worth. |  | FrameTime | `COD_3_WAW_Setup-tool/recomp/src/timing/game_clock.h:55` | game_time.cpp, game_time.h, long_frame_input_mp.cpp and 3 more |
| `MixerPace` | Tells a sound mixer how many blocks are due by real time, also after a freeze. |  | GameClock | `COD_3_WAW_Setup-tool/recomp/src/timing/mixer_pace.h:27` | sound_mixer.cpp |
| `RealPaceClock` | A clock at real speed for the player to read (a match clock, a countdown), whatever the game's own time does. |  | FrameTime | `COD_3_WAW_Setup-tool/recomp/src/timing/real_pace_clock.h:16` | mode_clock_mp.h |
| `AnnouncementFeed` | cod3 - the announcement column of the HUD. |  |  | `COD_3_WAW_Setup-tool/recomp/src/ui/announcement_feed.h:21` | cheat_guard.cpp, menus_mp.cpp, session.cpp and 3 more |
| `NumberSetting` | One whole-number setting of the game, read and written by its name and kept within its range. |  |  | `COD_3_WAW_Setup-tool/recomp/src/ui/camo_tab.cpp:32` | its own file |
| `CamoTab` | The tab: what it remembers between frames (the player shown, each section's filter) and its rows. |  | GunChoiceSection, NumberSetting | `COD_3_WAW_Setup-tool/recomp/src/ui/camo_tab.cpp:57` | its own file |
| `ConsoleView` | cod3 - the console's view: scroll-back output, input line, completion and history. |  |  | `COD_3_WAW_Setup-tool/recomp/src/ui/console_view.h:47` | console_pages.cpp, console_pages.h, console_view.cpp and 3 more |
| `Drawing` | Around the game's own CG_DrawCrosshair (the game's thread): quads handed to nglListAddQuad meanwhile are the crosshair's. |  |  | `COD_3_WAW_Setup-tool/recomp/src/ui/crosshair_texture.h:26` | crosshair_texture.cpp, hud_overlay.cpp |
| `Hiding` | Around a game function whose 2D pictures are to be drawn nowhere (the scope's picture and reticle with that player's Scopes set to Mine or None, ui/hud_overlay.cpp; the game's thread): while one ... |  |  | `COD_3_WAW_Setup-tool/recomp/src/ui/crosshair_texture.h:38` | crosshair_texture.cpp, hud_overlay.cpp |
| `QuadSwap` | In nglListAddQuad's hook, before the list copies `quad` (r3): while Drawing, a quad sampling a picture this makes sharp is pointed at the sharp copy until this goes (after the copy). |  |  | `COD_3_WAW_Setup-tool/recomp/src/ui/crosshair_texture.h:52` | ultrawide.cpp, crosshair_texture.cpp |
| `HoldOrPress` | The F2 menu's section "Hold or press": the sprint button and the two Use times. |  |  | `COD_3_WAW_Setup-tool/recomp/src/ui/f2_hold_or_press.h:10` | f2_hold_or_press.cpp, hud_overlay.cpp |
| `GameConsole` | Thread-safe console model: output buffer + command history. |  |  | `COD_3_WAW_Setup-tool/recomp/src/ui/game_console.h:47` | cod3_app.cpp, cod3_app.h, cod3mp_app.cpp and 14 more |
| `GameConsoleDialog` | The drop-down window. | rex::ui::ImGuiDialog | ConsoleView | `COD_3_WAW_Setup-tool/recomp/src/ui/game_console.h:107` | cod3_app.cpp, cod3_app.h, cod3mp_app.cpp and 2 more |
| `GunChoiceSection` | A section of F2 > Game > Camos in which a player chooses something from an imported list, for all guns at once or gun by gun. |  |  | `COD_3_WAW_Setup-tool/recomp/src/ui/gun_choice_section.h:16` | camo_tab.cpp, gun_choice_section.cpp |
| `HudOverlay` | cod3 - always-on HUD layer (custom crosshair) and the F2 settings window. | rex::ui::ImGuiDialog |  | `COD_3_WAW_Setup-tool/recomp/src/ui/hud_overlay.h:81` | cod3_app.cpp, cod3_app.h, cod3mp_app.cpp and 2 more |
| `SettingsWindow` | **no comment yet** | rex::ui::ImGuiDialog | ConsoleView | `COD_3_WAW_Setup-tool/recomp/src/ui/hud_overlay.h:96` | its own file |
| `PortRows` | **no comment yet** | menukit::RowProvider | View | `COD_3_WAW_Setup-tool/recomp/src/ui/menus/cod3_menukit.cpp:154` | its own file |
| `VideoRows` | **no comment yet** | menukit::RowProvider | Note, View | `COD_3_WAW_Setup-tool/recomp/src/ui/menus/cod3_menukit.cpp:189` | its own file |
| `ControllerRows` | **no comment yet** | menukit::RowProvider | View | `COD_3_WAW_Setup-tool/recomp/src/ui/menus/cod3_menukit.cpp:218` | its own file |
| `FovRows` | fov: game/fov.h. | menukit::RowProvider | Engine, View | `COD_3_WAW_Setup-tool/recomp/src/ui/menus/cod3_menukit.cpp:246` | its own file |
| `KbmRows` | kbm: [acct2-bro] the player the keyboard and mouse play as (owner 02:18: "mouse and keyboard should be able to be switched to alternate players"; cod3_kbm_player, game/keybinds/binds.h KbmSlots, ... | menukit::RowProvider | View | `COD_3_WAW_Setup-tool/recomp/src/ui/menus/cod3_menukit.cpp:299` | its own file |
| `AimRows` | **no comment yet** | menukit::RowProvider | Note, View | `COD_3_WAW_Setup-tool/recomp/src/ui/menus/cod3_menukit.cpp:340` | its own file |
| `MovementRows` | **no comment yet** | menukit::RowProvider | Note, View | `COD_3_WAW_Setup-tool/recomp/src/ui/menus/cod3_menukit.cpp:375` | its own file |
| `GameRows` | **no comment yet** | menukit::RowProvider | Call, View | `COD_3_WAW_Setup-tool/recomp/src/ui/menus/cod3_menukit.cpp:420` | its own file |
| `Cod3Adapter` | **no comment yet** | menukit::Adapter | AimRows, ControllerRows, FovRows, GameRows, KbmRows, MovementRows and 4 more | `COD_3_WAW_Setup-tool/recomp/src/ui/menus/cod3_menukit.cpp:482` | its own file |
| `Frame` | Where the menus' 640x480 space of one player's view lands on the screen. |  |  | `COD_3_WAW_Setup-tool/recomp/src/ui/menus/cod3_menukit_draw.cpp:65` | its own file |
| `ProblemSink` | Hands every log line to the problem log. | spdlog::sinks::base_sink | ProblemLog | `COD_3_WAW_Setup-tool/recomp/src/ui/problem_log.cpp:296` | its own file |
| `ProblemLog` | cod3 - every warning and error logged this session, grouped, for F2 > Console > Problems and the console's `problems` command. |  |  | `COD_3_WAW_Setup-tool/recomp/src/ui/problem_log.h:46` | cod3_app.cpp, cod3mp_app.cpp, console_pages.cpp and 2 more |
| `Trail` | The last positions of a dot, oldest first (a fixed ring, no allocation). |  |  | `COD_3_WAW_Setup-tool/recomp/src/ui/qte_spinner.cpp:44` | its own file |

## World at War

| Class | Its job | Base | Uses our classes | File | Used in |
|---|---|---|---|---|---|
| `RoundViewer` | waw - the water round the viewer, eased by time instead of by picture. |  |  | `COD_3_WAW_Setup-tool/recomp_waw/src/water/round_viewer.h:19` | round_viewer.cpp, water_hooks.cpp |
| `SpeedLog` | waw - debug: how fast the water's ripples really move, written to the log every few seconds. |  |  | `COD_3_WAW_Setup-tool/recomp_waw/src/water/speed_log.h:9` | speed_log.cpp, water_hooks.cpp |
| `GameTileLists` | The game's two lists of tiles: the free ones, and the ones that wait until the GPU is done with them. |  | GuestWords | `COD_3_WAW_Setup-tool/recomp_waw/src/water/tile_store.h:24` | tile_store.cpp, water_hooks.cpp |
| `TileStore` | waw - enough water tiles for a picture of any length. |  | GameTileLists | `COD_3_WAW_Setup-tool/recomp_waw/src/water/tile_store.h:44` | speed_log.cpp, tile_store.cpp, water_hooks.cpp |
| `GameWater` | The game's water, by name. |  | GameTileLists, GuestWords, RoundViewer | `COD_3_WAW_Setup-tool/recomp_waw/src/water/water_hooks.cpp:45` | its own file |
| `WawApp` | waw - Call of Duty: World at War (Xbox 360) static recompilation, host application. | rex::ReXApp |  | `COD_3_WAW_Setup-tool/recomp_waw/src/waw_app.h:13` | main.cpp, waw_app.cpp |
| `CutOuts` | Hands a frame's shapes that the sea stays out of to the renderer. |  |  | `COD_3_WAW_Setup-tool/recomp_waw/src/waw_cut_outs.h:13` | its own file |
| `DisplayRamp` | One ramp: what the display shows for each 8-bit value of red, green and blue. |  |  | `COD_3_WAW_Setup-tool/recomp_waw/src/waw_display_ramp.h:14` | waw_native_side.cpp |
| `DrawWrites` | What a draw writes. |  |  | `COD_3_WAW_Setup-tool/recomp_waw/src/waw_draw_writes.h:11` | waw_native_side.cpp |
| `DroppedSide` | The game's choice of side, read from a draw's first state word. |  |  | `COD_3_WAW_Setup-tool/recomp_waw/src/waw_dropped_side.h:17` | waw_native_side.cpp |
| `Listener` | The window's keys, mouse buttons and wheel, the PC way, during gameplay (the game reads mouse counts: waw_mouse.h), while the window has focus and the F2 window isn't using the input. | rex::ui::WindowInputListener |  | `COD_3_WAW_Setup-tool/recomp_waw/src/waw_keys.h:45` | its own file |
| `LampFrame` | Gathers a frame's lamps, their shadow maps and casters, and hands them to the renderer. |  | LampLight, LampShadowMaps | `COD_3_WAW_Setup-tool/recomp_waw/src/waw_lamp_frame.h:20` | waw_lamp_frame.cpp, waw_native_side.cpp |
| `LampLight` | The lamp one draw is lit by, as the game had it at that draw. |  |  | `COD_3_WAW_Setup-tool/recomp_waw/src/waw_lamp_light.h:44` | waw_lamp_frame.cpp, waw_lamp_frame.h, waw_lamp_shadow_maps.h and 1 more |
| `LampShadowMap` | One shadow map of one view. |  |  | `COD_3_WAW_Setup-tool/recomp_waw/src/waw_lamp_shadow_maps.h:41` | waw_lamp_frame.cpp |
| `LampShadowMaps` | The shadow maps of all of a frame's lamps, for every view. |  | LampLight, LampShadowMap | `COD_3_WAW_Setup-tool/recomp_waw/src/waw_lamp_shadow_maps.h:102` | waw_lamp_frame.cpp, waw_lamp_frame.h, waw_native_side.cpp |
| `LevelScripts` | One side's level scripts of World at War: which of its functions is running. |  | GuestWords | `COD_3_WAW_Setup-tool/recomp_waw/src/waw_level_scripts.h:30` | waw_level_scripts.cpp, waw_split_screen_scripts.cpp |
| `LightPass` | One light that the game adds to a surface already drawn: read from the pass's own constants, given to ngl_vk's draw. |  |  | `COD_3_WAW_Setup-tool/recomp_waw/src/waw_light_passes.h:28` | waw_native_side.cpp |
| `LightingProfile` | How a lit-world pixel shader turns the stacked secondary lightmap into light (the lm / lm_sun techniques): light = P.rgb + S.rgb x saturate(0.6 x 2^-(a^2 + b^2) + 0.4), a = P.a x scale_a + bias_a, ... |  |  | `COD_3_WAW_Setup-tool/recomp_waw/src/waw_lighting.h:27` | waw_lighting.cpp, waw_native_side.cpp |
| `Listener` | The window's mouse: holds the pointer (relative mode, else re-centering) while the game reads mouse counts, the window has focus and the F2 window isn't using the input, and hands the motion to ... | rex::ui::WindowInputListener | PointerCapture | `COD_3_WAW_Setup-tool/recomp_waw/src/waw_mouse.h:37` | its own file |
| `Frame` | **no comment yet** |  | LampShadowMaps | `COD_3_WAW_Setup-tool/recomp_waw/src/waw_native_side.cpp:429` | its own file |
| `Painter` | The presenter paints a picture on the thread that hands it over, and for Call of Duty 3 that held the game's thread for about a third of a second a frame (its side120b). |  |  | `COD_3_WAW_Setup-tool/recomp_waw/src/waw_native_window.cpp:94` | its own file |
| `WindowSizeListener` | **no comment yet** | rex::ui::WindowListener |  | `COD_3_WAW_Setup-tool/recomp_waw/src/waw_native_window.cpp:282` | its own file |
| `SeaLook` | How the sea looks at one draw: its place, its material's numbers, the light and the fog, read at that draw. |  |  | `COD_3_WAW_Setup-tool/recomp_waw/src/waw_sea_look.h:28` | waw_sea_water.h |
| `SeaSheets` | The renderer's meshes of the far sea, each made once. |  |  | `COD_3_WAW_Setup-tool/recomp_waw/src/waw_sea_sheets.h:30` | waw_sea_water.cpp, waw_sea_water.h |
| `SeaStepLog` | Reads the game's water step count and logs it every few seconds. |  |  | `COD_3_WAW_Setup-tool/recomp_waw/src/waw_sea_step.h:19` | waw_sea_water.h |
| `SeaTiles` | A frame's tiles, in the arrays that ngl_vk_set_sea_water takes. |  |  | `COD_3_WAW_Setup-tool/recomp_waw/src/waw_sea_tiles.h:33` | waw_sea_water.cpp, waw_sea_water.h |
| `SeaWater` | The sea from the game's draws to the renderer's; counts and logs what can't be drawn. |  | SeaLook, SeaSheets, SeaStepLog, SeaTiles | `COD_3_WAW_Setup-tool/recomp_waw/src/waw_sea_water.h:29` | its own file |
| `SkinnedVertices` | One skinned draw's own copy of its vertices. |  |  | `COD_3_WAW_Setup-tool/recomp_waw/src/waw_skinned_vertices.h:19` | waw_native_side.cpp |
| `OtherPlayers` | Does for the other players what the game does for the first. |  | GuestWords | `COD_3_WAW_Setup-tool/recomp_waw/src/waw_split_screen_effects.cpp:29` | its own file |
| `ScriptTracer` | While a script's bulletTracer runs: a gun's own tracers come from the server's events, for every player. |  |  | `COD_3_WAW_Setup-tool/recomp_waw/src/waw_split_screen_effects.cpp:64` | its own file |
| `SameList` | While the things of the other players go on the list that the game has made for the first one's. |  |  | `COD_3_WAW_Setup-tool/recomp_waw/src/waw_split_screen_effects.cpp:75` | its own file |
| `FogOfPlayers` | The players' side's fog record, turned to one player at a time. |  | GuestWords | `COD_3_WAW_Setup-tool/recomp_waw/src/waw_split_screen_fog.cpp:24` | its own file |
| `ListOfFirstPlayer` | getlocalplayers' answer with only the first player in it, made with the game's own steps for one player. |  | GuestWords | `COD_3_WAW_Setup-tool/recomp_waw/src/waw_split_screen_scripts.cpp:70` | its own file |
| `StencilUse` | The game marks places in the stencil and keeps other draws out of them: a closed box in each landing craft (material "mc/water_cutaway") marks what is seen inside the boat, and the sea is drawn ... |  |  | `COD_3_WAW_Setup-tool/recomp_waw/src/waw_stencil_use.h:14` | waw_native_side.cpp, waw_sea_water.cpp |
| `Script` | One builtin call: the context the VM called us with, and the script instance. |  |  | `COD_3_WAW_Setup-tool/recomp_waw/src/waw_tu7.cpp:293` | its own file |
| `StanceFixIdleScope` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp_waw/src/waw_tu_fixes.cpp:158` | its own file |
| `Film` | A film as the game's post effect postfx_color takes it. |  |  | `COD_3_WAW_Setup-tool/recomp_waw/src/waw_view_films.h:18` | waw_native_side.cpp, waw_view_films.cpp |
| `ViewFilms` | The films of the views of the frame that is being drawn. |  | Film | `COD_3_WAW_Setup-tool/recomp_waw/src/waw_view_films.h:30` | waw_native_side.cpp, waw_view_films.cpp |

## Call of Duty 4

| Class | Its job | Base | Uses our classes | File | Used in |
|---|---|---|---|---|---|
| `Swap` | Lives around one CL_MouseMove call. |  |  | `COD_3_WAW_Setup-tool/recomp_cod4/src/cod4_ads.h:17` | cod4_ads.cpp, cod4_mouse.cpp |
| `Cod4App` | cod4 / cod4mp - Call of Duty 4: Modern Warfare (Xbox 360) static recompilation, host application. | rex::ReXApp |  | `COD_3_WAW_Setup-tool/recomp_cod4/src/cod4_app.h:13` | cod4_app.cpp, main.cpp |
| `Audit` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp_cod4/src/cod4_census.cpp:250` | its own file |
| `CodeMatrix` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp_cod4/src/cod4_code_matrix.h:14` | cod4_native_side.cpp |
| `LoadedWorld` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp_cod4/src/cod4_loaded_world.h:22` | cod4_native_side.cpp |
| `TurnTest` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp_cod4/src/cod4_mouse.cpp:427` | its own file |
| `Listener` | The window's mouse: holds the pointer (relative mode, else re-centering) while the game reads mouse counts and the window has focus, and hands the motion to the game. | rex::ui::WindowInputListener | PointerCapture | `COD_3_WAW_Setup-tool/recomp_cod4/src/cod4_mouse.h:36` | cod4_app.cpp, cod4_mouse.cpp |
| `Frame` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp_cod4/src/cod4_native_side.cpp:383` | its own file |
| `Painter` | The presenter paints a picture on the thread that hands it over, and for Call of Duty 3 that held the game's thread for about a third of a second a frame (its side120b). |  |  | `COD_3_WAW_Setup-tool/recomp_cod4/src/cod4_native_window.cpp:90` | its own file |

## Call of Duty 2

| Class | Its job | Base | Uses our classes | File | Used in |
|---|---|---|---|---|---|
| `Cod2App` | cod2 - Call of Duty 2 (Xbox 360) recompiled for PC on the ReXGlue SDK: the program around the recompiled game. | rex::ReXApp |  | `COD_3_WAW_Setup-tool/recomp_cod2/src/cod2_app.h:16` | cod2_app.cpp, main.cpp, main_mp.cpp |
| `Listener` | The window's keys and mouse, above the SDK's keyboard/mouse driver (Cod2App::OnPostSetup): a key or button it takes doesn't reach the driver, so it doesn't press a controller button as well. | rex::ui::WindowInputListener | PointerCapture | `COD_3_WAW_Setup-tool/recomp_cod2/src/cod2_pc_input.h:56` | cod2_app.cpp, cod2_pc_input.cpp |
| `Timed` | Adds the time from its creation to its end to one part, when the test is on. |  |  | `COD_3_WAW_Setup-tool/recomp_cod2/src/game/frame_time.cpp:156` | its own file |
| `Frame` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp_cod2/src/game/native_capture.cpp:133` | its own file |
| `CompareDrawer` | The presenter's drawer: the latest native picture right of the line | rex::ui::UIDrawer |  | `COD_3_WAW_Setup-tool/recomp_cod2/src/game/native_compare.cpp:130` | its own file |
| `CompareKeys` | The keys (render/native_compare.h) | rex::ui::WindowInputListener |  | `COD_3_WAW_Setup-tool/recomp_cod2/src/game/native_compare.cpp:242` | its own file |
| `Frame` | **no comment yet** |  |  | `COD_3_WAW_Setup-tool/recomp_cod2/src/game/native_side.cpp:427` | its own file |
| `Cover` | 4z16: how much of the picture a draw covers as ngl_vk places it: up to 256 of its corners, through d.world and then d.view_projection (row vectors, as the game's c0-c3), the box of those in front ... |  |  | `COD_3_WAW_Setup-tool/recomp_cod2/src/game/native_side.cpp:3479` | its own file |
| `Painter` | The presenter paints a picture on the thread that hands it over, and for Call of Duty 3 that held the game's thread for about a third of a second a frame (its side120b). |  |  | `COD_3_WAW_Setup-tool/recomp_cod2/src/game/native_window.cpp:91` | its own file |

## Black Ops

| Class | Its job | Base | Uses our classes | File | Used in |
|---|---|---|---|---|---|
| `Bo1App` | bo1 / bo1mp - Call of Duty: Black Ops (Xbox 360) static recompilation, host application. | rex::ReXApp |  | `COD_3_WAW_Setup-tool/recomp_bo1/src/bo1_app.h:14` | bo1_app.cpp, main.cpp |
| `Listener` | The window's mouse: holds the pointer (relative mode, else re-centering) while the game reads mouse counts, the window has focus and the F2 window isn't using the input, and hands the motion to ... | rex::ui::WindowInputListener | PointerCapture | `COD_3_WAW_Setup-tool/recomp_bo1/src/bo1_mouse.h:41` | bo1_app.cpp, bo1_mouse.cpp |

## Call of Duty Classic

| Class | Its job | Base | Uses our classes | File | Used in |
|---|---|---|---|---|---|
| `CodClassicApp` | codclassic - Call of Duty Classic (Xbox Live Arcade) recompiled for PC on the ReXGlue SDK: the program around the recompiled game. | rex::ReXApp |  | `COD_3_WAW_Setup-tool/recomp_codclassic/src/codclassic_app.h:16` | codclassic_app.cpp, main.cpp, main_mp.cpp |
| `Listener` | The window's mouse: holds the pointer while a level plays and the window has focus, and hands the motion to the game. | rex::ui::WindowInputListener | PointerCapture | `COD_3_WAW_Setup-tool/recomp_codclassic/src/game/codclassic_mouse.h:43` | codclassic_app.cpp, codclassic_mouse.cpp |

## Big Red One

| Class | Its job | Base | Uses our classes | File | Used in |
|---|---|---|---|---|---|
| `Choices` | f2add14: Call of Duty 3's Display and Refresh rate (fullscreen) rows for BRO's display.monitor and display.refresh (ngl_present.c, add14). |  |  | `bro/src/f2/bro_f2.cpp:164` | its own file |
| `MouseLock` | g_mouse_mutex held for a scope, as std::lock_guard, with the stall watchdog's note [waw-decomp/bro1] (bro_debug.h): who waits for it, who holds it and from which line (only while the ... |  |  | `bro/src/f2/bro_f2.cpp:820` | its own file |
| `Constraints` | **no comment yet** |  |  | `bro/src/f2/shim/rex/cvar.h:20` | its own file |
| `Defined` | **no comment yet** |  |  | `bro/src/f2/shim/rex/cvar.h:43` | bro_f2_store.cpp |
| `SettingRows` | **no comment yet** | menukit::RowProvider |  | `bro/src/menus/bro_menus.cpp:323` | its own file |
| `BroAdapter` | the adapter | menukit::Adapter | RowProvider, SettingRows | `bro/src/menus/bro_menus.cpp:413` | its own file |
| `Area` | Where the menus' 640x480 space lands on the screen: the screen's 4:3 part in the middle, where the game's own 2D (its HUD and menus) is drawn (ngl_present.c), so the page sits where the game's ... |  |  | `bro/src/menus/bro_menus_shown.h:27` | bro_menus.cpp, bro_menus_draw.cpp |

## Finest Hour

| Class | Its job | Base | Uses our classes | File | Used in |
|---|---|---|---|---|---|
| `Choices` | rows made here A combo whose choices are made while the game runs (the monitors, their modes): values and names as strings. |  |  | `fh/src/f2/fh_f2.cpp:84` | its own file |
| `Constraints` | **no comment yet** |  |  | `fh/src/f2/shim/rex/cvar.h:19` | its own file |
| `SettingRows` | **no comment yet** | menukit::RowProvider |  | `fh/src/menus/fh_menus.cpp:321` | its own file |
| `FhAdapter` | the adapter | menukit::Adapter | RowProvider, SettingRows | `fh/src/menus/fh_menus.cpp:411` | its own file |
| `Area` | Where the menus' 640x480 space lands on the screen: the screen's 4:3 part in the middle, where the game's own 2D (its HUD and menus) is drawn (fh_draw.c set_viewport), so the page sits where the ... |  |  | `fh/src/menus/fh_menus_shown.h:26` | fh_menus.cpp, fh_menus_draw.cpp |
<!-- generated: end -->
