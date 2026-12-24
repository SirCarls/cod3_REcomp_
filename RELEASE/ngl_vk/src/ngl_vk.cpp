/* NGL on Vulkan: the presenter (see ../include/ngl_vk.h).
 *
 * One render pass draws a picture into the target: the picture is copied into a sampled image, one triangle covering
 * a viewport scaled to the picture's shape samples it, and the target is copied into a buffer the host can read.
 * Every draw waits for the GPU to finish, which is simple and fast enough for one 640 x 480 picture a frame; the
 * renderer proper will keep frames in flight.
 *
 * 2D quads (ngl_vk_draw_quads) go through the same pass with a second pipeline: triangles in the game's screen pixels,
 * alpha-blended in the order given, each its texture (or the frame's picture) times its color, or its color alone.
 * Textures (ngl_vk_texture) are made once, each with its own descriptor set; the draw binds each run of triangles'
 * set in turn.
 *
 * 3D meshes (ngl_vk_mesh, ngl_vk_set_meshes) are drawn in the same pass before the quads, with a depth buffer: each
 * mesh's corners and triangles are copied once into two large host-visible buffers, and each draw pushes its world
 * and view-projection matrices (Direct3D's, row by row, which a GLSL mat4 reads as the transpose, so the shader's
 * matrix * vector is Direct3D's vector * matrix). A mesh is drawn with its base texture (its descriptor set as set 0;
 * the coordinates wrapped in the shader, since the sampler clamps for the quads) or in a color its tint picks, and
 * lit by its lightmap (set 1), its corners' colors, or one fixed light; the game's own shaders come later.
 *
 * The sun's shadow (ngl_vk_set_sun_shadow): before the main pass, a depth-only pass draws the frame's shadow casters
 * into a 2048 x 2048 map through the light's view-projection; mesh draws read it through set 3 (the map with a
 * comparing sampler, and a uniform buffer taking the camera's clip space to the light's), and the shadowed ones dim
 * their first light where a caster is nearer the sun.
 * [rexglue-native thread2] 2026-11-24 split: ngl_vk_set_sun_shadows gives each split-screen view its own map (up to
 * NGL_VK_SUN_SHADOWS, layers of one image, each with its own set 3); a draw's shadow_caster and sun_shadowed numbers
 * pick its map. ngl_vk_set_sun_shadow is map 0 alone, recorded exactly as the one map was (draw_shadow, draw_meshes).
 *
 * With a window (ngl_vk_set_window), the instance gets the window system's extensions, the GPU's queue must be able to
 * show on the window's surface, and the device gets VK_KHR_swapchain. Each draw then acquires a swapchain image before
 * recording, and after the target is copied out for the host it is blitted into that image, scaled to fit and centered
 * on black; the submit waits for the image and signals that image's own semaphore, which the present waits for. The
 * draw still waits for the GPU, so one acquire semaphore is enough. A window that changes size (or a present that says
 * the swapchain is out of date) makes the swapchain again at the next draw.
 *
 * On someone else's device (ngl_vk_init_on_device, Call of Duty 3's: the SDK presenter's) there is no window of ngl_vk's
 * own. ngl_vk_output then draws the target into the owner's image, through the game's gamma table, on the same queue
 * after the draw; each use of that queue is held through the owner's lock. With ngl_vk_set_readback(0) the target is
 * not copied out for the host at all.
 *
 * [rexglue-native] 2026-11-09: the Vulkan loader is opened when ngl_vk starts, not linked (ngl_vk_functions.h), so the
 * same code builds for Windows with llvm-mingw and runs where vulkan-1.dll is; without a loader ngl_vk_init fails. */
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
/* [rexglue-native] 2026-11-09: vulkan.h's types only; its functions are ngl_vk_functions.h's pointers of the same names */
#ifndef VK_NO_PROTOTYPES
#define VK_NO_PROTOTYPES
#endif
#include <vulkan/vulkan.h>

#include "ngl_vk.h"
#include "ngl_vk_meshpool.h"  /* [native1201] 2026-12-01 H2c: mesh numbers and room, meshes given back one by one */
#include "ngl_vk_backend.h"  /* [acct2-bro] 2026-11-08: a lower layer records frames on ngl_vk's device */
#include "ngl_vk_functions.h"  /* [rexglue-native] 2026-11-09: the Vulkan loader, opened at run time */
#include "ngl_vk_pcache.h"     /* [rexglue-native thread2] 2026-12-07 vkcache: the pipeline cache's file */

/* The renderer's code is in the parts below. They are one translation unit, read in this order, exactly as
 * the single file was: nothing was reordered or rewritten when it was cut up (step 1 of the conversion to C++
 * classes; the plan is ngl_vk/docs/MODULE-MAP.md).
 *
 * Since step 2 this file is compiled as C++ (it was ngl_vk.c). The code is still the C it was: step 2 changed
 * the language it is compiled as and nothing else. What games call stays C (ngl_vk.h is extern "C"). */
