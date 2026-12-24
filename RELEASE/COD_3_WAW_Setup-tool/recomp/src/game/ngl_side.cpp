// cod3 - [acct2-bro] 2026-11-05 the frame's 2D (and a first try at its 3D) drawn natively by ngl_vk, beside the GPU
// emulation: steps 3 and 4 of dev/agents/acct2-bro/COD3-NGL-PLAN.md (owner 2026-11-05 09:11: "NGL renderer, BRO's
// way"). A check only: the game keeps drawing through the GPU emulation, and with cod3_debug_ngl_side off (the
// default) nothing here runs.
//
// With it on, every 10 s for the first 80 s (frames 600, 1200, ... 4800 counted from when it is turned on), at the
// start of nglListSend, the frame's NGL lists are read the way NGL's own back end walks them:
//   - scenes from the root (0x8290E9A8), each scene's children first (first child +0x2F8, next sibling +0x2F4);
//   - only scenes drawn to the 640x480 virtual screen (their color target, +0x328, has flag 0x2000 at +0x18; a scene
//     with no target counts too);
//   - per scene the opaque list (+0x334) in the order the quads came, then the blended list (+0x338) by its key,
//     largest first (Big Red One's order, std_InsertionSort_TranslucentNodes); both lists are pushed at their head, so
//     they are read backwards. Then a third list (+0x344, count +0x348) where 0x823F2DB0 puts the grass
//     (GrassRenderNode, vtable 0x8207B798; its Render, 0x823F79B0, calls 0x823F6DF0 with node +0x0C and +0x10).
//     A node: +0x00 its vtable (quads 0x82018020, strings 0x82018A20), +0x04 next, +0x08 key, +0x10 the quad's
//     0x68 bytes (four 0x14-byte vertices x, y, u, v, color; +0x60 the NGL texture).
//   - a string node (0x30 bytes, on the blended list): +0x0C the text, +0x10 the font, +0x14 x, +0x18 y, +0x1C z,
//     +0x20 / +0x24 the x and y scale, +0x28 the color; laid out the way Big Red One's nglBuildTextGlyphs does
//     (bro/src/ngl/ngl_font.c) from the font's glyph records (0x1C bytes a glyph: x, y, width, height, x and y
//     offsets, advance; CoD3's font layout is below, at kFontTexture).
// The quads and glyphs are drawn by ngl_vk (the library Big Red One's port draws everything with) into a 1280x720
// picture, the 640x480 screen stretched to it as the game does, saved as
// userdata/logs/screenshots/ngl-side-<frame>-vk.ppm, and the game's own screenshot of the same moment is asked for
// (report-*.png, named in the log). The first dump, and the first with a dozen quads or more, list every quad and
// string; each dump counts the other nodes in the lists (the 3D ones) by vtable.
//
// Textures are read from guest memory and decoded on the CPU, once each: the NGL texture's Direct3D texture (+0x14)
// carries a Xenos fetch constant at +0x1C (tiled bit and pitch, format and endianness, base address, size, swizzle).
// Formats 8888, DXT1, DXT2/3 and DXT4/5 are decoded (all the HUD and menus use in the census); others are drawn as
// their color alone and named once in the log. Tiled textures are untiled with the Xenos 2D tiling (as rexglue's and
// Xenia's texture code computes it). A texture 16 texels or less on a side with packed mips (fetch constant dword 5
// bit 11) keeps its top level 16 texels into the packed tile: down when it is wider than tall, else across.
//
// Step 4's first try at 3D: the generic surface nodes (kind 0x8201C3FC, Render 0x82143F70) drawn as meshes under the
// 2D, untextured (a color for each material) and lit by ngl_vk's fixed light, each scene with its own camera. What is
// read (runs acct2-bro-side6 and -side7):
//   - node +0x0C the object: its world matrix at +0x00 (Direct3D's 4x4, row-vector; its w column is left 0);
//   - node +0x10 the surface: +0x10 / +0x20 its box (smallest and largest corner, in its own space); at +0x40 and
//     +0x50 two buffers, each {Direct3D buffer, start, count, index size}. Which is which the buffer tells: a vertex
//     buffer's fetch constant (+0x18) has type 3 in its low two bits; an index buffer has its address there and its
//     size in bytes at +0x1C. +0x70 is taken as the vertex stride in bytes;
//   - the scene: +0x130 the projection, +0x170 the view, +0x1B0 their product (Direct3D's, row-vector). Only scenes
//     with a perspective camera are drawn. When the projection's depth runs backward (near 1, far 0), z is turned
//     over (w - z) for ngl_vk, whose depth runs near 0, far 1. +0x3D8..+0x3E4 and +0x3F0 its fog (FogWith), the way
//     Big Red One's nglSetFog keeps it (from 2026-11-05 13:50).
// A vertex's position is taken as three floats at its start; a surface whose first corners fall outside its box is
// left out, and every reason a surface is left out is counted in the log.
//
// cod3mp (side87) uses its own addresses for the same globals, vtables and functions (the decompile's tables, see
// kRootScene); the scenes' and nodes' offsets are the same NGL's in both programs.
//
// Direct3D's state at the draws (from 2026-11-05 13:00): after dumps 3 and 6 the next frames' draws read the device's
// shader constants (ngl_census.cpp's hooks on Direct3D's two draws call OnDraw); see kDevicePointer. The grass's
// draws save its shaders and vertex buffers (from 2026-11-05 15:40); see kGrassDrawReturn. The grass itself is drawn
// by ngl_vk's translation of the game's grass shaders (from 16:10); see GrassFor.

