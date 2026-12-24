# ngl_vk as readable C++ classes: module map (2026-12-21)

P = the project folder, W = the work folder outside the project (P/dev/agents/nglvk-oop/NOTES.md says where).
Every function and state field by class, with line numbers: APPENDIX-functions.md (beside this file).
Lane notes, tools and proofs: P/dev/agents/nglvk-oop/ (NOTES.md first).

## 0. Progress

| Step | State |
|---|---|
| 1 plain split of ngl_vk.c | landed 2026-12-21: 47 parts in src/parts/, object code identical on Linux and Windows |
| 1b ngl_vk.h into topic headers | landed 2026-12-21: 9 headers in include/ngl_vk/, same declarations for every compiler, renderer object code identical |
| 2a source valid as C and as C++ | landed 2026-12-22: 21 small edits in 10 parts, still compiled as C, object code identical on Linux and Windows |
| 0 frame replay check and baseline runs | written and in use from the lane folder: 900 frames of Big Red One's prologue recorded; Call of Duty 3 is being recorded again, longer; the Vulkan call check (tests/vulkan_call_trace) landed with steps 3b to 7, the replay check itself still lies in the lane folder |
| 2 compile as C++ | landed 2026-12-22: src/ngl_vk.cpp built as C++17, ngl_vk.c kept as a stopper |
| 2b float maths as written | landed 2026-12-22: src/compile_options.txt, read by CMakeLists.txt and build_cod3.py |
| 3a StartupLog, PipelineCacheFile, the Renderer object | landed 2026-12-22 |
| 3b GpuDevice, FrameCommands | landed 2026-12-22: the same Vulkan calls with the same data |
| 4 WindowFit, DepthProbe, PixelProbe, DeviceLossProbe, GrassTwin | landed 2026-12-22, proven the same way |
| 5 the textures (14 classes), LastFrame, MaterialKinds | landed 2026-12-22, proven the same way |
| 6 the window (8 more classes), DepthDirection, FullscreenPipelines | landed 2026-12-22, proven the same way |
| 7 the meshes (5 classes), QuadBatch, GamePicture; GpuBuffer and GpuImage for every class before | landed 2026-12-22, proven the same way (notes of 3b to 7: P/dev/agents/nglvk-oop/STEPS-3B-TO-7.md) |
| 8 to 15 | not started |

Line numbers in this plan and in the appendix are those of the one-file version (md5 8312a866). Each part's first
line says which of those lines it holds, so `name@line` in the appendix still finds the function.

## 1. What is live, and who else holds edits

- Live: P/ngl_vk/src/ngl_vk.c, md5 8312a866, 14,443 lines, last changed 12-15 20:37 PT (the ngl-vk-fixes lane).
  ngl_vk.h is e20b6f1d (2,069 lines, 172 KB, mostly comments). Every recent lane copy on W is this file or the one
  before it (7e9f5936).
- Unlanded edits to these files, found by md5 on W (the rexglue-native folder timed out and was not fully searched):
  1. "Prefer GPU" edit (W/native1201/gpu0370/ngl_vk/b, patch ngl_vk-0370-prefer-gpu.diff, 12-14). Not in live.
     Touches choose_gpu, so it meets GpuDevice in step 3.