#include "parts/01_shader_code.inc"                              /* the SPIR-V of every shader */
#include "parts/02_limits_and_formats.inc"                       /* the sizes, formats and bit layouts used throughout, and the CHECK macro */
#include "parts/03_renderer_state.inc"                           /* all of the renderer's state: the big `vk` block and the settings kept across a restart */
#include "parts/04_depth_direction.inc"                          /* which way depth runs (normal or reversed) and what follows from it */
#include "parts/05_gpu_resources.inc"                            /* making buffers, images and shaders, choosing the GPU, the command buffer */
#include "parts/06_startup_log.inc"                              /* the wall clock two later parts time their waits with */
#include "renderer.h"                                            /* the Renderer and the classes it is made of */
namespace { Renderer renderer; }                                 /* the one renderer of this process */
#include "device/monotonic_clock.cpp"                            /* a clock that only runs forward */
#include "device/startup_log.cpp"                                /* the timed log of the renderer's start */
#include "device/pipeline_cache_file.cpp"                        /* the pipeline cache kept in a file between runs */
#include "parts/08_device_loss_probe.inc"                        /* the F1 debug probe that reports why a device was lost */
#include "parts/09_frame_submit.inc"                             /* submitting a frame, waiting for the GPU, making the device */
#include "parts/10_window_swapchain.inc"                         /* the window: its surface, swapchain and present mode */
#include "parts/11_target_passes.inc"                            /* the render passes of the picture's two halves */
#include "parts/12_msaa_target.inc"                              /* multisampling: its images, passes and depth resolve */
#include "parts/13_render_target.inc"                            /* the picture being drawn into and its depth */
#include "parts/14_pipeline_builders.inc"                        /* building a pipeline, and the 2D quad pipelines */
#include "parts/15_sun_shadow_build.inc"                         /* the sun's shadow maps: images, pass and sets */
#include "parts/16_geometry_staging.inc"                         /* vertex and index memory on the GPU and the copies into it */
#include "parts/17_startup_settings.inc"                         /* settings a game chooses before or between frames (anisotropy, MSAA, scale) */
#include "parts/18_msaa_pipeline_twins.inc"                      /* the multisampled twins of the mesh, water and layer pipelines */
#include "parts/19_mesh_pipelines.inc"                           /* the mesh pipelines */
#include "parts/20_grass.inc"                                    /* grass: pipelines, patches and drawing */
#include "parts/21_mesh_store.inc"                               /* mesh numbers and their room in the vertex and index memory */
#include "parts/22_material_kinds.inc"                           /* questions about one draw: is it skin, metal, water, glass and so on */
#include "parts/23_draw_lights.inc"                              /* each draw's lights, tint, wind and alpha tests written for the shader */
#include "parts/24_mesh_list.inc"                                /* taking the frame's list of mesh draws from the game */
#include "parts/25_sun_shadow_maps.inc"                          /* the sun's shadow maps per view, the far fade and related settings */
#include "parts/26_mesh_draw_push.inc"                           /* what one mesh draw pushes to the shader; the shadow, camo and grass draws */
#include "parts/27_samplers.inc"                                 /* samplers by filter, address mode and anisotropy */
#include "parts/28_mesh_draw_pass.inc"                           /* drawing the frame's meshes */
#include "parts/29_pictures_and_texture_pool.inc"                /* the whole-screen picture, and reuse of freed texture numbers */
#include "parts/30_textures.inc"                                 /* textures: making, uploading, rewriting, cube maps, forgetting */
#include "parts/31_effect_count_and_camo.inc"                    /* the empty cube map, the effect pixel count and the camo pipelines */
#include "parts/32_startup.inc"                                  /* starting the renderer on its own device or a borrowed one */
#include "parts/33_window_copy.inc"                              /* image layout changes, and copying the picture to the window */
#include "parts/34_depth_probe.inc"                              /* reading depth back at chosen points */
#include "parts/35_depth_of_field.inc"                           /* depth of field and the menus' blur */
#include "parts/36_tint_and_effect_layer.inc"                    /* the tint pass's images and the effect layer */
#include "parts/37_glow_bloom_warp.inc"                          /* sky glow, bloom and the heat warp */
#include "parts/38_post_settings.inc"                            /* settings of the post effects (tint, film, motion blur, afterimage) */
#include "parts/39_post_copies.inc"                              /* the copies the post effects need, and recording glow and depth of field */
#include "parts/40_submit_and_show.inc"                          /* ending a frame: submit it and show it in the window */
#include "parts/41_zprobe_and_depth_direction.inc"               /* the one-pixel debug probe and switching the depth direction */
#include "parts/42_frame_recording.inc"                          /* recording one whole frame */
#include "parts/43_frame_calls.inc"                              /* the frame calls a game makes (begin, end, draw quads) and the backend */
#include "parts/44_output_pass.inc"                              /* the final picture drawn into an image owned by someone else */
#include "parts/45_window_ramp_and_sharpening.inc"               /* the window's colour table and its sharpening passes */
#include "parts/46_target_resize.inc"                            /* changing the picture's size while running */
#include "parts/47_shutdown.inc"                                 /* shutting the renderer down */