#include "game/ngl_side.h"
#include "game/native_input.h"  // [microstutter] LastReadNs
#include "game/window_pictures.h"  // [microstutter] 2026-12-21
#include "game/frame_gate.h"  // [rexglue-native thread2] 2026-12-15 solids at the send
#include "x360_native/layout/guest_view.h"
#include "x360_native/gpu/d3d_gamma.h"  // [x360-native-gpu-mem] 2026-12-16 shared X360 D3D gamma table
namespace cod3::post_effects {
int SceneView();  // [rexglue-native thread2] 2026-11-24 post_effects.cpp: whose view's scene is ending (-1: none)
}  // namespace cod3::post_effects

#include <algorithm>
#include <memory>
#include <array>
#include <atomic>
#include <bit>  // drawcut: std::bit_cast
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>  // rn42y
#include <condition_variable>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>  // rn47r
#include <map>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <source_location>  // [rexglue-native-mem] 2026-11-11: Readable()'s caller line
#include <string>
#include <system_error>
#include <thread>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#if defined(__linux__)
#include <pthread.h>  // side212: the worker's thread name and CPUs
#include <sched.h>
#include <unistd.h>
#elif defined(_WIN32)  // [rexglue-native] 2026-11-09: the same on Windows (WorkerMain), and the program's path
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

#include "game/addresses.h"  // side125: kActiveLocalClient (the depth of field's aim)
#include "game/console_math.h"
#include "game/console_places.h"
#include "game/guest.h"
#include "game/hd_textures.h"
#include "game/shadows.h"  // [rexglue-native thread2] 2026-12-07 lowspec: DynamicShadowsOff (ShadowFor)
#include "game/texture_loading/texture_loader.h"  // HD pictures made on worker threads
#include "game/texture_loading/texture_memory.h"
#include "game/native_memory.h"  // [memory-360] 2026-11-11, taken by [rexglue-native-render] rn48n: CheckGpuRead
#include "util.h"  // [rexglue-native-render] 2026-11-11 rn48h (from rexglue-native-settings): Utf8ToPath
#include "user_root.h"  // [rexglue-native-io] 2026-11-16: DataRoot (ScreenshotFolder)
#include "game/render_resolution.h"  // [rexglue-native] 2026-11-09: the native picture's size (ChooseTargetSize)
#include "game/ultrawide.h"  // [rexglue-native thread2] 2026-11-24: ShapeRatio, the picture's shape for the presenter
#include "game/screenshot.h"
#include "game/split_screen/upright_picture.h"  // [online-tests] 2026-12-22: CutToPart
#include "game/split_screen/view_owners.h"  // whose view each quarter of the picture is
#include "game/hud_area.h"  // [thread2 hudarea, land] MenuFit for the movie
#include "render/native_compare.h"  // [rexglue-native] 2026-11-09 rn33: the live A/B compare
#include "game/build_address.h"  // [waw-decomp] 2026-11-23: A(), this build's address of a USA address (discmap)
#include "game/slot_trace.h"  // [rexglue-native thread2] 2026-12-01 P16: the shared slots' debug lane
#include "game/menu_blur_watch.h"  // counts frames that lost a menu's blur
#include "game/post_effects.h"  // [rexglue-native thread2] 2026-12-01 P16 #10: ScaleQueuedEffect
#include "game/game_time.h"  // [forced-blur] the frame's time (ScreenEchoRate)
#include "game/anim_clock.h"  // [thread2 clockalign] 2026-12-07 debug: LastSceneMoment (cod3_debug_sway_trace)
#include "game/console_budgets.h"  // [rexglue-native thread2] 2026-12-01 tr8: the level's grass patch count
// [rexglue-native thread2] 2026-12-01 tr8: in both programs (cod3mp's addresses: model_light.h kMultiplayer,
// pass_values.h kProgram)
#include "game/model_light.h"  // [rexglue-native thread2] 2026-12-01 fix A phase 1: the game's model light, ported
#include "game/host_nodes.h"  // [thread2 widescreen] 2026-12-07: host render nodes (g::At routes their addresses)
#include "game/world_pass.h"  // [thread2 widescreen] 2026-12-07: the native world pass's host lists (TakeScene)
#include "game/material_values.h"  // [rexglue-native thread2] 2026-12-15: a draw's own material constants
#include "game/pass_values.h"  // [rexglue-native thread2] 2026-12-01 fix A phase A2: the pass values, ported
#include "game/render_fade.h"  // [rexglue-native thread2 vmalign] 2026-12-07 part B: the render-only fades
#include "game/tracer_native.h"  // [rexglue-native thread2 clocksweep b3] 2026-12-08: TracerDraws (campaign only)

