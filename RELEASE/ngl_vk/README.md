# NGL on Vulkan

Treyarch's NGL graphics library rewritten on Vulkan: the renderer Call of Duty 2: Big Red One (original Xbox) draws
everything with, and the one Call of Duty 3 (Xbox 360) is moving to. Both games draw through the same library: the
same material classes (`cdWorld`, `cdChar`, `cdSimpleAlpha`, ...), the same per-draw steps (render states, textures,
shader constants, one mesh draw) and mesh data that is plain vertex and index buffers. A renderer written at this
level replaces the console's GPU instead of emulating it.

**The full guide is [`docs/NATIVE_RENDERER.md`](../docs/NATIVE_RENDERER.md):** how a frame is drawn, the shading
model, building on Linux and Windows, adding a feature, and checking the result against the game.

## What it does

- **2D:** quads and text in the game's screen coordinates, blended in the order given; a whole picture (movies).
- **3D:** meshes kept on the GPU, each draw with its matrices, textures (up to three, mixed in several ways), lightmap
  or lights, fog, alpha test or blending, normal and specular maps, environment maps.
- **The sun's shadow** (a 2048 x 2048 depth map), Call of Duty 3's **grass** (a translation of the game's own grass
  shaders), **depth of field** and the menus' blur, a **tint**, **brightness** and **motion blur**.
- **A window** through any window system the program hands it (both games use SDL3), or offscreen; the last picture
  can always be read back.

## Files

| Path | What it is |
|---|---|
| `include/ngl_vk.h` | the whole interface: games include this one file; it includes the topic headers below |
| `include/ngl_vk/` | the interface by topic, every field explained (startup, target, window, textures and geometry, mesh draw, shadows and post effects, grass, readback and tuning, debug and probes) |
| `src/ngl_vk.cpp` | the implementation, compiled as C++: it includes the class files and the parts below in order (still one translation unit) |
| `src/renderer.h` | the one `Renderer` object, which owns the classes |
| `src/device/` | the classes for the device's side: `GpuDevice` (the GPU and the device on it, the renderer's own or a game's: choosing it, its queue, its buffers and images: each is made as a `GpuBuffer` or a `GpuImage`, the handle with its memory), `FrameCommands` (the command buffer of the frame, handing it to the GPU and waiting for it), `LastFrame` (waiting for the frame on its way, and what is read then), `StartupLog` (the timed log of a start), `PipelineCacheFile` (the pipeline cache kept in a file between runs), and the steady clock they time with |
| `src/textures/` | the classes for textures. `TextureStore` holds them; `TextureNumbers` keeps the books of their numbers, `TexturePixels`, `StagingBuffer` and `TextureUploads` bring the pixels to the GPU, `PictureSets` makes their descriptor sets, `SolidPicture` is the one-texel picture shown in place of a missing one. How a draw reads them: `Samplers` (as every texture is read), `DrawFilters`, `DrawAddressing` and `DrawSampling` (what a draw asks for itself), `Anisotropy` (the player's setting, changed live) |
| `src/meshes/` | the classes for meshes. `MeshStore` makes them and takes them back. `GeometryBuffers` is their memory on the GPU and the copies into it; `MeshNumbers` and `MeshRoom` keep the books of their numbers and of the room they take. `FrameCorners` holds corners for one frame alone (the skinned meshes') |
| `src/quads/` | `QuadBatch`, a frame's 2D quads in the order the game drew them, and `GamePicture`, the picture a game hands over as pixels |
| `src/scene/` | the classes for the 3D scene: so far `MaterialKinds`, which tells what a mesh draw is made of (skin, gun metal, glass, water and so on) by the maps the game names, `DepthDirection`, which way the scene's depth runs, and `CamoPaint`, which paints a gun with a weapon camo before the light falls on it |
| `src/post/` | the classes for what is done to the whole picture: so far `FullscreenPipelines`, which builds the pipelines of all those passes |
| `src/window/` | the classes for the window. `Swapchain` is the window's surface and its pictures; `WindowCopy` ends a frame that is shown: the finished picture goes to its place (`WindowFit`: where that is and how it is scaled), through the color table (`WindowColorTable`) and the sharpening (`WindowSharpening`: AMD's CAS and FSR 1) when they are on, then comes what the game draws over its window (`WindowOverlay`) and the copy for the host (`WindowReadback`). `PictureOutput` is the same end of a frame for a program that shows the frames itself. Both color tables are drawn by `ColorTablePass` |
| `src/probes/` | the classes that look into a frame: `DepthProbe` (the depth at chosen points, which games use), and three for finding faults: `PixelProbe` (every fragment one pixel got), `DeviceLossProbe` (what the GPU was doing when the device was lost) and `GrassTwin` (the grass drawn again from plain buffers, for the same search) |
| `src/shader_code.h` | the shaders' SPIR-V by name, for the classes |
| `src/vulkan_handles.h` | a Vulkan handle as the 64-bit number the interface passes it as |
| `src/vulkan_check.h` | `CHECK(call)`: a Vulkan call that failed is named on stderr, and the function it is in fails |
| `src/picture_formats.h` | the formats of the pictures the renderer draws in |
| `src/vulkan_types.h` | vulkan.h's types without its function declarations, for class headers |
| `src/compile_options.txt` | the compiler switches the renderer is always built with, one per line with the reason (no exceptions, no run-time type information, float maths as written); `CMakeLists.txt` and Call of Duty 3's `build_cod3.py` both read it |
| `src/ngl_vk.c` | not the renderer any more: four lines that stop a build script still naming it, with a message pointing to `ngl_vk.cpp` |
| `src/parts/` | the code that is not in classes yet, in topic files; `src/parts/README.md` says what is in each |
| `tests/pipeline_cache_file/` | a test of the cache file: two starts of the renderer, the second must read what the first wrote (its `CMakeLists.txt` says how to run it) |
| `tests/vulkan_call_trace/` | a check for changes to the renderer's inside: do two versions make the same Vulkan calls with the same data? |
| `tests/frame_replay/` | records what a game asks the renderer to draw and draws it again with any version: a game's real frames for the check above, or for comparing pictures |
| `docs/MODULE-MAP.md` | the plan for turning the implementation into C++ classes, step by step |
| `shaders/` | GLSL, turned into SPIR-V when the library is built (nothing compiles shaders while a game runs) |
| `CMakeLists.txt` | the static library; a game adds it with `add_subdirectory` |

Needs the Vulkan headers and loader, and `glslc`. The game-specific code lives with each game: `../bro/src/ngl/` for
Big Red One, `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side.cpp` for Call of Duty 3.
