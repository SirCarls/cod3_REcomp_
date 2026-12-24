# ngl_vk as readable C++ classes: module map (2026-12-21)

Every function and state field by class, with line numbers: APPENDIX-functions.md (beside this file).

## 0. Progress

| Step | State |
|---|---|
| 1 plain split of ngl_vk.c | landed 2026-12-21: 47 parts in src/parts/, object code identical on Linux and Windows |
| 1b ngl_vk.h into topic headers | landed 2026-12-21: 9 headers in include/ngl_vk/, same declarations for every compiler, renderer object code identical |
| 2a source valid as C and as C++ | landed 2026-12-22: 21 small edits in 10 parts, still compiled as C, object code identical on Linux and Windows |
| 0 frame replay check and baseline runs | not started |
| 2 compile as C++ | measured in 7 build trees (same names, data, calls, float work and texts; 4 kinds of small difference read and harmless); gameplay runs at 7 frame rates on Linux and Wine in progress |
| 3 to 15 | not started |

Line numbers in this plan and in the appendix are those of the one-file version (md5 8312a866). Each part's first
line says which of those lines it holds, so `name@line` in the appendix still finds the function.

## 1. What is live

- Live: ngl_vk/src/ngl_vk.c, md5 8312a866, 14,443 lines, last changed 12-15.
  ngl_vk.h is e20b6f1d (2,069 lines, 172 KB, mostly comments).