#if defined(COD3_NGL_VK)
extern "C" {
#include "ngl_vk.h"
}
#include "game/ngl_camo.h"  // [acct2-bro] 2026-11-22 Camo lane: camos on the first-person guns (CamoLayer)
#include "game/ngl_gloves.h"  // [camo converter] 2026-12-22 the gloves: other games' first-person arms (FrontSceneArms)
#endif
#if defined(COD3_NGL_VK)  // side120: the presenter, to show the native picture in the window
#include <rex/runtime.h>
#include <rex/system/interfaces/graphics.h>
#include <rex/system/gpu_plugin.h>  // side124: the plugin's host backend (cod3_native_vulkan)
#include <rex/graphics/host_renderer.h>  // side215: the game's own draws, read from the GPU's registers
#include <rex/system/kernel_state.h>
#include <rex/system/xmemory.h>  // side138: physical_membase (GpuPointer)
#include <rex/ui/presenter.h>
#include <rex/ui/vulkan/presenter.h>
#include <rex/ui/vulkan/provider.h>
#include <rex/ui/vulkan/util.h>
#endif
// [rexglue-native thread2] 2026-12-01 native-only: the message when native Vulkan can't start (StopWithoutNativeVulkan)
#include <rex/system.h>  // ShowSimpleMessageBox (Windows: its box; Linux: stderr)
#if !defined(_WIN32)
#include <dlfcn.h>      // the Vulkan loader's vkGetInstanceProcAddr (vulkan_check)
#include <SDL3/SDL.h>   // SDL_ShowSimpleMessageBox: the SDK's Linux message box is stderr only
#endif

