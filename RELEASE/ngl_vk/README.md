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
| `src/device/` | the classes for the device's side: `StartupLog` (the timed log of a start), `PipelineCacheFile` (the pipeline cache kept in a file between runs), and the steady clock both time with |
| `src/vulkan_types.h` | vulkan.h's types without its function declarations, for class headers |
| `src/compile_options.txt` | the compiler switches the renderer is always built with, one per line with the reason (no exceptions, no run-time type information, float maths as written); `CMakeLists.txt` and Call of Duty 3's `build_cod3.py` both read it |
| `src/ngl_vk.c` | not the renderer any more: four lines that stop a build script still naming it, with a message pointing to `ngl_vk.cpp` |
| `src/parts/` | the code that is not in classes yet, in topic files; `src/parts/README.md` says what is in each |
| `tests/pipeline_cache_file/` | a test of the cache file: two starts of the renderer, the second must read what the first wrote (its `CMakeLists.txt` says how to run it) |
| `docs/MODULE-MAP.md` | the plan for turning the implementation into C++ classes, step by step |
| `shaders/` | GLSL, turned into SPIR-V when the library is built (nothing compiles shaders while a game runs) |
| `CMakeLists.txt` | the static library; a game adds it with `add_subdirectory` |

Needs the Vulkan headers and loader, and `glslc`. The game-specific code lives with each game: `../bro/src/ngl/` for
Big Red One, `COD_3_WAW_Setup-tool/recomp/src/game/ngl_side.cpp` for Call of Duty 3.