- Consumers found (CMake files naming it; there may be more through xplat's finder): bro, fh, CoD3 (recomp + mp),
  CoD2 (+ mp), CoD4 (+ mp), WaW. BRO and FH call it from C.
  FH also compiles ngl_vk_low.c (1,480 lines, the lower layer WaW and CoD4 use) into the game itself.

## 2. What the file is today (measured)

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

**Three lifetimes, kept apart: device, frame, view.** Every class sorts its state by how long it lasts: what lives as long as the device (images, pipelines,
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
thing is (SunShadows, WindowFit, TexturePool). The reason comments move with their code.

**Compile flags.** Switching a file from C to C++ changes which global flags apply to it (CMAKE_C_FLAGS versus
CMAKE_CXX_FLAGS differ per game). Step 2 records the real compile line of ngl_vk for each game and platform before
and after, and pins optimisation and float flags on the ngl_vk target itself so no game's defaults decide them.

## 4. The classes

Entanglement = state fields of other classes its functions touch today (device and target basics left out).
"Move" = functions become methods almost unchanged. "Rewrite" = the shape changes, the Vulkan calls do not.

| Class | Owns | Lines | Public calls | Entangled | How |
|---|---|---|---|---|---|
| GpuDevice | instance, GPU, device, queue, command buffer, fence; makes buffers, images, shaders, barriers | 588 | 6 | used by 27 | move |
| StartupLog | the timed start log | 61 | 0 | 0 | move |
| PipelineCacheFile | pipeline cache file and its settings | 237 | 3 | 0 | move |
| DeviceLossProbe | the "F1" device-lost debug probe | 394 | 1 | 5 | move |
| WindowFit | fit and scaling choice, the fit rectangle maths | 71 | 5 | 3 | move |
| WindowOverlay | the game's overlay drawn on the window image | 117 | 1 | 4 | move |
| WindowReadback | reading the window picture back | 117 | 2 | 6 | move |
| WindowColorRamp | the window's colour table pass | 124 | 1 | 9 | move |
| WindowSharpening | CAS and FSR passes | 237 | 1 | 8 | move |
| Swapchain | surface, swapchain, present mode | 207 | 4 | 2 | move |
| WindowPresenter | copy to the window image, submit and show | 311 | 0 | 34 | rewrite (158-line copy cut by scaling kind) |
| RenderTarget | colour and depth target, its passes, readback | 334 | 8 | 6 | move |
| MsaaTarget | multisampled images, depth resolve, pipeline twins | 738 | 4 | 13 | move, then split builder from twins |
| SizedResources | interface: make a new sized set, switch to it, or drop it | 105 | 0 | 16 | rewrite (replaces the X-macro lists) |
| OutputPass | final picture for a borrowed device | 242 | 1 | 17 | move |
| Samplers | filter, address and anisotropy samplers | 410 | 5 | 6 | move |
| TexturePool | reuse of freed texture numbers | 174 | 0 | 11 | move |
| TextureStore | textures, uploads, cube maps, block formats | 693 | 15 | 8 | move, split uploads out |
| QuadBatch | 2D quads and the whole-screen picture | 175 | 2 | 3 | move |
| MeshStore | vertex and index memory, staging, mesh numbers | 272 | 7 | 4 | move |
| MaterialKinds | "what kind of draw is this" tests, no state | 113 | 0 | 3 | move |
| MeshPipelines | the mesh pipelines and depth direction | 853 | 3 | 27 | rewrite (a table of recipes, not 20 named fields) |
| DrawLights | per-draw light slots, tint, wind, alpha tests | 512 | 2 | 4 | move, cut place_draw_lights by material |
| MeshDrawList | the frame's draws and the mesh pass | 808 | 9 | 61 | rewrite (draw_meshes cut into passes) |
| SunShadows | shadow maps, their pass and sets, soft depth | 581 | 4 | 26 | move |
| Grass | grass patches, pipelines, draw | 419 | 6 | 11 | move |
| Camo | camo pipelines and draw | 166 | 2 | 11 | move |
| EffectLayer | effect layer images, pass, pixel count query | 241 | 4 | 15 | move |
| DepthOfField | blur images and passes, blanket rectangles | 225 | 3 | 9 | move |
| PostEffects | tint, film, motion blur history, afterimage | 419 | 10 | 11 | move, then split afterimage out |
| Glow | sky glow | 257 | 2 | 14 | move |
| Bloom | IW bloom | 84 | 1 | 12 | move |
| ScreenWarp | heat warp | 175 | 1 | 12 | move |
| DepthProbe | depth read at points | 142 | 2 | 4 | move |
| ZProbe | one-pixel fragment probe (debug) | 132 | 2 | 3 | move |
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
3. Foundation: Renderer shell, c_api forwarders, GpuDevice, StartupLog, PipelineCacheFile.
4. Leaves: WindowFit, MaterialKinds, DepthProbe, ZProbe, DeviceLossProbe, and the shared xplat helpers.
5. Textures: Samplers, TexturePool, TextureStore.
6. Window: WindowOverlay, WindowReadback, WindowColorRamp, WindowSharpening, Swapchain.
7. QuadBatch, MeshStore.
8. Post: Bloom, Glow, ScreenWarp, DepthOfField, PostEffects, OutputPass.
9. EffectLayer, Camo, Grass.
10. DrawLights, SunShadows.
11. RenderTarget, MsaaTarget, SizedResources (the all-or-nothing resize is kept: make everything new, switch only
    if all of it was made, otherwise free the new and keep the old).
12. MeshPipelines.
13. MeshDrawList.
14. WindowPresenter, FrameRecorder and Renderer start, resize, shutdown (destroy order kept as in ngl_vk_shutdown
    today).
15. Remove the empty `vk` block; ngl_vk_low.c to classes; update README and docs/NATIVE_RENDERER.md.

## 6. Proof for each step

1. Builds clean for Linux (gcc) and Windows (llvm-mingw clang) with warnings as errors on new files.
2. Frame replay: a recorder at the C interface writes every call and its data from real play (CoD3, BRO, FH, one
   IW game) to a file once, on the baseline. A player feeds that file to the old and the new library offscreen
   and compares every frame's pixels (ngl_vk_target_pixels) byte for byte, native and under Wine. Same calls in,
   same pixels out, in under a minute, at no frame rate. The existing validation and hazard tests
   (ngl_vk/tests) run with it.
3. Gameplay at 5, 10, 20, 30, 60, 144 fps and uncapped, Linux and Wine: CoD3 and BRO every step;
   FH, CoD2, CoD4 and WaW at steps 2, 6, 11 and 14.
4. Frame time compared with the baseline at steps 2, 13 and 14, because cutting one file into many changes what
   the compiler inlines. If a hot path slows, the small hot helpers go inline in headers.

## 7. Shared helpers

Home: xplat/include/xplat/, header-only, namespace xplat. They are SayOnce (41 "said once" flags in
ngl_vk), a growable array whose caller handles a failed grow, and the 4x4 matrix inverse (kept in the exact
operation order, since CoD3's results must stay bit-identical if ngl_side ever uses it). Guest reads, Solid and
Census stay with CoD3. No clock is written here.

## 8. Found while reading, not fixed

- ngl_vk reads its own timer: now_ns in finish_frame and apply_anisotropy, and the start log in three places.
  The rule is one shared clock per game.
- ngl_vk's CMakeLists sets no float flags of its own; it inherits each game's. Pinned in step 2.
- The "F1" probe is marked "PRIVATE, not for landing" in its own comment but is in the live file.

## 9. What this plan does not cover

- Window classes are not reached by the offscreen replay; they rely on windowed runs and the window readback.
- macOS: untested, no Mac. Nothing here blocks it (no new platform code).