// The rest of this file is split into parts by topic (2026-12-21). Each part keeps its code unchanged;
// see ngl_side/README.md for what each one holds.
#include "ngl_side/solid_threads/frame_answers.h"
#include "ngl_side/solid_threads/solid_answers.h"
#include "ngl_side/solid_threads/lent_cubes.h"
#include "ngl_side/solid_threads/log_count.h"
#include "ngl_side/solid_threads/renderer_turn.h"
#include "ngl_side/solid_threads/solid_workers.h"
#include "ngl_side/records/record_shelf.h"
#include "ngl_side/01_settings_switches_1.inc"
#include "ngl_side/02_settings_switches_2.inc"
#include "ngl_side/03_guest_memory_reads.inc"
#include "ngl_side/04_xenos_texture_decode.inc"
#include "ngl_side/game_texture_reader.inc"
#include "ngl_side/game_packed_texture.inc"
#include "ngl_side/hd_pictures/texture_pack.inc"
#include "ngl_side/hd_pictures/hd_picture_recipe.inc"
#include "ngl_side/hd_pictures/pictures_ahead.inc"
#include "ngl_side/hd_pictures/graphics_memory.inc"
#include "ngl_side/hd_pictures/hd_pictures.inc"
#include "ngl_side/solid_threads/draw_notes.inc"
#include "ngl_side/records/game_texture.inc"
#include "ngl_side/records/text_answers.inc"
#include "ngl_side/05_material_pass_binding.inc"
#include "ngl_side/records/sampler_parameter.inc"
#include "ngl_side/records/texture_list.inc"
#include "ngl_side/records/material_maps.inc"
#include "ngl_side/records/texture_list_log.inc"
#include "ngl_side/pass_constant_table.inc"
#include "ngl_side/06_foliage_and_stale_blocks.inc"
#include "ngl_side/look_source.inc"
#include "ngl_side/07_material_pass_readers.inc"
#include "ngl_side/solid_threads/suns_seen.inc"
#include "ngl_side/08_sun_and_model_lights.inc"
#include "ngl_side/09_debug_show_nodes.inc"
#include "ngl_side/10_list_send_and_strings.inc"
#include "ngl_side/11_textures_and_cubes.inc"
#include "ngl_side/12_depth_order_and_draw_distance.inc"
#include "ngl_side/13_frame_probes.inc"
#include "ngl_side/14_mesh_build.inc"
#include "ngl_side/15_marks_and_world_lights.inc"
#include "ngl_side/odd_light_notes.inc"
#include "ngl_side/16_surface_corners.inc"
#include "ngl_side/plain_meshes.inc"
#include "ngl_side/solid_threads/impact_mark_log.inc"
#include "ngl_side/17_skinning_and_pose_watch.inc"
#include "ngl_side/tree_view_detail.inc"
#include "ngl_side/18_trees_leaves_grass.inc"
#include "ngl_side/19_tree_draws_and_texture_census.inc"
#include "ngl_side/20_lights_and_draw_watch.inc"
#include "ngl_side/21_water_and_primitive_census.inc"
#include "ngl_side/world_light_gates.inc"
#include "ngl_side/scene_cameras.inc"
#include "ngl_side/front_scene_arms.inc"
#include "ngl_side/solid_threads/solid_part.inc"
#include "ngl_side/solid_threads/draw_list_check.inc"
#include "ngl_side/solid_threads/solid_runs.inc"
#include "ngl_side/22_solid_draws.inc"
#include "ngl_side/23_shadows_and_painter.inc"
#include "ngl_side/23b_picture_queue.inc"
#include "ngl_side/24_menu_blur_vulkan_start_post_effects.inc"
#include "ngl_side/sky_glow_node.inc"
#include "ngl_side/25_frame_limits_and_flicker.inc"
#include "ngl_side/26_frame_dump.inc"
#include "ngl_side/effect_corner_reader.inc"
#include "ngl_side/effect_corners.inc"
#include "ngl_side/27_shader_saves_and_sky_draws.inc"
#include "ngl_side/28_effect_keep.inc"
#include "ngl_side/29_effect_draws_tracers_rain.inc"
#include "ngl_side/30_resource_forgetting_and_worker.inc"
#include "ngl_side/31_host_draw_logs.inc"
#include "ngl_side/32_vulkan_check_and_frame_hooks.inc"
#include "ngl_side/33_model_light_keep_and_draw_hooks.inc"
#include "ngl_side/game_surfaces_unseen.inc"


// [native1201] 2026-12-01: side123's hook on the translated player's GetOutput (0x8220D4E8) removed: the films are
// played by the PC (game/native_movies.cpp), whose pictures come in through KeepFilmPicture.