- The CoD3 module split thread holds none and adds no renderer call without asking this lane (agreed 12-21).
- Consumers found (CMake files naming it; there may be more through xplat's finder): bro, fh, CoD3 (recomp + mp),
  CoD2 (+ mp), CoD4 (+ mp), WaW. BRO and FH call it from C.
  FH also compiles ngl_vk_low.c (1,480 lines, the lower layer WaW and CoD4 use) into the game itself.

## 2. What the file is today (measured, scripts in survey/)

- 403 functions: 122 public (ngl_vk.h), 281 internal. 11,798 lines are function bodies.
- State: one unnamed block `vk` with 414 fields (zeroed by ngl_vk_shutdown), plus 73 loose file-level variables
  that survive shutdown on purpose (settings a game asks for before the renderer starts, such as msaa_wanted).
- Five functions hold a fifth of the code: draw_recorded 634 lines, draw_meshes 432, make_mesh_pipeline_parts 365,
  ngl_vk_shutdown 295, place_draw_lights 294.
- No threads, no asserts, no __LINE__, no libm calls, no designated initialisers or compound literals. Compiled as
  C++ unchanged it gives 35 errors with g++ and 45 with clang++ (the Windows compiler is llvm-mingw clang): pointer
  casts from void*, one struct declared inside another, one repeated prototype. So the language switch is cheap
  and has no hidden lifetime traps.
- Per-game builds differ by one define (CoD3 builds with NGL_VK_GRASS_SIZED) and by _WIN32 in two places.

## 3. Decisions

**The C interface stays exactly as it is.** include/ngl_vk.h keeps every name, signature and struct layout, with C
linkage. Inside, each of the 122 functions becomes a one-to-three line `extern "C"` forwarder in src/c_api/ that
calls the one Renderer object. Why: BRO and Finest Hour are C callers and must not change; one interface means one
thing to prove; no C++ type, exception or object lifetime crosses the boundary (callbacks stay plain C function
pointers). A C++ interface for the C++ games can be added later on top without changing behaviour.

**One Renderer object.** The C interface has no handle, so c_api holds the single instance. Each class keeps the
split the file has today: device objects are reset on shutdown, settings asked for earlier are kept. Start values
(for example draw light limit 0xFFFFFFFF, anisotropy 1.0, window fit ASPECT) become member initialisers.

**Three lifetimes, kept apart: device, frame, view** (coordinator note 12-21, after the owner asked about split
screen). Every class sorts its state by how long it lasts: what lives as long as the device (images, pipelines,
samplers), what is asked for one frame (the draw list, this frame's settings), and what belongs to one player's
view (its rectangle, camera constants, shadow map, glow, tint, afterimage, grass patches, far fade).
Today a view is not a thing in the code. It is six separate sets of fields with their own limits
(NGL_VK_GRASS_VIEWS, NGL_VK_SUN_SHADOWS, NGL_VK_GLOW_VIEWS, NGL_VK_POST_VIEWS, NGL_VK_BLANKET_RECTS, the far fade
quarters), a "which view do the setters write now" cursor (post_view_plus1), a scissor on every mesh draw, and view 0
held in different fields from views 1 to 3 (grass_set against grass_extra_sets, shadow_view against shadow_views).
In the classes each becomes a small per-view struct inside its owner (Grass::View, SunShadows::View, Glow::View,
PostEffects::View, DepthOfField::View), every one indexed by the same view number, with view 0 the same type as
the rest, and no view's code reads another view's entry. FrameRecorder's pass list says for each pass whether it
runs once a frame or once a view. Nothing is skipped, shared or run in parallel now: that changes behaviour and
needs its own proof. The split only makes sure it can be done later without untangling state again. The C
interface keeps its shape (the view-numbered setters stay as they are).

**C++ subset.** C++17, built with -fno-exceptions -fno-rtti, no iostream. Classes with clear owners, no
inheritance except one small interface (SizedResources). Failure paths stay explicit return values as today,
because several callers act on a failed grow (for example shadow_grow_failed).

**Linking for the C games.** The project already does this once: inputkit is "C++ inside with a C interface, so
the program links as C++" (bro/CMakeLists.txt:206, fh/CMakeLists.txt:172, both unconditional). ngl_vk follows the
same pattern, so BRO and FH need no new link step. Checked in step 2: no new DLL in either .exe's import table.

**Files.** src/<group>/<class>.h and .cpp, one class per pair, target size under about 400 lines each:
device/, window/, target/, textures/, scene/, post/, debug/, frame/, c_api/. Names are plain words for what the
thing is (SunShadows, WindowFit, TextureStore). The reason comments move with their code; lane tags stay on moved
code and are shortened only where a function is rewritten.

**One object file, as today.** The class files are separate files to read and edit, and each .h and .cpp must
compile on its own (checked at every step), but the library is still built from the one source ngl_vk.cpp, which
includes them in order. Why: every tool that relinks a game replaces exactly one renderer object (build_cod3.py,
the frozen release trees, the lane's proof tools); the compiler keeps inlining across the classes as it does
across the parts today, so frame time has no reason to move; and the code of a step can still be compared with
the code before it, function by function. Whether to build the classes as separate objects is a question for
after step 15, with its own frame time proof.

**Classes are private to that one object file.** Every class sits in an unnamed namespace, as every function of
the parts is `static` today. Measured on 2026-12-22 by taking `static` off the 308 function lines: gcc's code grew
from 247,212 to 262,796 bytes and clang's from 218,696 to 237,708, because functions that had been inlined into
their one caller were kept as separate functions too, and the mesh list function (`ngl_vk_set_meshes`), which runs
for every mesh of every frame, went from one 12.6 KB function to a 1.8 KB one that calls out.

**How a class file reads.** `//` comments and `#pragma once`; the class in PascalCase, its functions in
snake_case as the renderer's functions are, its own data with a trailing underscore (`began_ns_`); the reasons
and lane tags that stood on the moved code stay with it. A class is handed what it needs (the pipeline cache gets
the device when it begins) and does not reach into the renderer's shared state, so that it compiles by itself. The object is initialized
data, not zeroed memory, because its classes hold pointers to each other: every byte in it is a byte in each
game's executable. So a class allocates a large table when it is needed instead of holding it as a plain member.
The one `Renderer` object (`src/renderer.h`) owns the classes, and the remaining parts reach them through it
(`renderer.startup_log.step(...)`). A part file whose code has all moved keeps two lines saying where it went.

**Compile flags.** Switching a file from C to C++ changes which global flags apply to it (CMAKE_C_FLAGS versus
CMAKE_CXX_FLAGS differ per game). Step 2 records the real compile line of ngl_vk for each game and platform before
and after (done: only the language changes). The language level is pinned on the ngl_vk target in step 2. The float
contraction flag is pinned in step 2b, because it changes the code clang makes (lane notes, step 2).

## 4. The classes

Entanglement = state fields of other classes its functions touch today (device and target basics left out).
"Move" = functions become methods almost unchanged. "Rewrite" = the shape changes, the Vulkan calls do not.

| Class | Owns | Lines | Public calls | Entangled | How |
|---|---|---|---|---|---|
| GpuDevice | instance, GPU, device, queue, command buffer, fence; makes buffers, images, shaders, barriers | 588 | 6 | used by 27 | move |
| GpuBuffer, GpuImage | a buffer or an image with its memory: one thing to make and one to destroy (needed by every class that holds one; since step 7) | 28 | 0 | 0 | new |
| StartupLog | the timed start log | 61 | 0 | 0 | move |
| PipelineCacheFile | pipeline cache file and its settings | 237 | 3 | 0 | move |
| DeviceLossProbe | the "F1" device-lost debug probe | 394 | 1 | 5 | move |
| GrassTwin | the probe's second way to draw the grass, from plain buffers (found to be its own thing at step 4) | in the row above | 0 | 5 | move |
| WindowFit | fit and scaling choice, the fit rectangle maths | 71 | 5 | 3 | move |
| WindowOverlay | the game's overlay drawn on the window image | 117 | 1 | 4 | move |
| WindowReadback | reading the window picture back | 117 | 2 | 6 | move |
| WindowColorTable | the color table between the picture and the window | 126 | 1 | 9 | move |
| ColorTablePass | drawing a picture through a color table, for the window's and for PictureOutput's (found to be one thing at step 6) | 250 | 0 | 3 | split out of the two |
| WindowSharpening | CAS and FSR passes | 237 | 1 | 8 | move |
| Swapchain | surface, swapchain, present mode; the only class that touches them | 415 | 4 | 2 | move |
| WindowCopy | the end of a shown frame: the picture to its place in the window, in the order of the classes above (was part of WindowPresenter) | 202 | 0 | 8 | rewrite (158-line copy cut by scaling kind) |
| FramePresenter | submitting the frame and showing it | 100 | 0 | 20 | move |
| RenderTarget | colour and depth target, its passes, readback | 334 | 8 | 6 | move |
| MsaaTarget | multisampled images, depth resolve, pipeline twins | 738 | 4 | 13 | move, then split builder from twins |
| SizedResources | interface: make a new sized set, switch to it, or drop it | 105 | 0 | 16 | rewrite (replaces the X-macro lists) |
| PictureOutput | the finished picture for a program that shows the frames itself (was OutputPass) | 174 | 1 | 17 | move |
| Samplers | the samplers every texture is read through | 410 with the next four | 0 | 1 | move |
| DrawFilters, DrawAddressing, DrawSampling | the filter, the edges and the sampling a draw asks for itself, each with its descriptor sets (TextureSetTable) | in the row above | 2 | 3 | move, one table class for all three |
| Anisotropy | the player's anisotropic filtering, also changed live | in the row above | 3 | 3 | move |
| TextureNumbers | which texture numbers are in use, given back or free (planned as TexturePool) | 174 | 0 | 1 | move |
| TextureStore | the textures: making, rewriting, giving back, cube maps | 693 with the next three | 15 | 8 | move, split uploads out |
| TexturePixels, StagingBuffer, TextureUploads | the pixels a game hands over, the buffer they are copied from, the copy into the image | in the row above | 0 | 2 | split out of TextureStore |
| PictureSets, SolidPicture | descriptor sets that hand a shader one picture; the one-texel picture shown for a missing one | in the row above | 0 | 2 | split out of TextureStore |
| LastFrame | waiting for the frame on its way, and what is read then (was finish_frame) | 20 | 0 | 4 | move |
| QuadBatch | a frame's 2D quads: their corners, the runs they are drawn in, their two pipelines | 175 with the next | 2 | 3 | move |
| GamePicture | the picture a game hands over as pixels, and its pipeline | in the row above | 0 | 2 | split out of QuadBatch |
| MeshStore | the meshes: making them, giving them back, drawing one | 272 with the next three | 7 | 4 | move |
| GeometryBuffers | vertex and index memory on the GPU, the copies into it | in the row above | 0 | 3 | split out of MeshStore |
| MeshNumbers, MeshRoom | the books of the mesh numbers and of the room in that memory (was src/ngl_vk_meshpool.h, plain C) | in the row above | 0 | 0 | rewrite (proven by the same random steps on both) |
| FrameCorners | corners for one frame alone: the skinned meshes' | in the row above | 1 | 1 | split out of MeshStore |
| MaterialKinds | what a mesh draw is made of, told once for a draw as a `Material` instead of by 18 separate tests | 113 | 0 | 3 | rewrite |
| SeaWater | the sea as World at War draws it: a far sheet and moving tiles, their two pipelines | 420 | 0 | 2 | written as a class (scene/sea_water.h, 2026-12-22) |
| CutOuts | closed shapes that the sea stays out of: a picture of marks, its pass and pipeline | 260 | 0 | 1 | written as a class (scene/cut_outs.h) |
| SceneCopy | the opaque scene's picture, for what shows it through itself | 60 | 0 | 0 | written as a class (scene/scene_copy.h, 2026-12-22) |
| HeightFog | a draw's fog that thins with height, into its slot | 25 | 0 | 0 | written as a class (scene/height_fog.h, 2026-12-23) |
| GrowingBuffer | a buffer the CPU fills anew for each frame, as large as a frame has needed | 35 | 0 | 0 | written as a class (device/growing_buffer.h, 2026-12-22) |
| GpuFrameTimer | the time the GPU worked on each frame and each part of it, from time stamps | 160 | 0 | 0 | written as a class (device/gpu_frame_timer.h, 2026-12-23) |
| DepthDirection | which way the scene's depth runs and what follows from it | 77 | 1 | 0 | move |
| ShownPicture | the picture at the size it is shown at, when the scene is drawn at another size (ngl_vk_set_scene_scale): takes the finished scene, scaled, and the quads go over it | 230 | 2 | 0 | written as a class (post/shown_picture.h, 2026-12-23) |
| FullscreenPipelines | the pipelines of every pass over the whole picture | 140 | 0 | 3 | move |
| MeshPipelines | the mesh pipelines | 853 | 3 | 27 | rewrite (a table of recipes, not 20 named fields) |
| DrawLights | per-draw light slots, tint, wind, alpha tests | 512 | 2 | 4 | move, cut place_draw_lights by material |
| MeshDrawList | the frame's draws and the mesh pass | 808 | 9 | 61 | rewrite (draw_meshes cut into passes) |
| SunShadows | shadow maps, their pass and sets, soft depth | 581 | 4 | 26 | move |
| LampLights | the lamps' rows, their shadow maps in one picture, the casters' list | 330 | 1 | 4 | written as a class (scene/lamp_lights.h, 2026-12-22) |
| Grass | grass patches, pipelines, draw | 419 | 6 | 11 | move |
| CamoPaint | paints a gun with its camo before it is lit (was Camo, which laid it over the finished gun) | 166 | 2 | 11 | rewrite, done |
| EffectLayer | effect layer images, pass, pixel count query | 241 | 4 | 15 | move |
| DepthOfField | blur images and passes, blanket rectangles | 225 | 3 | 9 | move |
| PostEffects | tint, film, motion blur history, afterimage | 419 | 10 | 11 | move, then split afterimage out |
| Glow | sky glow | 257 | 2 | 14 | move |
| Bloom | IW bloom | 84 | 1 | 12 | move |
| ScreenWarp | heat warp | 175 | 1 | 12 | move |
| DepthProbe | depth read at points | 142 | 2 | 4 | move |
| PixelProbe | one-pixel fragment probe (debug; was "zprobe") | 132 | 2 | 3 | move |
| FrameRecorder | records one frame: the passes in order | 1,060 | 5 | reads all | rewrite (draw_recorded becomes an ordered pass list) |
| Renderer | owns every class; start, resize, shutdown | new | 0 | reads all | rewrite (make_drawing, shutdown and set_target_size dissolve into each class's create, resize, destroy) |

Each class's public interface is its public C calls as methods (same arguments) plus create/destroy, and for sized
classes the SizedResources three. Cross-class reads become small const accessors; the appendix lists which.

## 5. Order, least to most entangled

One proof job per step. Leaves and the foundation first, the functions that touch everything last.

0. Safety net, no renderer change: freeze the baseline; build the frame replay check (section 6).
1. Plain split, still C: ngl_vk.c into 46 ordered parts (src/parts/NN_topic.inc), ngl_vk.h into topic headers
   that ngl_vk.h includes. Proof: preprocessed text identical for Linux and Windows, with and without the grass
   define, so the compilers see the same input; identical binary needs no new gameplay run.
2. Language switch: the same parts compiled as C++ with the 35 to 45 small fixes; CMake and flags as in section 3.
   2b. `-ffp-contract=off` on the ngl_vk target, proven together with step 3.
3. Foundation: Renderer shell, c_api forwarders, GpuDevice, StartupLog, PipelineCacheFile.
4. Leaves: WindowFit, DepthProbe, PixelProbe, DeviceLossProbe, GrassTwin.
5. Textures: Samplers, TextureNumbers, TextureStore. Then MaterialKinds, whose tests ask what a draw's textures are
   (moved here from step 4), and the shared xplat helpers with their first users.
6. Window: WindowOverlay, WindowReadback, WindowColorTable, WindowSharpening, Swapchain, WindowCopy, PictureOutput
   (moved here from step 8), and two that they and the later steps need: DepthDirection, FullscreenPipelines.
7. QuadBatch and GamePicture, MeshStore with GeometryBuffers, MeshNumbers, MeshRoom and FrameCorners; and one type for a buffer
   with its memory and one for an image (GpuBuffer, GpuImage), used by every class made before.
8. Post: Bloom, Glow, ScreenWarp, DepthOfField, PostEffects.
9. EffectLayer, Grass. (CamoPaint, once Camo, landed ahead of this step.)
10. DrawLights, SunShadows.
11. RenderTarget, MsaaTarget, SizedResources (the all-or-nothing resize is kept: make everything new, switch only
    if all of it was made, otherwise free the new and keep the old).
12. MeshPipelines.
13. MeshDrawList.
14. FramePresenter, FrameRecorder and Renderer start, resize, shutdown (destroy order kept as in ngl_vk_shutdown
    today).
15. Remove the empty `vk` block; ngl_vk_low.c to classes; update README and docs/NATIVE_RENDERER.md.

## 6. Proof for each step

1. Builds clean with gcc and clang with every warning on, and each class file compiles by itself
   (dev/agents/nglvk-oop/tools/check_class_files.py).
2. The Vulkan call check (tests/vulkan_call_trace, `compare_versions.py`): the version before the step and the one
   after it make the same Vulkan calls, in the same order, with the same data, in every way a game starts the
   renderer and over recorded frames of Big Red One and Call of Duty 3. It needs no graphics card and no game. A step
   that means to change calls names them.
   Besides the starts and the recordings it draws made-up games: 38 random but repeatable programs that call
   everything the interface offers, 19 of them with a driver that refuses memory or a new object now and then, eleven
   in a window that is resized, minimized or lost all the time (seven have both). They reach 90 % of the renderer's
   lines; the recording of Big Red One and the starts alone reach 54 %.
3. Frame replay (tests/frame_replay): a recording build of a game writes every call at ngl_vk.h and its data from real
   play to a file once; a player makes the same calls to any version. It feeds the check above, and on a graphics card
   it compares the pictures. It does not reach a game's own device, the window classes (the check's own starts do) or
   the second interface the IW games draw through (ngl_vk_low.h).
4. A part no recording reaches gets a small test of its own first (as tests/pipeline_cache_file).
5. Gameplay through runq.sh at 5, 10, 20, 30, 60, 144 fps and uncapped, Linux and Wine, once for each landing; several
   steps proven by 1 to 4 can land together. CoD3 and BRO at every landing; FH, CoD2, CoD4 and WaW when a step
   touches the start, the window, the target's size or the shutdown.
6. Frame time compared with the baseline at steps 2, 13 and 14, because cutting one file into many changes what
   the compiler inlines. If a hot path slows, the small hot helpers go inline in headers.

## 7. Shared helpers (agreed with the CoD3 module split thread, 12-21)

Home: P/xplat/include/xplat/, header-only, namespace xplat. This lane writes SayOnce (41 "said once" flags in
ngl_vk), a growable array whose caller handles a failed grow, and the 4x4 matrix inverse (kept in the exact
operation order, since CoD3's results must stay bit-identical if ngl_side ever uses it). Guest reads, Solid and
Census stay with CoD3. No clock is written here.

## 8. Found while reading, not fixed

- ngl_vk reads its own timer: now_ns in finish_frame and apply_anisotropy, and the start log in three places.
  The owner's rule is one shared clock per game. To raise with the clock's owner (cutscene sound thread).
- The ngl-vk-fixes lane landed the live file on 12-15 with builds and validation but, by its own note, without the
  windowed five-cap gameplay runs. Step 0's baseline runs will cover it.
- ngl_vk's CMakeLists sets no float flags of its own; it inherits each game's. No fused instruction exists today
  (no game asks for a CPU level that has one); pinned in step 2b, which also covers ARM64.
- The "F1" probe is marked "PRIVATE, not for landing" in its own comment but is in the live file.

## 9. What this plan does not cover

- A recording does not reach the window classes. The call check's own programs do, with a hidden window; how a real
  display behaves is shown by the windowed play rows and the window read-back.
- macOS: untested, no Mac. Nothing here blocks it (no new platform code).
- The RELEASE copy is older (40ecf8dc) and is left to the release lane.