#if defined(COD3_NGL_VK)
// side127: post effect 10, the menus' blur (campaign 0x8214A908, cod3mp 0x821627B0; f1 its amount), as the game
// draws it: the native side blurs its own picture by the same amount (MenuBlurThisFrame).
#if defined(COD3_MP)
REX_EXTERN(__imp__sub_821627B0);
REX_HOOK_RAW(sub_821627B0) {
  cod3::ngl_side::KeepMenuBlur(static_cast<float>(ctx.f1.f64));
  cod3::ngl_side::KeepMenuBlurView(base, static_cast<float>(ctx.f1.f64));  // [rexglue-native thread2] N1: per view
  cod3::ngl_side::NoteMenuBlurCall(base, ctx.r3.u32, ctx.r4.u32, ctx.r5.u32,
                                   static_cast<float>(ctx.f1.f64));  // [acct2-bro] 2026-11-14 rn89c (debug)
  __imp__sub_821627B0(ctx, base);
}
#else
REX_EXTERN(__imp__sub_8214A908);
REX_HOOK_RAW(sub_8214A908) {
  cod3::ngl_side::KeepMenuBlur(static_cast<float>(ctx.f1.f64));
  __imp__sub_8214A908(ctx, base);
}
#endif
// [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 3: cdWorld's and WorldBlend's Renders (campaign
// 0x820E6070 / 0x820E4B80, cod3mp 0x820F80B0 / 0x820F6BC0; r3 the node, r1 the scene render's stack pointer as it
// calls them): the byte their light loops gate kinds 1, 3 and 4 on (WorldLightGates). Checked 2026-12-08: no
// name for any of the four in recomp/config/names.toml, symbols.toml or mp/config/names_mp.toml, and no other hook.
#if defined(COD3_MP)
REX_EXTERN(__imp__sub_820F80B0);
REX_HOOK_RAW(sub_820F80B0) {
  cod3::ngl_side::WorldLightGates::Shared().Keep(base, cod3::ngl_side::g_frames, ctx.r3.u32, ctx.r1.u32);
  __imp__sub_820F80B0(ctx, base);
}
REX_EXTERN(__imp__sub_820F6BC0);
REX_HOOK_RAW(sub_820F6BC0) {
  cod3::ngl_side::WorldLightGates::Shared().Keep(base, cod3::ngl_side::g_frames, ctx.r3.u32, ctx.r1.u32);
  __imp__sub_820F6BC0(ctx, base);
}
#else
REX_EXTERN(__imp__sub_820E6070);
REX_HOOK_RAW(sub_820E6070) {
  cod3::ngl_side::WorldLightGates::Shared().Keep(base, cod3::ngl_side::g_frames, ctx.r3.u32, ctx.r1.u32);
  __imp__sub_820E6070(ctx, base);
}
REX_EXTERN(__imp__sub_820E4B80);
REX_HOOK_RAW(sub_820E4B80) {
  cod3::ngl_side::WorldLightGates::Shared().Keep(base, cod3::ngl_side::g_frames, ctx.r3.u32, ctx.r1.u32);
  __imp__sub_820E4B80(ctx, base);
}
#endif
// [split-sky] 2026-12-22: the sky glow's node as the game's render job draws it (campaign 0x820D1A10, cod3mp 0x820E3D18;
// r3 the node's data): kept once it is drawn, because the draw itself moves the lean's fade first (SkyGlowNode)
#if defined(COD3_MP)
REX_EXTERN(__imp__sub_820E3D18);
REX_HOOK_RAW(sub_820E3D18) {
  const cod3::ngl_side::SkyGlowNode node(base, ctx.r3.u32);
  __imp__sub_820E3D18(ctx, base);
  node.KeepForItsView();
}
#else
REX_EXTERN(__imp__sub_820D1A10);
REX_HOOK_RAW(sub_820D1A10) {
  const cod3::ngl_side::SkyGlowNode node(base, ctx.r3.u32);
  __imp__sub_820D1A10(ctx, base);
  node.KeepForItsView();
}
#endif
// side170: the apsColorUVANode's Render (campaign 0x8210FD10, r3 the node; see cod3_debug_skip_color_uv_nodes). Its
// cod3mp twin (vtable 0x82015080) is not hooked yet.
#if !defined(COD3_MP)
REX_EXTERN(__imp__sub_8210FD10);
REX_HOOK_RAW(sub_8210FD10) {
  if (cod3::ngl_side::KeepColorUvNode(base, ctx.r3.u32)) __imp__sub_8210FD10(ctx, base);
}
// side179: the Renders of the node kinds 0x82001D2C and 0x82003454 (see cod3_debug_skip_game_draws)
REX_EXTERN(__imp__sub_820D4F70);
REX_HOOK_RAW(sub_820D4F70) {
  if (cod3::ngl_side::KeepGameDraw(1)) __imp__sub_820D4F70(ctx, base);
}
REX_EXTERN(__imp__sub_820E0AB8);
REX_HOOK_RAW(sub_820E0AB8) {
  if (cod3::ngl_side::KeepGameDraw(2)) __imp__sub_820E0AB8(ctx, base);
}
#endif
// [rexglue-native-render] 2026-11-11 rn48e (from rexglue-native-mp): cod3mp's twins of side179's first kind (0x820D4F70 ->
// 0x820E7118, the ring of quads that multiplies the walls darker) and of cdDecal's Render (0x820DCDF8 -> 0x820EEE90),
// so cod3_debug_skip_game_draws leaves them out of cod3mp's own picture too (bits 1 and 4; a check of what the walls'
// overlays bring)
#if defined(COD3_MP)
REX_EXTERN(__imp__sub_820E7118);
REX_HOOK_RAW(sub_820E7118) {
  if (cod3::ngl_side::KeepGameDraw(1)) __imp__sub_820E7118(ctx, base);
}
REX_EXTERN(__imp__sub_820EEE90);
REX_HOOK_RAW(sub_820EEE90) {
  if (cod3::ngl_side::KeepGameDraw(4)) __imp__sub_820EEE90(ctx, base);
}
#endif
// [rexglue-native-fx] 2026-11-11 fx1: the heat haze's draw (cdheathaze's; campaign 0x820DB008, cod3mp 0x820ED090 by
// names.tsv's "relatives"): its strip and constants read once it has drawn (KeepHeatHaze)
#if defined(COD3_NGL_VK) && defined(NGL_VK_BLEND_HEAT_MASK)
#if defined(COD3_MP)
REX_EXTERN(__imp__sub_820ED090);
REX_HOOK_RAW(sub_820ED090) {
  __imp__sub_820ED090(ctx, base);
  cod3::ngl_side::KeepHeatHaze(base);
}
#else
REX_EXTERN(__imp__sub_820DB008);
REX_HOOK_RAW(sub_820DB008) {
  __imp__sub_820DB008(ctx, base);
  cod3::ngl_side::KeepHeatHaze(base);
}
#endif
#endif
// side130: the post effects' dispatcher (campaign 0x8214B0B0, cod3mp 0x82162F58; r3 the type, r4 its parameters)
#if defined(COD3_MP)
REX_EXTERN(__imp__sub_82162F58);
REX_HOOK_RAW(sub_82162F58) {
  cod3::post_effects::ScaleQueuedEffect(base, ctx.r3.u32, ctx.r4.u32);  // P16 #10: the motion blur's words, not globals
  cod3::ngl_side::KeepPostEffect(base, ctx.r3.u32, ctx.r4.u32);
  if (cod3::ngl_side::SkipGamePostEffect(ctx.r3.u32)) return;  // side200: a check
  __imp__sub_82162F58(ctx, base);
}
#else
REX_EXTERN(__imp__sub_8214B0B0);
REX_HOOK_RAW(sub_8214B0B0) {
  cod3::post_effects::ScaleQueuedEffect(base, ctx.r3.u32, ctx.r4.u32);  // P16 #10: the motion blur's words, not globals
  cod3::ngl_side::KeepPostEffect(base, ctx.r3.u32, ctx.r4.u32);
  if (cod3::ngl_side::SkipGamePostEffect(ctx.r3.u32)) return;  // side200: a check
  __imp__sub_8214B0B0(ctx, base);
}
#endif
#endif
// [acct2-bro] 2026-11-22 rn114: the effects governor's query (cod3_native_fx_governor): its reader (campaign
// 0x822ED590, cod3mp 0x822BC2B0: GetData(query, out, 4, 0), 0 when the count is there; its only caller is the
// governor's read) runs as before, then, with the setting on and the native renderer drawing, its answer is the native
// effect layer's last count scaled to the Xbox 360's layer, and "there".
#if defined(COD3_NGL_VK) && defined(NGL_VK_EFFECT_COUNT)
namespace cod3::ngl_side {
bool AnswerEffectQuery(uint8_t* base, uint32_t out, uint32_t size) {
  constexpr uint64_t kScreen360 = 520ull * 312ull;  // the 360's half-size effect layer, a sample a pixel
  static std::atomic<uint64_t> answered{0};
  uint64_t samples = 0, screen = 0;
  if (!g_native.load(std::memory_order_relaxed) || !REXCVAR_GET(cod3_native_fx_governor) || !out || size != 4 ||
      !ngl_vk_effect_count(&samples, &screen) || !screen) {
    return false;
  }
  const uint32_t scaled = static_cast<uint32_t>(std::min<uint64_t>(samples * kScreen360 / screen, 0xFFFFFFFFull));
  const uint32_t big_endian = __builtin_bswap32(scaled);
  std::memcpy(g::At(base, out), &big_endian, 4);
  const uint64_t n = answered.fetch_add(1, std::memory_order_relaxed);
  if (n < 4 || n % 3600 == 0) {
    REXLOG_INFO("cod3: ngl side: rn114 effects governor: the native effect layer drew {} samples of a {}-pixel "
                "screen: {} at the Xbox 360's size (governor {:.3f})", samples, screen, scaled,
                std::clamp((static_cast<double>(scaled) - 666667.0) * 5e-7, 0.0, 1.0));
  }
  return true;
}
}  // namespace cod3::ngl_side
#if defined(COD3_MP)
REX_EXTERN(__imp__sub_822BC2B0);
REX_HOOK_RAW(sub_822BC2B0) {
  const uint32_t out = ctx.r4.u32, size = ctx.r5.u32;  // GetData(query, out, size, flags): the governor's 4 bytes
  __imp__sub_822BC2B0(ctx, base);
  if (cod3::ngl_side::AnswerEffectQuery(base, out, size)) ctx.r3.u64 = 0;
}
#else
REX_EXTERN(__imp__sub_822ED590);
REX_HOOK_RAW(sub_822ED590) {
  const uint32_t out = ctx.r4.u32, size = ctx.r5.u32;  // GetData(query, out, size, flags): the governor's 4 bytes
  __imp__sub_822ED590(ctx, base);
  if (cod3::ngl_side::AnswerEffectQuery(base, out, size)) ctx.r3.u64 = 0;
}
#endif
#endif

// [win-builds] 2026-11-30 res-fix: for F2 and the resolution choices (game/render_resolution.h)
namespace cod3 {
#if defined(COD3_NGL_VK) && defined(NGL_VK_MAX_TARGET_SIZE)
namespace {
// [rexglue-native thread2] 2026-12-01 first frame (sdkbuild FIRSTFRAME.md, run pfff1): the limit ngl_vk will have,
// known before it starts. ChosenPicture used to wait for ngl_vk to start before planning a chosen size, while ngl_vk's
// first target is sized from that plan (ChooseTargetSize), so the first picture was always the window's own (a 4:3
// pillarbox for 640x480 in 1280x720) and the chosen size came only after. The wait was there for the card's limit
// only (res-fix rev 3.1), and the limit can be read before the start: from the device ngl_vk will draw on, by
// StartNglVk's own rule. Learned once, then kept (a setting ngl_vk depends on needs a restart).
struct LimitBeforeStart {
  std::mutex mutex;
  bool learned = false;  // decided (known or not): never asked again
  bool known = false;
  uint32_t width = 0, height = 0;
};
LimitBeforeStart g_limit_before_start;

// min(maxImageDimension2D, maxFramebufferWidth/Height): ngl_vk's own rule (ngl_vk.c target_limit_of)
void DeviceTargetLimit(const rex::ui::vulkan::VulkanDevice& device, uint32_t* width, uint32_t* height) {
  const auto& properties = device.properties();
  *width = std::min(properties.maxImageDimension2D, properties.maxFramebufferWidth);
  *height = std::min(properties.maxImageDimension2D, properties.maxFramebufferHeight);
}

// The window's graphics system once the runtime has it (as WindowPresenter finds it), else nullptr
rex::system::IGraphicsSystem* RuntimeGraphics() {
  auto* kernel = rex::system::kernel_state();
  auto* runtime = kernel ? kernel->emulator() : nullptr;
  return runtime ? runtime->graphics_system() : nullptr;
}

// Decides the limit from graphics, the window's graphics system (nullptr: not known yet). may_ask_own_gpu: ngl_vk's
// own GPU may be asked through a temporary instance (ngl_vk_query_target_limit), only from the app's start (UI thread,
// before the runtime and the game's threads exist), never from a later caller that might run beside ngl_vk_init.
void LearnLimit(rex::system::IGraphicsSystem* graphics, bool may_ask_own_gpu) {
  std::lock_guard lock(g_limit_before_start.mutex);
  LimitBeforeStart& limit = g_limit_before_start;
  if (limit.learned) return;
  if (rex::cvar::GetFlagByName("cod3_native_vulkan") != "true") return;  // nothing to learn: nothing is refused
  // StartNglVk's rule: the window's own Vulkan device with cod3_native_shared_device (the default) when the window
  // is drawn by Vulkan; else (the setting off, or a window drawn by Direct3D 12 on Windows) a device of ngl_vk's own
  auto* provider = graphics ? dynamic_cast<rex::ui::vulkan::VulkanProvider*>(graphics->provider()) : nullptr;
  const rex::ui::vulkan::VulkanDevice* device = provider ? provider->vulkan_device() : nullptr;
  const char* from = nullptr;
  if (REXCVAR_GET(cod3_native_shared_device) && device) {
    DeviceTargetLimit(*device, &limit.width, &limit.height);
    limit.known = true;
    from = "the window's Vulkan device, which ngl_vk draws on";
  } else if (REXCVAR_GET(cod3_native_shared_device) && !graphics) {
    return;  // the window's device isn't known yet: asked again later
  } else if (may_ask_own_gpu) {
#if defined(NGL_VK_QUERY_TARGET_LIMIT)
    limit.known = ngl_vk_query_target_limit(&limit.width, &limit.height) == 0;
#endif
    from = "the graphics card ngl_vk picks for a device of its own";
  } else {
    return;  // ngl_vk's own GPU is asked only from the start (LearnNativeTargetLimit)
  }
  limit.learned = true;
  if (limit.known)
    REXLOG_INFO("cod3: ngl side: the native picture can be at most {}x{} ({}), known before ngl_vk starts",
                limit.width, limit.height, from);
  else
    REXLOG_WARN("cod3: ngl side: the graphics card's largest picture can't be known before ngl_vk starts ({}); a "
                "chosen resolution is planned as it is, and ngl_vk makes its first picture fit the card",
                from);
}
}  // namespace

void LearnNativeTargetLimit(rex::system::IGraphicsSystem* graphics) { LearnLimit(graphics, true); }
#else
void LearnNativeTargetLimit(rex::system::IGraphicsSystem* graphics) { (void)graphics; }
#endif

bool NativeTargetLimit(uint32_t* width, uint32_t* height) {
#if defined(COD3_NGL_VK) && defined(NGL_VK_MAX_TARGET_SIZE)
  if (ngl_vk_max_target_size(width, height) == 0) return true;  // started: its own device's, the truth
  // [rexglue-native thread2] 2026-12-01 first frame: before the start, the limit learned at the app's start (or now,
  // from the window's device, when the runtime has come up since)
  LearnLimit(RuntimeGraphics(), false);
  std::lock_guard lock(g_limit_before_start.mutex);
  if (!g_limit_before_start.known) return false;
  *width = g_limit_before_start.width;
  *height = g_limit_before_start.height;
  return true;
#else
  (void)width;
  (void)height;
  return false;
#endif
}

// [win-builds] 2026-12-01 res-fix rev 3.3
bool NativeFitRect(int scaling, uint32_t width, uint32_t height, uint32_t out_width, uint32_t out_height, int32_t* x,
                   int32_t* y, uint32_t* rect_width, uint32_t* rect_height) {
#if defined(COD3_NGL_VK) && defined(NGL_VK_WINDOW_FIT)
  if (!width || !height || !out_width || !out_height) return false;
  ngl_vk_fit_rect(scaling, width, height, out_width, out_height, x, y, rect_width, rect_height);
  return true;
#else
  (void)scaling, (void)width, (void)height, (void)out_width, (void)out_height, (void)x, (void)y, (void)rect_width,
      (void)rect_height;
  return false;
#endif
}

// [win-builds] 2026-12-01 res-fix rev 3.3.1
bool NativeWindowRect(uint32_t width, uint32_t height, uint32_t out_width, uint32_t out_height, int32_t* x, int32_t* y,
                      uint32_t* rect_width, uint32_t* rect_height) {
#if defined(COD3_NGL_VK) && defined(NGL_VK_WINDOW_FIT)
  if (!width || !height || !out_width || !out_height) return false;
  ngl_vk_window_rect(width, height, out_width, out_height, x, y, rect_width, rect_height);
  return true;
#else
  (void)width, (void)height, (void)out_width, (void)out_height, (void)x, (void)y, (void)rect_width, (void)rect_height;
  return false;
#endif
}

bool NativeDrawnSize(uint32_t* width, uint32_t* height) {
  // (the size itself is a plain read: it changes only between frames, and F2 shows it again each frame)
  if (!cod3::ngl_side::g_target_chosen.load(std::memory_order_acquire)) return false;
  *width = cod3::ngl_side::g_shown_width;
  *height = cod3::ngl_side::g_shown_height;
  return true;
}

bool NativeSceneSize(uint32_t* width, uint32_t* height) {
  // (a plain read, as above)
  if (!cod3::ngl_side::g_target_chosen.load(std::memory_order_acquire)) return false;
  *width = cod3::ngl_side::g_target_width;
  *height = cod3::ngl_side::g_target_height;
  return true;
}
}  // namespace cod3
