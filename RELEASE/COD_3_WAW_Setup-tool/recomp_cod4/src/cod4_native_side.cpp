// cod4 - Call of Duty 4: Modern Warfare (Xbox 360) static recompilation: the native renderer's side check (see
// cod4_native_side.h). [waw-decomp-cod4] 2026-11-11
//
// A check only, off by default: the game keeps drawing through the GPU emulation, and with cod4_debug_native_side off
// nothing here runs. With it on, the frames 600, 1200, ... 4800 (counted at the start of the back end's frame,
// 0x82128488, which runs the scene's views 0x82128268 and the render command loop 0x82123B90 in them; run cod4side3
// counted render command 13 instead, which in a level runs more than once a frame: every kept window had no draws)
// are kept and drawn natively by ngl_vk. The design and the Xenos texture
// decoding are Call of Duty 2's (../recomp_cod2/src/game/native_side.cpp, waw-decomp 2026-11-10); what differs is
// where Call of Duty 4's back end (IW3) keeps what a draw needs. All of it was read from the decompile
// (dev/x360-family/cod4_360/sp) and checked in the runs cod4cap1 and cod4cap2 (Killhouse); the whole map is in
// dev/agents/waw-decomp/COD4-NATIVE.md. In short:
//
//   - A draw reaches Direct3D's indexed draw 0x8209BD80 (r3 the device, r5 the base vertex, r6 the first index, r7
//     the index count: triangle lists). The draw-list loop (R_DrawSurfs 0x82123950) calls a tess function per run of
//     surfaces; its context (r31 at 0x82123A88) holds the frame's source state at +0 and the command buffer state at
//     +4. The world's surfaces (surface type 0) are drawn from the world's own vertex buffer: for the shadow maps and
//     the depth prepass by 0x8210C468 from its own index buffer, lit through the tess function with indices written
//     each frame (run cod4side4).
//   - The state (KisakCOD's GfxCmdBufState at the 360's offsets): +0x20 the 26 samplers' states, +0x88 what each
//     sampler has bound (the image + 4, which holds the pointer to its Direct3D texture: 0x8210A6F0 stores it and
//     0x820D4D28 hands the word there to Direct3D's SetTexture 0x82099D38), +0xF0 the
//     device, +0xF4 the index buffer, +0xF8 the vertex declaration's type, +0xFC stream 0 (stride, vertex buffer,
//     offset), +0x118 the material, +0x11C the technique type, +0x120 the technique, +0x124 the pass.
//   - A pass (Xenon's MaterialPass, 0x54 bytes): +0x00 the vertex declaration, +0x04 fifteen vertex shaders, one per
//     declaration type, +0x44 the pixel shader, +0x48 to +0x4A the argument counts (per primitive, per object,
//     stable), +0x50 the arguments, 8 bytes each: type u16, destination u16, then for type 3 (a code constant for the
//     vertex shader) the constant's index u16, first row u8 and row count u8; for type 2 (a material's texture for
//     the pixel shader) the texture's name hash; for type 4 (a code texture) its index (4 the primary lightmap, 5 the
//     secondary). The destination is the shader register or the sampler.
//   - The shader constants as the device holds them: vertex c0 at device + 0x780, pixel c0 at device + 0x1780, 16
//     bytes a register (0x820D59C8 writes pixel constant r to device + (r + 0x178) x 16). The world-view-projection
//     is the code constant 78 (KisakCOD's CONST_SRC_CODE_WORLD_VIEW_PROJECTION_MATRIX; 80 its transpose; 74 and 76
//     the view-projection, the same for the world's corners, which are in world space). Whether the four registers
//     are the matrix's columns (a corner's clip position is (p, 1) dotted with each) or its rows is decided per draw
//     by which way more of its corners land in front of the eye and on the screen (MeshDraw::columns).
//   - The frame's code constants: source + 0x800, 16 bytes each, 58 of them (35 the sun's position, 36 its diffuse
//     color, 41 the fog, 42 the fog's color); the code images at source + 0xBA0.
//   - A material: +0x00 its name, +0x18 its state-bits entry per technique type (26 bytes), +0x32 the texture count,
//     +0x3C the texture table (12 bytes each: name hash, first and last letter, sampler state, semantic (2 the color
//     map), the image), +0x44 the state-bits table (8 bytes each, word 0 IW3's GFXS0: blend and alpha test).
//   - Buffers: a vertex buffer's fetch constant is at +0x18 (the address in its first word, low two bits its type), an
//     index buffer's data address at +0x18 and its size at +0x1C; 16-bit indices unless the first word's top bit is
//     set. A texture's fetch constant (six words) is at +0x1C of its Direct3D record.
//   - The world's corners are 44 bytes: position +0x00, color +0x10, texture coordinate +0x14, lightmap coordinate
//     +0x1C (floats), as on the PC.
//
// What is drawn so far: the world's lit surfaces (surface type 0, technique types 7 to 13, the `lm_*` techniques) with
// their color map and their lightmap (the secondary lightmap's color; the primary's first channel as the sun's share,
// with the sun's color for the techniques that have the sun). No models, sky, effects, 2D, fog or shadows yet.
// [waw-decomp-cod4] 2026-11-11 09:55: the lightmap's page is taken by the surface's lightmap index
// (LoadedWorld::LightmapPage, SetMeshes), and the kept picture goes through the film pass and the display's gamma ramp
// as the game's does (ShownColors, FilmFrom).
//
// Textures are decoded on the CPU once each (kept by the Direct3D texture's address and fetch constant). Nothing the
// console's GPU made is read: every texture and mesh is made from what the game submitted.

#include "cod4_native_side.h"
#include "cod4_code_matrix.h"
#include "f2/f2_render_size.h"  // [split-detail] 2026-12-22: the size the game draws its 3D scene at
#include "split_screen/view_places.h"  // [split-detail] 2026-12-22: each view's place in the picture
#include "split_screen/view_log.h"
#include "cod4_loaded_world.h"  // [nglvk-oop] 2026-12-22: the level's surfaces and lightmap pages
#include "cod4_native_window.h"  // [waw-decomp-cod4] 2026-11-11 round 6: the native picture as the game's
#include "x360_native/gpu/xenos_texture.h"  // the shared texture decoder
#include "x360_native/gpu/xenos_vertex.h"  // [x360-native-gpu-mem] shared Xenos vertex half16 decoder

#include <rex/cvar.h>

REXCVAR_DEFINE_BOOL(cod4_debug_native_side, false, "cod4",
                    "Debug (the native renderer): at frames 600, 1200, ... 4800, draw the frame natively (ngl_vk) "
                    "and save it beside the game's own picture (userdata/logs/screenshots/ngl-side-*), for "
                    "tools/ngl_side_compare.py. The game's own drawing doesn't change");
REXCVAR_DEFINE_BOOL(cod4_debug_native_side_variants, false, "cod4",
                    "Debug (the native renderer): with cod4_debug_native_side, each kept frame is also saved seven "
                    "other ways (ngl-side-<frame>-m1..m7.ppm: m1 the picture before the film pass and the display's "
                    "gamma ramp, m2 the light gamma-encoded, m3 no lightmap, m4 the lightmap's top half P alone, m5 "
                    "its bottom half S alone, m6 without the static models, m7 the gamma ramp without the film pass)");
// [waw-decomp-cod4] 2026-11-11 10:40: the static models' first try drew them in the wrong places (run cod4side18: the
// difference rose from 22 to 38), so they are drawn only on request until their placement is read
// [waw-decomp-cod4] 2026-11-11 round 5: placed by their instance since round 4, lit by the model lighting texture now
REXCVAR_DEFINE_BOOL(cod4_debug_native_side_models, false, "cod4",
                    "Debug (the native renderer): with cod4_debug_native_side, also draw the static models (surface "
                    "type 1: placed by their instance, lit by the model lighting texture where it is read)");
// [cod4-r7] 2026-11-24
REXCVAR_DEFINE_INT32(cod4_debug_native_kinds, 7, "cod4",
                     "Debug (the native renderer): with cod4_native_vulkan, which kinds beside the world and the "
                     "static models are drawn natively, one bit each: 1 the brush models (doors, targets), 2 the "
                     "models (guns, props), 4 the skinned models (soldiers, the player's arms); 7 all, 0 none");
// [cod4-r8] 2026-11-24
REXCVAR_DEFINE_BOOL(cod4_native_2d, true, "cod4",
                    "The native renderer: with cod4_native_vulkan, the game's 2D (the HUD, the menus, the text) drawn "
                    "natively over the 3D, from the back end's tess draws (campaign 0x8210B678, cod4mp 0x82142BB0)");
// [cod4-r10] 2026-11-24: the cube's faces decode right (mp_crash, run cod4r10b), but the box came out black.
// [cod4-r12] 2026-11-24: found: the sky draw's own registers are not a view-projection (the box's faces land at w
// around 1e8, run cod4r12); through the first world surface's the sky shows (cod4r12-mp). On by default again.
REXCVAR_DEFINE_BOOL(cod4_native_sky, true, "cod4",
                    "The native renderer: the sky (a material named sky, drawn by the game with its cube map) as a box "
                    "of the cube's six faces around the eye, behind everything else (off: drawn as round 7 did)");
// [waw-decomp] 2026-12-08 stale C4-1 (waw-decomp-stale/AUDIT.md): split screen's film by part, each part's own,
// taken at its own frame's end (needs ngl_vk's ngl_vk_set_post_view; without it the switch does nothing)
REXCVAR_DEFINE_BOOL(cod4_native_film_per_part, false, "cod4",
                    "Split screen: each player's part gets its own film (vision), taken at that player's frame; off: "
                    "the drawn frame's player's film over the whole picture");
REXCVAR_DEFINE_BOOL(cod4_native_omni, true, "cod4",
                    "The native renderer: the game's dynamic omni lights (technique type 15, the added light pass) as "
                    "point lights on the lit draws they light");
// [cod4-r13] 2026-11-24: the models' texture coordinates. A model's 32-byte corner is IW3's packed vertex (KisakCOD
// r_gfx.h GfxPackedVertex: xyz, binormal sign, color at +0x10, then at +0x14 ONE word holding u in its high 16 bits
// and v in its low 16 (com_pack.cpp Vec2PackTexCoords, a half-float form), the normal at +0x18, the tangent at
// +0x1C). Rounds 6 to 12 read two floats at +0x14 and +0x18 (from a 32-byte shader that is the 2D/effects vertex's,
// GfxVertex: xyzw, color, float u v, normal), so every model sampled one texel of its color map: the flat purple
// trees, walls, pipes and dumpster lid of mp_crash (cod4r12-mp: "texture coordinate 0.0072 0.0000" and "0.0004
// 0.0000", the packed word read as a float: u's half 0x3BEB is 0.99, and v the normal's word, tiny).
REXCVAR_DEFINE_BOOL(cod4_native_model_uv_halves, true, "cod4",
                    "The native renderer: the models' texture coordinate read as the game packs it (u and v as two "
                    "16-bit halves of one word; off: two floats, as rounds 6 to 12 did)");
// [cod4-r13] 2026-11-24: the native picture's size. The owner, 11-24 07:48 PT: the native renderers draw at the size
// they are shown at, with no picture of another size scaled up or down. Rounds 6 to 12 drew a fixed 1280x720 that the
// presenter then stretched to the window. Now with cod4_native_vulkan the picture is the window's drawable size (the
// largest 16:9 inside it, the game's view being 16:9; the presenter puts it in the middle pixel for pixel), chosen
// again when the window's size changes and has stayed the same for a third of a second (as Finest Hour's live
// resolution, dev/agents/acct2-fh/RESOLUTION.md: ngl_vk closed and opened again at the new size). Call of Duty 3's
// cod3_native_resolution (ChooseTargetSize) is the same idea.
REXCVAR_DEFINE_STRING(cod4_native_resolution, "", "cod4/Display",
                      "The native renderer's picture size: empty (the default) the window's own size, pixel for "
                      "pixel; or 720p, 1080p, 1440p, 2160p or WxH (then shown in the window at that size, scaled "
                      "only if it doesn't fit). 16:9, from 640x360 to 7680x4320");
// [cod4-r15] 2026-11-24: a test of the live resize (ngl_vk_set_target_size) without touching the window: from frame N
// the picture is asked at 1920x1080, from frame 2N at the window's size again (0, the default: off)
REXCVAR_DEFINE_INT32(cod4_debug_native_resize_test, 0, "cod4",
                     "Test of the live picture resize: from this frame 1920x1080, from twice it the window's size "
                     "again (0: off)");
REXCVAR_DEFINE_DOUBLE(cod4_debug_native_light_scale, 0.0, "cod4",
                      "Debug (the native renderer): the factor the world's light (made halved) is multiplied by in "
                      "the native picture; 0 = the built-in 2 (the game's own: its shaders have no factor)");

// [waw-decomp-cod4] 2026-11-11 12:00: both programs (the multiplayer one's hooks and addresses at the end of this file
// and at the COD4_MP blocks below; before, cod4mp only had a stub here).

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <string>
#include <system_error>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

#include <rex/logging.h>
#include <rex/ui/presenter.h>

#include <rex/system/kernel_state.h>
#include <rex/system/xmemory.h>  // physical_membase (GpuPointer)

#if defined(COD4_NGL_VK)
extern "C" {
#include "ngl_vk.h"
}
#endif

namespace cod4::native {
namespace {

// The back end's records (see the top of this file).
constexpr uint32_t kStateSamplerTextures = 0x88u;
constexpr uint32_t kStateDevice = 0xF0u;
constexpr uint32_t kStateIndexBuffer = 0xF4u;
constexpr uint32_t kStateStream0 = 0xFCu;  // stride, vertex buffer, offset
constexpr uint32_t kStateMaterial = 0x118u;
constexpr uint32_t kStateTechniqueType = 0x11Cu;
constexpr uint32_t kStateTechnique = 0x120u;
constexpr uint32_t kStatePass = 0x124u;
constexpr uint32_t kStateDepthRange = 0x12Cu;  // the depth range's kind (run cod4cap1; 0 for the scene's draws)
// [waw-decomp-cod4] 2026-11-11 10:05: +0x130 and +0x134 the depth range's near and far (1.0 and 0.0 for the scene's
// draws, run cod4cap1); run cod4side16 found the kind at +0x12C only 0 or 0xFFFFFFFF, so the two floats are logged
constexpr uint32_t kStateDepthNear = 0x130u, kStateDepthFar = 0x134u;
// The film pass (0x821110E8): with the view's film on (its +0x5734) it draws the material at 0x835A0F1C, else the one
// at 0x835A0F18, through 0x82127280 (a full-screen quad)
#if defined(COD4_MP)
// [waw-decomp-cod4] 2026-11-11 12:00: cod4mp's renderer globals: the campaign's block at 0x835A0000 is at 0x84CD0000
// there with the same offsets (cod4_image.py match: the same functions' lis/load pairs, offsets 0x008 to 0x284 and
// 0x1000 equal, e.g. 0x82110840 / 0x82145778, 0x82135CE8 / 0x82166878; past 0x1054 the two differ)
constexpr uint32_t kFilmMaterialPointer = 0x84CD0F1Cu, kPlainPostMaterialPointer = 0x84CD0F18u;
#else
constexpr uint32_t kFilmMaterialPointer = 0x835A0F1Cu, kPlainPostMaterialPointer = 0x835A0F18u;
#endif
constexpr uint32_t kDevicePixelConstants = 0x1780u;  // pixel c0 (0x820D59C8)
// The frame's views as the back end walks them (0x82331150; FilmFrom below)
#if defined(COD4_MP)
// [waw-decomp-cod4] 2026-11-11 12:20: cod4mp's backEndData. The campaign's 0x82331150 is cod4mp's 0x82362300 (the
// first 24 instructions equal with branch targets and 16-bit fields left out, at one place in cod4mp's code); its
// loads of 0x835A13C4 (+0x10, +0x188, +0x22C) are loads of 0x84FD3EB4 there, and the struct offsets read beside them
// are the same.
constexpr uint32_t kBackEndDataPointer = 0x84FD3EB4u;
#else
constexpr uint32_t kBackEndDataPointer = 0x835A13C4u;     // 0x82331150's backEndData
#endif
constexpr uint32_t kBackEndViewCount = 0xB6028u, kBackEndViews = 0xB602Cu;
constexpr uint32_t kViewNoFilm = 0x13A4u;                   // nonzero: 0x82331150 draws no film pass for the view
constexpr uint32_t kViewFilm = 0x5734u, kViewFilmVectors = 0x6700u;
constexpr uint32_t kPassArgumentCounts = 0x48u;
constexpr uint32_t kPassArguments = 0x50u;
constexpr uint32_t kDeviceVertexConstants = 0x780u;
constexpr uint32_t kSourceCodeConstants = 0x800u;
constexpr uint32_t kCodeConstantSunPosition = 35, kCodeConstantSunDiffuse = 36;
constexpr uint32_t kCodeImageLightmapPrimary = 4, kCodeImageLightmapSecondary = 5;
// [waw-decomp-cod4] 2026-11-11 round 5: the static models' light: the model lighting texture (code image 3, IW3's
// TEXTURE_SRC_CODE_MODEL_LIGHTING) and the vertex register the model's place in it goes to (c8: 0x820FC6C0 writes it
// from the instance record's +0x26, COD4-NATIVE.md round 4)
constexpr uint32_t kCodeImageModelLighting = 3;
constexpr uint32_t kModelLightingPlaceRegister = 8;
constexpr uint32_t kMaterialStateEntries = 0x18u;
constexpr uint32_t kMaterialTextureCount = 0x32u;
constexpr uint32_t kMaterialTextures = 0x3Cu;
constexpr uint32_t kMaterialStateTable = 0x44u;
constexpr uint32_t kSemanticColorMap = 2;
constexpr uint32_t kBufferData = 0x18u;    // a vertex buffer's fetch constant, an index buffer's address
constexpr uint32_t kTextureFetch = 0x1Cu;  // the fetch constant in a Direct3D texture (as Call of Duty 3's)
constexpr uint32_t kWorldSurfaces = 0;     // the surface type of the world's triangles
constexpr uint32_t kWorldStride = 44;
// [waw-decomp-cod4] 2026-11-11 10:10: the static models (surface type 1): 32-byte corners, as the model vertex shaders
// fetch them (run cod4side9's dump, shader_7897C054200E613C: vfetch Stride=8 FMT_32_32_32_32_FLOAT at +0 for xyz,
// Offset=4 FMT_8_8_8_8 the color at +0x10, Offset=5 FMT_32_32_FLOAT the texture coordinate at +0x14)
constexpr uint32_t kStaticModelSurfaces = 1;
constexpr uint32_t kModelStride = 32;
// [cod4-r7] 2026-11-24: the kinds round 6 left out (the runs' "first material of each kind": cod4nat1, cod4mpnat1):
// 2 the brush models (doors, targets: "wc/" materials, lm_ techniques, the world's corners), 3 the models (guns,
// props: "mc/" materials, lp_ techniques), 4 the skinned models (the soldiers, the player's arms). Drawn with the
// native display mode on (cod4_native_vulkan), as the world's (44-byte corners) or as the static models' (32-byte
// corners) by their stride; anything else is counted as misread, by its stride and vertex declaration type.
constexpr uint32_t kBrushModelSurfaces = 2, kModelSurfaces = 3, kSkinnedModelSurfaces = 4;
static_assert(kModelSurfaces == kBrushModelSurfaces + 1 && kSkinnedModelSurfaces == kModelSurfaces + 1,
              "the kinds' bits in cod4_debug_native_kinds go by surface type");
// [cod4-r8] 2026-11-24: the 2D. The back end's tess (RB_EndTessSurface 0x8211F560 -> R_DrawTessTechnique 0x8211F460)
// draws each pass with 0x8210B678(state, {vertex count, triangle count}) (cod4mp 0x82142BB0, the same 172 bytes):
// Direct3D's 0x8209B898(device, 4, 0, vertices, indices, 1, 0x20, ...) then copies the corners from *(state + 0xA40)
// and the 16-bit indices from *(state + 0xA3C). A corner is 32 bytes: x y z w floats, the color (bytes A R G B as
// 0x8230F398 packs it: the word is a D3DCOLOR), u v floats, the packed normal (0x821240D8 writes them so). The source
// state's view mode (source + 0xEB8: campaign 0x83794408, cod4mp 0x8501BE98) is 2 for the 2D (0x820F0000's quads; x
// and y the screen's pixels, the viewport at state + 0xA5C its size) and 3 for the identity view 0x82124038 sets
// (x and y from -1 to 1 across the viewport); the 2D's materials set technique type 4 (unlit) through
// RB_SetTessTechnique 0x8211F6D8.
constexpr uint32_t kStateTessIndices = 0xA3Cu, kStateTessVertices = 0xA40u, kStateViewport = 0xA5Cu;
constexpr uint32_t kTessCornerBytes = 32;
constexpr uint32_t kTessMaxVertices = 0x800u, kTessMaxIndices = 0xC00u;  // the tess's room (0x821240D8's checks)
constexpr uint32_t kViewMode2D = 2, kViewModeIdentity = 3;
#if defined(COD4_MP)
constexpr uint32_t kViewModeAddress = 0x8501BE98u;  // 0x82155678 (the campaign's 0x82124038) sets it to 3
#else
constexpr uint32_t kViewModeAddress = 0x83794408u;
#endif
constexpr size_t kMax2DCorners = 8192u * 6u;  // a frame's (3 a triangle): ngl_vk_draw_quads takes at most 8192 quads
                                              // (MAX_VERTICES); round 8 passed more and the frame failed
constexpr uint32_t kFirstLitTechnique = 7, kLastLitTechnique = 13;  // lit; with the sun, a spot or an omni light
constexpr uint32_t kSunTechniqueFirst = 8, kSunTechniqueLast = 9;   // lit by the sun (9: with its shadow map)
// [cod4-r9] 2026-11-24: the added omni light pass (the 360's 26 techniques: 14 light spot, 15 light omni, 16 light spot
// shadow; round 7's mp_crash: "l_omni_r0c0n0_w", "l_omni_b0c0_m"). Its light is the source's code constants 0 (the
// place relative to the eye, w = 1 / radius) and 1 (the diffuse color) (KisakCOD r_draw_shadowable_light.cpp; the pass
// arguments 5:5:00000001 5:6:00010001 put them in pixel c5 and c6)
constexpr uint32_t kLightOmniTechnique = 15;
constexpr uint32_t kCodeConstantLightPosition = 0, kCodeConstantLightDiffuse = 1;

constexpr uint64_t kKeepEvery = 600;  // frames
constexpr uint64_t kKeepLast = 4800;
constexpr size_t kMaxMeshDraws = 16000;           // a kept frame's (ngl_vk takes 16384)
constexpr uint32_t kMaxMeshIndices = 0x60000u;    // one draw's; more is taken as a misread
constexpr uint32_t kPictureWidth = 1280, kPictureHeight = 720;  // the game's output (its 3D is 1024 x 600, stretched)
// [cod4-r13] the size ngl_vk draws at (PictureSize); kPictureWidth x kPictureHeight stays the game's 2D screen and the
// size the check runs (no window) draw at
uint32_t g_picture_width = kPictureWidth, g_picture_height = kPictureHeight;
// The world's light is made halved (LightmapFor); 2 restores it (the lm_r0c0 pixel shaders have no factor of their own)
constexpr float kLightScale = 2.0f;

bool IsGuestData(uint32_t a) {
  return (a >= 0x40000000u && a < 0x7FFF0000u) || (a >= 0x82000000u && a < 0x90000000u) ||
         (a >= 0xA0000000u && a < 0xFFFF0000u);
}

bool KeptFrame(uint64_t frame) { return frame > 0 && frame % kKeepEvery == 0 && frame <= kKeepLast; }
// [waw-decomp-cod4] 2026-11-11 round 6: a frame whose picture is saved (the check, cod4_debug_native_side), and a frame
// drawn natively at all: those, or every frame when the native picture is the game's (cod4_native_vulkan,
// cod4_native_window.h). Only the saved frames are logged (Call of Duty 2's first run with every frame drawn logged 35
// MB in 100 s).
bool SavedFrame(uint64_t frame) { return REXCVAR_GET(cod4_debug_native_side) && KeptFrame(frame); }
bool DrawnFrame(uint64_t frame) { return SavedFrame(frame) || NativeVulkanOn(); }

// One texture of a draw: its Direct3D record and that record's fetch constant.
struct TextureRef {
  uint32_t texture = 0;  // 0: none
  std::array<uint32_t, 6> fetch{};
};

// One world draw kept for ngl_vk: its geometry, its textures and its view-projection.
struct MeshDraw {
  uint32_t vertices = 0;       // the physical address of stream 0's vertex 0 (the stream's offset added)
  uint32_t stride = 0;
  std::vector<uint32_t> used;  // the vertices its triangles use, three a triangle (the base vertex added)
  uint64_t key = 0;            // its geometry's fingerprint: the vertex address, the stride and those vertices
  uint32_t material = 0, technique_type = 0;
  uint32_t state0 = 0;         // the material's state bits for this technique, word 0 (IW3's GFXS0)
  uint32_t state1 = 0x1u;      // [acct2-bro] 2026-11-28 iw3fix1128 b2 (D1): word 1 (GFXS1; GameDepthState)
  TextureRef color, lightmap_primary, lightmap_secondary;
  float rows[4][4] = {};       // the vertex shader's four registers of the world-view-projection
  bool columns = true;         // the registers are the matrix's columns (dotted with (p, 1)), else its rows
  bool world_columns = true;   // the same for world_rows
  uint32_t matrix_index = 0;   // the code constant they came from (74, 76, 78 or 80)
  // [cod4-r19] 2026-11-25: the draw's viewport (state + 0xA5C: x, y, width, height in the game's 3D pixels); split
  // screen gives each local player's draws their own (SplitView)
  std::array<int32_t, 4> viewport{};
  // [cod4-r19f] 2026-11-25: the state's depth range at the draw (+0x130 the depth at the near plane, +0x134 at the far
  // plane; run cod4r28: the scene 0.984 to 0, the gun and arms 1 to 0.984), for DepthBand
  float depth_near = 1.0f, depth_far = 0.0f;
  float sun_position[4] = {}, sun_diffuse[4] = {};  // the frame's code constants 35 and 36
  // the world matrix's four registers (code constant 60, its transpose, or 58): the 360's view-projection is relative
  // to the eye, and even the world's surfaces get a world matrix, which moves them by the eye's place (run cod4side7:
  // the lm_r0c0 passes' arguments 3:4:003C0004 and 3:0:004C0004). Identity when the pass has none.
  float world_rows[4][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
  // [waw-decomp-cod4] 08:55: the world surface the draw's batch starts with (FindSurface), -1 when not found, and its
  // bytes +0x2C (the lightmap index 0x8210C618 binds by) and +0x2D
  int surface = -1;
  uint32_t lightmap_index = 0xFFu, probe_index = 0xFFu;
  // [waw-decomp-cod4] 2026-11-11 09:55: the lightmap was read from sampler 3 and passed the page check there (a
  // k_8_8_8_8 texture twice as tall as wide); SetMeshes learns the pages of the lightmap indices from these draws
  bool page_checked = false;
  bool model = false;  // 10:10: a static model's draw (kStaticModelSurfaces): 32-byte corners, no lightmap
  // a static model's light: the model lighting texture's fetch constant (all 0: none found) and the model's place in
  // it (vertex c8), read at the draw; the texels are read at the frame's end (ModelLightTexels)
  std::array<uint32_t, 6> lighting_fetch{};
  float lighting_place[4] = {};
  bool lighting_place_from_packet = false;  // from the command buffer's packet (else the device's copy of c8)
  // [cod4-r19e] 2026-11-25: split screen: a part kept for the next frames (SplitKeep) has its light texels read at
  // its own frame's end, as the one-view path reads them: the model lighting texture is one cache for every local
  // player, and the next player's frame moves blocks (run cod4r27: player 1's gun black in the joined frames)
  bool light_kept = false, light_found = false;
  float light_texels[8][4] = {};
  // [cod4-r7] 2026-11-24: a draw whose corners may change from frame to frame at the same address (the skinned
  // models, surface type 4: the soldiers, the player's arms): its corners are copied at the game's draw, in the
  // order its triangles use them, and drawn as this frame's corners (MeshFor), never kept as a mesh
  bool dynamic = false;
  std::vector<float> own_corners;
  // [cod4-r9] 2026-11-24: the draw's index range and base vertex (to find it again at its omni light pass), and up to
  // two omni lights from those passes, as ngl_vk_mesh_draw's point_light takes them (place, 1 / radius, color)
  uint32_t first_index = 0, index_count = 0, base_vertex = 0;
  uint32_t omni_count = 0;
  float omni[2][8] = {};
  // [cod4-r9] 2026-11-24: the sky's draw: drawn as a box of its cube's faces around the eye (SetMeshes), not as itself
  bool sky = false;
  TextureRef cube;
};

// [cod4-r8] 2026-11-24: one corner of the 2D, as ngl_vk_vertex takes it, and one 2D draw: its corners in the frame's
// list, its texture (the device's sampler 0 at the draw: the 2D materials' color map) and its state word 0 (the blend)
struct Corner2D {
  float x = 0, y = 0, u = 0, v = 0;
  uint32_t color = 0xFFFFFFFFu;  // 0xAARRGGBB
};
struct Draw2D {
  TextureRef texture;
  uint32_t first = 0, count = 0;
  // [cod4-r17] 2026-11-25: the draw's viewport (x, y, width, height in the screen's pixels); its corners are in the
  // viewport's own pixels, as the GPU's viewport transform takes them
  float view[4] = {0, 0, 0, 0};
  uint32_t state0 = 0x800u;
  uint32_t material = 0;
};

struct Frame {
  std::vector<MeshDraw> meshes;
  uint32_t seen = 0;        // indexed draws
  uint32_t no_state = 0;    // without a run's state to read
  uint32_t not_world = 0;   // lit draws of other surface types or from other callers (not drawn yet)
  uint32_t misread = 0;     // a record that doesn't look like what it should be
  uint32_t no_matrix = 0;   // a pass without the world-view-projection among its arguments
  uint32_t dropped = 0;     // past kMaxMeshDraws
  // every indexed draw by (surface type, technique type): draws and triangles
  std::map<std::pair<uint32_t, uint32_t>, std::pair<uint32_t, uint32_t>> kinds;
  int samples = 0;          // kept draws logged in full (the first ones of a kept frame)
  int model_samples = 0;    // 10:10: the same for the static models' draws
  uint32_t model_draws = 0;
  uint32_t model_placed = 0;  // [waw-decomp-cod4] 12:25: of them, placed by their instance's matrix (InstancePlacement)
  uint32_t as_rows = 0;     // draws whose matrix registers were taken as rows (MeshDraw::columns)
  // [waw-decomp-cod4] 2026-11-11 09:55: every indexed draw by (surface type, the state's depth range kind): the
  // models in front of the player (the gun, the arms) are drawn with a depth range of their own in IW3; and the
  // last draw's source state and device, read again at the frame's end (the film pass's constants, the gamma ramp)
  // 10:05: keyed by (surface type, kind, near x 1000, far x 1000)
  std::map<std::tuple<uint32_t, uint32_t, int, int>, std::pair<uint32_t, uint32_t>> depth_kinds;
  uint32_t source = 0, device = 0;
  // 10:05: the frame's last draws (material, surface type, technique type), what is drawn after the scene; and the
  // film pass's draw when it goes through the indexed draw (its arguments and the pixel constants they set)
  std::deque<std::array<uint32_t, 3>> last_draws;
  std::string film_draw;
  uint32_t film_view = 0;  // 10:40: the frame's first view, read while the back end draws (SideDraw)
  // [waw-decomp-cod4] 2026-11-11 round 5: what draws the sky (none of the kinds drawn so far): the first material of
  // each (surface type, technique type), and the callers of the draws without a run's state
  std::map<std::pair<uint32_t, uint32_t>, uint32_t> kind_materials;
  // [waw-decomp-cod4] 2026-11-11 round 6: and the first technique of each kind (its name at +0), and for the technique
  // types 14 to 16 the first draw's pass arguments (type:destination:value): what technique type 15 is
  std::map<std::pair<uint32_t, uint32_t>, uint32_t> kind_techniques;
  std::map<std::pair<uint32_t, uint32_t>, std::string> kind_arguments;
  std::map<uint32_t, uint32_t> no_state_callers;  // caller -> draws
  // every material whose name has "sky" in it: its kind (surface type, technique type) and draws (run cod4mpside6's
  // first materials of each kind had none)
  std::map<std::string, std::pair<std::pair<uint32_t, uint32_t>, uint32_t>> sky_materials;
  uint32_t model_light_found = 0;  // static model draws whose model lighting texture and place were found
  uint32_t model_light_from_packet = 0;  // of them, with the place from the command buffer's packet
  int model_light_samples = 0;           // logged in full
  bool quiet = false;  // [waw-decomp-cod4] 2026-11-11 round 6: drawn for the window alone: no samples logged
  // [cod4-r7] 2026-11-24: the lit draws of surface types 2 to 4 (the brush models, the models, the skinned models)
  // kept, by surface type; and every lit draw left out as misread, by (surface type, stride, vertex declaration
  // type), so a run tells which corners a kind has
  std::map<uint32_t, uint32_t> r7_kept;
  std::map<std::tuple<uint32_t, uint32_t, uint32_t>, uint32_t> r7_misread;
  // [cod4-r8] 2026-11-24: the 2D (SideTess): its corners and draws; every tess draw by (view mode, technique type);
  // the 2D's viewports (x, y, width, height) and materials; draws misread or past the room; the corners' extent
  std::vector<Corner2D> corners_2d;
  std::vector<Draw2D> draws_2d;
  std::map<std::pair<uint32_t, uint32_t>, uint32_t> tess_kinds;
  std::map<std::array<int32_t, 4>, uint32_t> viewports_2d;
  std::map<std::array<int32_t, 4>, uint32_t> viewports_3d;  // [cod4-r19] the world draws' viewports
  std::map<uint32_t, uint32_t> materials_2d;
  uint32_t misread_2d = 0, dropped_2d = 0, tess_state = 0;
  // [cod4-r9] omni light passes: attached to a lit draw, with no lit draw found, past two on one draw
  uint32_t omni_attached = 0, omni_unmatched = 0, omni_full = 0;
  uint32_t sky_kept = 0, sky_no_cube = 0;  // [cod4-r9] the sky's draws kept as the box, and those without a cube
  // [cod4-r10] 2D draws left out: the post-effect copy of the scene, and the cinematic's full-screen quad
  uint32_t postfx_2d = 0, cinematic_2d = 0;
  float min_x_2d = 0, max_x_2d = 0, min_y_2d = 0, max_y_2d = 0;
  float screen_2d[2] = {0, 0};  // the last 2D draw's viewport size
  int samples_2d = 0;

  void Clear() {
    meshes.clear();
    seen = no_state = not_world = misread = no_matrix = dropped = as_rows = model_draws = model_placed = 0;
    model_light_found = model_light_from_packet = 0;
    model_light_samples = 0;
    r7_kept.clear();
    r7_misread.clear();
    corners_2d.clear();
    draws_2d.clear();
    tess_kinds.clear();
    viewports_2d.clear();
    viewports_3d.clear();
    materials_2d.clear();
    misread_2d = dropped_2d = tess_state = 0;
    omni_attached = omni_unmatched = omni_full = 0;
    sky_kept = sky_no_cube = 0;
    postfx_2d = cinematic_2d = 0;
    min_x_2d = max_x_2d = min_y_2d = max_y_2d = 0;
    screen_2d[0] = screen_2d[1] = 0;
    samples_2d = 0;
    sky_materials.clear();
    kind_materials.clear();
    kind_techniques.clear();
    kind_arguments.clear();
    no_state_callers.clear();
    kinds.clear();
    depth_kinds.clear();
    source = device = 0;
    last_draws.clear();
    film_draw.clear();
    film_view = 0;
    samples = model_samples = 0;
  }
};

// The draws come from the back end's threads; the frame's end from its render thread.
std::mutex g_frame_mutex;
Frame g_frame;
std::atomic<uint64_t> g_frames{0};

// ---------------------------------------------------------------------------------------------------------------
// The GPU's memory.

constexpr size_t kPhysicalBytes = 0x20000000u;  // the GPU's memory: every read stops at its end
size_t PhysicalRoom(size_t physical) { return physical < kPhysicalBytes ? kPhysicalBytes - physical : 0; }

// The host's mapping of the guest's physical memory: a page of the guest's 0xA0000000 view can be unmapped when the
// game allocated it through another view (Call of Duty 3's side138), so the GPU's data is read through this one.
const uint8_t* PhysicalBase() {
  static std::atomic<const uint8_t*> physical{nullptr};
  const uint8_t* p = physical.load(std::memory_order_acquire);
  if (!p) {
    auto* kernel = rex::system::kernel_state();
    p = kernel && kernel->memory() ? kernel->memory()->physical_membase() : nullptr;
    physical.store(p, std::memory_order_release);
  }
  return p;
}

// The GPU's data at a physical address (as fetch constants hold them).
const uint8_t* GpuPointer(const uint8_t* base, uint32_t physical) {
  const uint8_t* p = PhysicalBase();
  return p ? p + physical : base + (0xA0000000u | physical);
}

// A big-endian word of the GPU's memory at a physical address, 0 past its end.
uint32_t GpuU32(const uint8_t* base, uint32_t physical) {
  if (PhysicalRoom(physical) < 4) return 0;
  uint32_t v;
  std::memcpy(&v, GpuPointer(base, physical), 4);
  return __builtin_bswap32(v);
}

float GpuF32(const uint8_t* base, uint32_t physical) {
  const uint32_t bits = GpuU32(base, physical);
  float f;
  std::memcpy(&f, &bits, 4);
  return f;
}

// [cod4-r13] 2026-11-24: a 16-bit half float (sign, 5 exponent bits, 10 mantissa bits). IW3's texture coordinate
// halves (Vec2PackTexCoords) are this form for every value a texture coordinate takes (0.5 is 0x3800, 2 is 0x4000).
// [x360-native-gpu-mem] Delegated to shared iw::x360::gpu::XenosVertex::HalfToFloat.
float HalfToFloat(uint32_t h) {
  return iw::x360::gpu::XenosVertex::HalfToFloat(static_cast<uint16_t>(h & 0xFFFFu));
}

// [cod4-r13] a corner's texture coordinate: the world's (44 bytes) two floats at +0x14; a model's (32 bytes) one word
// at +0x14, u its high half and v its low (cod4_native_model_uv_halves)
void TexCoordAt(const uint8_t* base, uint32_t v, bool model, float* u_out, float* v_out) {
  if (model && REXCVAR_GET(cod4_native_model_uv_halves)) {
    const uint32_t word = GpuU32(base, v + 0x14u);
    *u_out = HalfToFloat(word >> 16);
    *v_out = HalfToFloat(word & 0xFFFFu);
    return;
  }
  *u_out = GpuF32(base, v + 0x14u);
  *v_out = GpuF32(base, v + 0x18u);
}

// A 16-bit index of the GPU's memory (big-endian, the high half of its word when it starts the word).
uint32_t GpuU16(const uint8_t* base, uint32_t physical) {
  return (GpuU32(base, physical & ~3u) >> ((physical & 2u) ? 0u : 16u)) & 0xFFFFu;
}

// A guest address on the host: the console's 0xA0000000 view of its physical memory (the device, the heaps' buffers
// and the textures) through the host's whole mapping of it (a page of the guest's own view of it can be unmapped, as
// Call of Duty 3's side138 found); everything else through the guest's own view.
// [cod4-r10] 2026-11-24: the 0xE0000000 view is the same physical memory a page further on (its address 0xE0000000
// + x is physical x + 0x1000). The SDK maps base + 0xE0000000 there itself where it can, and where the host's pages
// are bigger than 4 KB (Windows, macOS on arm64) adds that page back on each read: base + addr +
// rex::memory::detail::PhysicalHostOffset(addr), as GuestPtr reads it. Round 9 added that offset to the physical
// mapping instead, which was a page short on Linux and fed multiplayer's draws the wrong bytes (a dark picture, run
// cod4r10).
const uint8_t* Host(const uint8_t* base, uint32_t addr) {
  if (addr >= 0xA0000000u && addr < 0xE0000000u) {
    if (const uint8_t* physical = PhysicalBase()) return physical + (addr & 0x1FFFFFFFu);
  }
  if (addr >= 0xE0000000u) return base + addr + rex::memory::detail::PhysicalHostOffset(addr);
  return base + addr;
}

uint32_t LoadU32(const uint8_t* base, uint32_t addr) {
  uint32_t v;
  std::memcpy(&v, Host(base, addr), 4);
  return __builtin_bswap32(v);
}

uint16_t LoadU16(const uint8_t* base, uint32_t addr) {
  uint16_t v;
  std::memcpy(&v, Host(base, addr), 2);
  return __builtin_bswap16(v);
}

uint8_t LoadU8(const uint8_t* base, uint32_t addr) { return *Host(base, addr); }

float LoadF32(const uint8_t* base, uint32_t addr) {
  const uint32_t bits = LoadU32(base, addr);
  float f;
  std::memcpy(&f, &bits, 4);
  return f;
}

// The text at addr (printable, at most 63 characters), "-" when none, "?" when not text.
std::string Text(const uint8_t* base, uint32_t addr) {
  if (!IsGuestData(addr) || !IsGuestData(addr + 64u)) return "-";
  std::string out;
  for (uint32_t i = 0; i < 63; ++i) {
    const unsigned char c = LoadU8(base, addr + i);
    if (c == 0) return out;
    if (c < 32 || c > 126) return "?";
    out += char(c);
  }
  return out;
}

// The name a record starts with (a material, a technique, a shader).
std::string NameOf(const uint8_t* base, uint32_t record) {
  return IsGuestData(record) ? Text(base, LoadU32(base, record)) : std::string("-");
}

// Where the textures' fetch constants were found in their Direct3D records, by offset / 4 (BoundTexture), for the log.
std::atomic<uint32_t> g_fetch_found[16];
std::atomic<uint32_t> g_fetch_missed{0};

// A plausible texture fetch constant: its type bits 2 (a texture), an address, a format, a known size.
bool LooksLikeTextureFetch(const std::array<uint32_t, 6>& fetch) {
  const uint32_t width = (fetch[2] & 0x1FFFu) + 1, height = ((fetch[2] >> 13) & 0x1FFFu) + 1;
  return (fetch[0] & 3u) == 2u && (fetch[1] & 0x1FFFF000u) != 0 && width <= 8192 && height <= 8192 &&
         (fetch[1] & 0x3Fu) != 0;
}

// What a sampler has bound: the state holds the image + 4, and there the pointer to the image's Direct3D texture,
// whose fetch constant (six words) is at kTextureFetch as in Call of Duty 3's records; the record's other places
// from +0x10 to +0x2C are tried too when that one doesn't look like one (counted for the log). Nothing when none
// does.
// [waw-decomp-cod4] 2026-11-11 09:55: split in two: TextureAt reads what a holder (a word that points to a Direct3D
// texture) holds; the world's lightmap pages are found through such holders too (SetMeshes).
TextureRef TextureAt(const uint8_t* base, uint32_t holder);

TextureRef BoundTexture(const uint8_t* base, uint32_t state, uint32_t sampler) {
  if (sampler >= 26) return TextureRef{};
  return TextureAt(base, LoadU32(base, state + kStateSamplerTextures + 4u * sampler));
}

TextureRef TextureAt(const uint8_t* base, uint32_t holder) {
  TextureRef ref;
  if (!IsGuestData(holder)) return ref;
  const uint32_t texture = LoadU32(base, holder);
  if (!IsGuestData(texture)) return ref;
  constexpr uint32_t kTried[] = {kTextureFetch, 0x18u, 0x20u, 0x10u, 0x14u, 0x24u, 0x28u, 0x2Cu};
  for (const uint32_t offset : kTried) {
    for (uint32_t w = 0; w < 6; ++w) ref.fetch[w] = LoadU32(base, texture + offset + 4u * w);
    if (LooksLikeTextureFetch(ref.fetch)) {
      ref.texture = texture;
      g_fetch_found[offset / 4u].fetch_add(1, std::memory_order_relaxed);
      return ref;
    }
  }
  g_fetch_missed.fetch_add(1, std::memory_order_relaxed);
  ref.fetch = {};
  return ref;
}
// [waw-decomp-cod4] 2026-11-11 12:25: a static model instance's placement. The campaign's 0x820FC6C0 (kind 1 of
// 0x820FCE28's groups; cod4mp's 0x8212D300) builds each instance's world matrix (the record at *(world + 0x2FC) +
// 0x2C x instance: its origin at +4 less the view's offset, its three packed axes at +0x10 unpacked with vupkd3d128
// and scaled by 8208.03125 / -24624.09375, i.e. x / 511, times the instance's scale) and writes it straight into the
// command buffer, not through the device's copy of the registers at +0x780 (which keeps the identity that the tess
// function 0x821046F0 set as the object's placement): a SET_CONSTANT packet, header 0xC0102D00 | *(device + 0x31A4),
// then 0x10 (c4, where the pass's code constant 58 goes), then the four rows; the device's write pointer
// *(device + 0x30) is left on its last word (the next write goes 4 bytes on), and 0x8209BD80 is called right after.
// So at the draw the four registers are read from the packet just before the write pointer. False when no such packet
// is there (0x820FCB60's kind and any other path): then the device's copy is kept, as before.
// [waw-decomp-cod4] 2026-11-11 round 5: the same reading for the packet before the last one (CommandPacketRegisters,
// `earlier` true): 0x820FC6C0 writes the model's place in the model lighting texture (c8, then c9 to c11 zero) in a
// packet of its own just before the world matrix's (c4, the last one). Each packet starts with three NOP words
// (0x80000000) after the write pointer and its header is then moved on so that its 16 floats start on 16 bytes (its
// decompile: `(0xfffffff8 - p & 0xf) + p`), so the earlier packet's header is 18 to 21 words before the last one's.
// Candidate 9 (run cod4mpside6) stepped back by whole packets of 18 words, missing it when padding sat between: its
// first model took the device's copy of c8 (0 0 0 0), a stale one for these models, and models came out white or black.
bool CommandPacketRegisters(const uint8_t* base, uint32_t device, uint32_t first_register, bool earlier,
                            float rows[4][4]) {
  constexpr uint32_t kCommandWritePointer = 0x30u;
  constexpr uint32_t kSetConstantHeader = 0xC0102D00u;  // a type-3 packet, SET_CONSTANT (0x2D), 17 words after it
  constexpr uint32_t kPacketLastWord = 17u * 4u;         // the header's distance from the packet's last word
  const uint32_t write = LoadU32(base, device + kCommandWritePointer);
  if (!IsGuestData(write) || !IsGuestData(write - kPacketLastWord)) return false;
  const auto is_header = [base](uint32_t at) {
    return IsGuestData(at) && (LoadU32(base, at) & 0xFFFFFF00u) == kSetConstantHeader;
  };
  uint32_t header = write - kPacketLastWord;
  if (!is_header(header)) return false;
  if (earlier) {
    uint32_t found = 0;
    for (uint32_t back = 18; back <= 21 && found == 0; ++back)
      if (is_header(header - 4u * back)) found = header - 4u * back;
    if (found == 0) return false;
    header = found;
  }
  if (LoadU32(base, header + 4u) != 4u * first_register) return false;
  float placed[4][4];
  for (uint32_t r = 0; r < 4; ++r)
    for (uint32_t k = 0; k < 4; ++k) {
      placed[r][k] = LoadF32(base, header + 8u + 16u * r + 4u * k);
      if (!std::isfinite(placed[r][k]) || std::fabs(placed[r][k]) > 1e7f) return false;
    }
  std::memcpy(rows, placed, sizeof placed);
  return true;
}

bool InstancePlacement(const uint8_t* base, uint32_t device, uint32_t first_register, float rows[4][4]) {
  return CommandPacketRegisters(base, device, first_register, false, rows);
}


// Direct3D's SetTexture 0x82099D38 (called by 0x820D4D28 with the word at the state's sampler entry): the texture
// bound to sampler s is kept at device + 0x30F8 + 4 s, and the GPU's fetch constant built from its record (+0x1C to
// +0x30) at device + 0x480 + 24 s. The world's lightmaps are bound there without a pass argument (run cod4side7: the
// lm_r0c0 passes have only the color map's), so they are read from the device.
constexpr uint32_t kDeviceBoundTextures = 0x30F8u;
constexpr uint32_t kDeviceFetchConstants = 0x480u;

TextureRef DeviceTexture(const uint8_t* base, uint32_t device, uint32_t sampler) {
  TextureRef ref;
  const uint32_t texture = LoadU32(base, device + kDeviceBoundTextures + 4u * sampler);
  if (!IsGuestData(texture)) return ref;
  for (uint32_t w = 0; w < 6; ++w)
    ref.fetch[w] = LoadU32(base, device + kDeviceFetchConstants + 24u * sampler + 4u * w);
  if (LooksLikeTextureFetch(ref.fetch)) ref.texture = texture;
  return ref;
}

// [waw-decomp-cod4] 08:55: the world's surfaces as 0x8210C618 (the lit world's tess loop) walks them: 0x48 bytes
// each in the array at *(0x835A0F10) + 0x2F4; +0x04 the first vertex (the stream's offset is it x 44), +0x0C the
// first index (the draw's), +0x2C the lightmap index (0x1F: none), +0x2D the image index at its context +0x08. A batch
// is drawn with its first surface's first index and the stream set from its +0x04, so the draw finds its surface by
// those two (by the first index alone when no offset matches). -1 when not found.
#if defined(COD4_MP)
// [waw-decomp-cod4] 2026-11-11 round 5: cod4mp's world pointer, read from its own code. The campaign's static model
// draw 0x820FC6C0 loads the world plainly (the decompile's `iVar10 = DAT_835a0f10`, line 71 of the function); the
// same function in cod4mp, 0x8212D300 (round 4's match), has `iVar10 = DAT_84cd3510` at the same line. Round 3's
// 0x84CD0F10 (taken by the block's offset) held no world: run cod4mpside5 found no surface for any draw ("lightmap
// pages by index, the array not found").
constexpr uint32_t kWorldPointer = 0x84CD3510u;
#else
constexpr uint32_t kWorldPointer = 0x835A0F10u;
#endif
constexpr uint32_t kLightmapSampler = 3;  // the lm shaders' tf3 (KeepWorldDraw)

// [waw-decomp-cod4] 2026-11-11 12:00: the world (*kWorldPointer), 0 when none. In cod4mp, whose address is taken
// from the campaign's by the block's offset (not read from its own code), only a world whose name starts with
// "maps/" (GfxWorld's first field) is taken.
uint32_t TheWorld(const uint8_t* base) {
  const uint32_t world = LoadU32(base, kWorldPointer);
  if (!IsGuestData(world)) return 0;
#if defined(COD4_MP)
  if (Text(base, LoadU32(base, world)).rfind("maps/", 0) != 0) return 0;
#endif
  return world;
}

int FindSurface(const uint8_t* base, uint32_t first_index, uint32_t stream_offset, uint32_t& lightmap,
                uint32_t& probe) {
  const uint32_t address = TheWorld(base);
  if (address == 0) return -1;
  const LoadedWorld world(base, address, LoadU32);
  const int number = world.FindSurface(first_index, stream_offset);
  if (number >= 0) {
    lightmap = LoadU8(base, world.SurfaceAddress(number) + LoadedWorld::kSurfaceLightmap);
    probe = LoadU8(base, world.SurfaceAddress(number) + LoadedWorld::kSurfaceReflectionProbe);
  }
  return number;
}

// Keeps one lit world draw: everything the native picture needs is copied or noted now, at the game's own draw.
// [cod4-r7] 2026-11-24: one corner as ngl_vk takes it (MeshFor's layout): position, texture coordinate, lightmap
// coordinate (none on a model's 32-byte corner), color
constexpr size_t kCornerFloats = 11;  // NGL_VK_CORNER_FLOATS (checked where ngl_vk is built in)
#if defined(COD4_NGL_VK)
static_assert(kCornerFloats == NGL_VK_CORNER_FLOATS, "ngl_vk's corner changed");
#endif
void CornerAt(const uint8_t* base, uint32_t vertices, uint32_t stride, bool model, uint32_t vertex_index,
              float out[kCornerFloats]) {
  const uint32_t v = vertices + vertex_index * stride;
  const uint32_t color = GpuU32(base, v + 0x10u);  // 0xAARRGGBB
  float color_bits;
  std::memcpy(&color_bits, &color, 4);  // as ngl_vk takes it: bytes blue, green, red, alpha
  float tu, tv;  // [cod4-r13]
  TexCoordAt(base, v, model, &tu, &tv);
  const float corner[kCornerFloats] = {
      GpuF32(base, v), GpuF32(base, v + 4u), GpuF32(base, v + 8u), tu, tv,
      model ? 0.0f : GpuF32(base, v + 0x1Cu), model ? 0.0f : GpuF32(base, v + 0x20u), color_bits, 0.0f, 0.0f, 0.0f};
  std::memcpy(out, corner, sizeof corner);
}

void KeepWorldDraw(const uint8_t* base, uint32_t state, uint32_t source, uint32_t device, uint32_t base_vertex,
                   uint32_t first_index, uint32_t index_count, uint32_t technique_type, Frame& f, bool model,
                   uint32_t surface_type) {
  if (f.meshes.size() >= kMaxMeshDraws) {
    ++f.dropped;
    return;
  }
  const uint32_t material = LoadU32(base, state + kStateMaterial), pass = LoadU32(base, state + kStatePass);
  const uint32_t index_buffer = LoadU32(base, state + kStateIndexBuffer);
  const uint32_t stride = LoadU32(base, state + kStateStream0);
  const uint32_t vertex_buffer = LoadU32(base, state + kStateStream0 + 4u);
  const uint32_t offset = LoadU32(base, state + kStateStream0 + 8u);
  if (!IsGuestData(material) || !IsGuestData(pass) || !IsGuestData(index_buffer) || !IsGuestData(vertex_buffer) ||
      stride != (model ? kModelStride : kWorldStride) || index_count == 0 || index_count > kMaxMeshIndices ||
      index_count % 3 != 0) {
    ++f.misread;
    // [cod4-r7] 2026-11-24: which corners the kinds not drawn before have
    if (surface_type >= 2)
      ++f.r7_misread[{surface_type, stride, LoadU32(base, state + kStateStream0 - 4u)}];
    return;
  }
  MeshDraw m;
  m.material = material;
  m.technique_type = technique_type;
  for (uint32_t k = 0; k < 4; ++k) m.viewport[k] = static_cast<int32_t>(LoadU32(base, state + kStateViewport + 4u * k));
  ++f.viewports_3d[m.viewport];  // [cod4-r19]
  {  // [cod4-r19f] the draw's depth range (DepthBand); a value outside 0 to 1 leaves the default (1 to 0)
    const float near_value = LoadF32(base, state + kStateDepthNear), far_value = LoadF32(base, state + kStateDepthFar);
    if (near_value >= 0.0f && near_value <= 1.0f && far_value >= 0.0f && far_value <= 1.0f)
      m.depth_near = near_value, m.depth_far = far_value;
  }
  m.first_index = first_index;
  m.index_count = index_count;
  m.base_vertex = base_vertex;
  m.stride = stride;
  m.vertices = (LoadU32(base, vertex_buffer + kBufferData) & 0x1FFFFFFCu) + offset;
  const bool wide = (LoadU32(base, index_buffer) >> 31) != 0;
  const uint32_t indices =
      (LoadU32(base, index_buffer + kBufferData) & 0x1FFFFFFFu) + (wide ? 4u : 2u) * first_index;
  // the indices now (a buffer the game fills anew each frame would have others later); the fingerprint is FNV-1a
  // over the vertex address, the stride and the vertices used
  uint64_t key = 14695981039346656037ull;
  auto mix = [&key](uint32_t word) {
    for (int b = 0; b < 4; ++b) key = (key ^ ((word >> (8 * b)) & 0xFFu)) * 1099511628211ull;
  };
  mix(m.vertices);
  mix(m.stride);
  m.used.resize(index_count);
  for (uint32_t i = 0; i < index_count; ++i) {
    m.used[i] = base_vertex + (wide ? GpuU32(base, indices + 4u * i) : GpuU16(base, indices + 2u * i));
    mix(m.used[i]);
  }
  m.key = key;
  m.model = model;
  if (!model) m.surface = FindSurface(base, first_index, offset, m.lightmap_index, m.probe_index);
  // [cod4-r7] 2026-11-24: a skinned model's corners now, while they are the ones this draw uses
  if (surface_type == kSkinnedModelSurfaces) {
    m.dynamic = true;
    m.own_corners.resize(size_t(index_count) * kCornerFloats);
    for (uint32_t i = 0; i < index_count; ++i)
      CornerAt(base, m.vertices, m.stride, model, m.used[i], &m.own_corners[size_t(i) * kCornerFloats]);
  }
  // the pass's arguments: where the world-view-projection goes, and which samplers take the color map and the
  // lightmaps
  const uint32_t argument_count = uint32_t(LoadU8(base, pass + kPassArgumentCounts)) +
                                  LoadU8(base, pass + kPassArgumentCounts + 1u) +
                                  LoadU8(base, pass + kPassArgumentCounts + 2u);
  const uint32_t arguments = LoadU32(base, pass + kPassArguments);
  const uint32_t texture_count = LoadU8(base, material + kMaterialTextureCount);
  const uint32_t textures = LoadU32(base, material + kMaterialTextures);
  int matrix_register = -1, color_sampler = -1, first_sampler = -1, primary_sampler = -1, secondary_sampler = -1;
  int world_register = -1;
  int model_lighting_sampler = -1;  // [waw-decomp-cod4] 2026-11-11 round 5
  uint32_t material_samplers = 0;  // the samplers the pass's material textures go to, one bit each
  for (uint32_t i = 0; i < argument_count && i < 64 && IsGuestData(arguments); ++i) {
    const uint32_t argument = arguments + 8u * i;
    const uint32_t type = LoadU16(base, argument), destination = LoadU16(base, argument + 2u);
    const uint32_t value = LoadU32(base, argument + 4u);
    if (type == 3) {  // a code constant for the vertex shader: index, first row, row count
      const uint32_t index = value >> 16, first_row = (value >> 8) & 0xFFu;
      const CodeMatrix matrix(index);
      if (first_row == 0 && matrix_register < 0 &&
          (matrix.Is(CodeMatrix::kViewProjection) || matrix.Is(CodeMatrix::kWorldViewProjection))) {
        matrix_register = static_cast<int>(destination);
        m.matrix_index = index;
        m.columns = matrix.RegistersAreColumns();
      }
      if (first_row == 0 && matrix.Is(CodeMatrix::kWorld)) {
        world_register = static_cast<int>(destination);
        m.world_columns = matrix.RegistersAreColumns();
      }
    } else if (type == 2) {  // one of the material's textures, by its name's hash
      if (first_sampler < 0) first_sampler = static_cast<int>(destination);
      if (destination < 32) material_samplers |= 1u << destination;
      for (uint32_t t = 0; t < texture_count && t < 16 && IsGuestData(textures); ++t)
        if (LoadU32(base, textures + 12u * t) == value && LoadU8(base, textures + 12u * t + 7u) == kSemanticColorMap)
          color_sampler = static_cast<int>(destination);
    } else if (type == 4) {  // a code image
      if (value == kCodeImageLightmapPrimary) primary_sampler = static_cast<int>(destination);
      if (value == kCodeImageLightmapSecondary) secondary_sampler = static_cast<int>(destination);
      // [waw-decomp-cod4] 2026-11-11 round 5: the model lighting texture (World at War's helper read the same
      // engine's code image 3 in the low half of the word: "4/4/00000003", WAW-NATIVE.md round 3)
      if ((value & 0xFFFFu) == kCodeImageModelLighting && model_lighting_sampler < 0)
        model_lighting_sampler = static_cast<int>(destination);
    }
  }
  if (matrix_register < 0 || matrix_register > 252) {
    ++f.no_matrix;
    return;
  }
  const bool color_fallback = color_sampler < 0;  // [cod4-r13]
  if (color_sampler < 0) color_sampler = first_sampler;
  if (color_sampler >= 0) m.color = BoundTexture(base, state, static_cast<uint32_t>(color_sampler));
  // [cod4-r13] 2026-11-24: after the models' texture coordinates (cod4r13), flat purple is left on some model and
  // world surfaces (walls, trims, the gun) whatever their coordinates: one color over the whole surface, as a flat
  // normal map's would be. Logged once a material: the draws whose color map was not found by its semantic (the first
  // material sampler taken instead), with the pass's arguments and the material's texture table (name hash, semantic)
  // and the format of what was taken, to see which texture the color map is.
  const bool tiny_color = m.color.texture != 0 && (m.color.fetch[2] & 0x1FFFu) < 8u && ((m.color.fetch[2] >> 13) & 0x1FFFu) < 8u;
  // or a DXN (two-channel) texture taken, or one of 8 x 8 texels or fewer (one color)
  if ((color_fallback || (m.color.fetch[1] & 0x3Fu) == 49u || tiny_color) && !f.quiet) {
    static std::map<uint32_t, int> logged;
    if (logged.size() < 24 && logged.emplace(material, 1).second) {
      std::string args, table;
      for (uint32_t i = 0; i < argument_count && i < 24 && IsGuestData(arguments); ++i) {
        char entry[40];
        std::snprintf(entry, sizeof entry, " %u:%u:%08X", LoadU16(base, arguments + 8u * i),
                      LoadU16(base, arguments + 8u * i + 2u), LoadU32(base, arguments + 8u * i + 4u));
        args += entry;
      }
      for (uint32_t t = 0; t < texture_count && t < 16 && IsGuestData(textures); ++t) {
        char entry[48];
        std::snprintf(entry, sizeof entry, " %08X/s%u/%u", LoadU32(base, textures + 12u * t),
                      LoadU8(base, textures + 12u * t + 7u), LoadU8(base, textures + 12u * t + 6u));
        table += entry;
      }
      REXLOG_INFO("cod4: native side: r13 color map check ({}): material \"{}\" technique type {} ({}), "
                  "arguments{}; textures (hash/semantic/sampler state){}; taken sampler {} texture {:08X} format {} "
                  "{}x{}", color_fallback ? "not found by its semantic" : tiny_color ? "a texture of 8 x 8 or fewer taken" : "a DXN texture taken",
                  NameOf(base, material), technique_type, model ? "model" : "world", args, table,
                  color_sampler, m.color.texture, m.color.fetch[1] & 0x3Fu, (m.color.fetch[2] & 0x1FFFu) + 1,
                  ((m.color.fetch[2] >> 13) & 0x1FFFu) + 1);
    }
  }
  if (primary_sampler >= 0) m.lightmap_primary = BoundTexture(base, state, static_cast<uint32_t>(primary_sampler));
  if (secondary_sampler >= 0)
    m.lightmap_secondary = BoundTexture(base, state, static_cast<uint32_t>(secondary_sampler));
  // no lightmap among the arguments: the first two textures the device has bound beside the material's (samplers 1
  // to 7), taken as the primary and the secondary lightmap (in Killhouse the primary is sampler 3, the lm_r0c0
  // shaders' tf3, both lightmaps stacked in it: LightmapFor)
  // [waw-decomp-cod4] 09:00: the lm shaders read the lightmap at tf3, and run cod4side13 showed sampler 3 holds the
  // page of the surface's lightmap index (index 0 B21D8F84 1024 x 2048, 1 B21D9020 512 x 2048, 2 B21D90BC 512 x 1024)
  // while samplers 1 and 2 often hold other images (B216B5C8, B216B614, ... 0x4C apart: probably the reflection
  // probes, bound by the surface's +0x2D), which the scan below took as the lightmap for most draws. So sampler 3
  // first, when no material texture goes there and it holds a 32-bit texture twice as tall as wide.
  if (!model && primary_sampler < 0 && secondary_sampler < 0 && !(material_samplers & (1u << kLightmapSampler))) {
    const TextureRef ref = DeviceTexture(base, device, kLightmapSampler);
    const uint32_t width = (ref.fetch[2] & 0x1FFFu) + 1, height = ((ref.fetch[2] >> 13) & 0x1FFFu) + 1;
    // [waw-decomp-cod4] 2026-11-11 round 5: or four times as tall, as 2D textures (fetch word 5's dimension 1; the
    // reflection probes are cubes): mp_crash's page is 512 x 2048 (run cod4mpside7: AEE63060), as Killhouse's index 1
    // (B21D9020, above); with twice-as-tall only, cod4mp checked no page at all and took what sampler 3 held: for 479
    // of index 0's 490 draws at frame 1200 another image (AEE01E80, AEE02178, ... 0x4C apart: the reflection probes),
    // and the walls came out white
    const bool flat = ((ref.fetch[5] >> 9) & 3u) == 1u;
    if (ref.texture != 0 && (ref.fetch[1] & 0x3Fu) == 6 && flat && (height == 2 * width || height == 4 * width)) {
      m.lightmap_primary = m.lightmap_secondary = ref;
      primary_sampler = secondary_sampler = static_cast<int>(kLightmapSampler);
      m.page_checked = true;
    }
  }
  if (!model && primary_sampler < 0 && secondary_sampler < 0) {
    int found = 0;
    for (uint32_t sampler = 1; sampler < 8 && found < 2; ++sampler) {
      if (material_samplers & (1u << sampler)) continue;
      const TextureRef ref = DeviceTexture(base, device, sampler);
      if (ref.texture == 0) continue;
      (found == 0 ? m.lightmap_primary : m.lightmap_secondary) = ref;
      (found == 0 ? primary_sampler : secondary_sampler) = static_cast<int>(sampler);
      ++found;
    }
    if (found == 1) m.lightmap_secondary = m.lightmap_primary;
  }
  if (world_register >= 0 && world_register <= 252)
    for (uint32_t r = 0; r < 4; ++r)
      for (uint32_t k = 0; k < 4; ++k)
        m.world_rows[r][k] = LoadF32(base, device + kDeviceVertexConstants +
                                               16u * (static_cast<uint32_t>(world_register) + r) + 4u * k);
  // [waw-decomp-cod4] 2026-11-11 12:25: a static model's own placement, from the command buffer (InstancePlacement)
  bool placed_by_instance = false;
  if (model && world_register >= 0 && world_register <= 252 &&
      InstancePlacement(base, device, static_cast<uint32_t>(world_register), m.world_rows)) {
    ++f.model_placed;
    placed_by_instance = true;
  }
  // [waw-decomp-cod4] 2026-11-11 round 5: a static model's light: the model lighting texture (code image 3, by the
  // pass's argument, else the first 3D texture the device has bound in samplers 0 to 15, as World at War's helper
  // found it) and the model's place in it, c8 (0x820FC6C0's packet beside the placement's; else the device's copy)
  if (model) {
    int sampler = model_lighting_sampler;
    for (uint32_t s = 0; s < 16 && sampler < 0; ++s) {
      const TextureRef ref = DeviceTexture(base, device, s);
      if (ref.texture != 0 && ((ref.fetch[5] >> 9) & 3u) == 2u) sampler = static_cast<int>(s);
    }
    if (sampler >= 0 && sampler < 16) {
      const TextureRef ref = DeviceTexture(base, device, static_cast<uint32_t>(sampler));
      if (ref.texture != 0) m.lighting_fetch = ref.fetch;
    }
    // a model placed by its instance's packet has its place in the packet before (the device's copy of c8 is another
    // model's then: left at 0, outside the texture, so it is drawn unlit); one placed otherwise, the device's copy
    float packet[4][4];
    m.lighting_place_from_packet = CommandPacketRegisters(base, device, kModelLightingPlaceRegister, true, packet);
    const uint32_t device_place = device + kDeviceVertexConstants + 16u * kModelLightingPlaceRegister;
    for (uint32_t k = 0; k < 4; ++k)
      m.lighting_place[k] = m.lighting_place_from_packet ? packet[0][k]
                            : placed_by_instance          ? 0.0f
                                                          : LoadF32(base, device_place + 4u * k);
    if (m.lighting_fetch[0] != 0) ++f.model_light_found;
    f.model_light_from_packet += m.lighting_place_from_packet;
    if (!f.quiet && f.model_light_samples < 3 && m.lighting_place_from_packet) {  // the first few: the place
      ++f.model_light_samples;
      REXLOG_INFO("cod4: native side: model light sample: material \"{}\", place {:.5f} {:.5f} {:.5f} {:.5f} (from "
                  "the command buffer's packet)", NameOf(base, material), m.lighting_place[0], m.lighting_place[1],
                  m.lighting_place[2], m.lighting_place[3]);
    }
  }
  for (uint32_t r = 0; r < 4; ++r)
    for (uint32_t k = 0; k < 4; ++k)
      m.rows[r][k] = LoadF32(base, device + kDeviceVertexConstants +
                                        16u * (static_cast<uint32_t>(matrix_register) + r) + 4u * k);
  if (!m.columns) ++f.as_rows;
  for (uint32_t k = 0; k < 4; ++k) {
    m.sun_position[k] = LoadF32(base, source + kSourceCodeConstants + 16u * kCodeConstantSunPosition + 4u * k);
    m.sun_diffuse[k] = LoadF32(base, source + kSourceCodeConstants + 16u * kCodeConstantSunDiffuse + 4u * k);
  }
  const uint32_t entry = LoadU8(base, material + kMaterialStateEntries + technique_type);
  const uint32_t state_table = LoadU32(base, material + kMaterialStateTable);
  m.state0 = entry != 0xFFu && IsGuestData(state_table) ? LoadU32(base, state_table + 8u * entry) : 0x800u;
  // [acct2-bro] 2026-11-28 iw3fix1128 b2 (D1): and word 1 (depth write and test, polygon offset)
  m.state1 = entry != 0xFFu && IsGuestData(state_table) ? LoadU32(base, state_table + 8u * entry + 4u) : 0x1u;
  if (model) {  // 10:10: the static models: the first two of a kept frame in short
    ++f.model_draws;
    if (!f.quiet && f.model_samples < 2) {  // [waw-decomp-cod4] round 6: saved frames only
      ++f.model_samples;
      const uint32_t v = m.vertices + m.used[0] * stride;
      REXLOG_INFO("cod4: native side: model sample: material \"{}\", technique type {}, {} indices, color map "
                  "{:08X} (sampler {}), matrix code constant {} at c{}, world matrix at c{} (moves by {:.1f} {:.1f} "
                  "{:.1f}); first corner {:.2f} {:.2f} {:.2f}, color {:08X}, texture coordinate {:.4f} {:.4f} (words at "
                  "+0x14 {:08X}, +0x18 {:08X}, +0x1C {:08X}; as two halves of +0x14: {:.4f} {:.4f})",
                  NameOf(base, material), technique_type, index_count, m.color.texture, color_sampler,
                  m.matrix_index, matrix_register, world_register, m.world_rows[0][3], m.world_rows[1][3],
                  m.world_rows[2][3], GpuF32(base, v), GpuF32(base, v + 4u), GpuF32(base, v + 8u),
                  GpuU32(base, v + 0x10u), GpuF32(base, v + 0x14u), GpuF32(base, v + 0x18u),
                  GpuU32(base, v + 0x14u), GpuU32(base, v + 0x18u), GpuU32(base, v + 0x1Cu),
                  HalfToFloat(GpuU32(base, v + 0x14u) >> 16), HalfToFloat(GpuU32(base, v + 0x14u) & 0xFFFFu));
    }
  } else if (!f.quiet && f.samples < 6) {  // the first ones of a kept frame in full (08:55: 6, was 3; round 6: saved)
    ++f.samples;
    std::string listed;
    for (uint32_t i = 0; i < argument_count && i < 24 && IsGuestData(arguments); ++i) {
      char entry[48];
      std::snprintf(entry, sizeof entry, " %u:%u:%08X", LoadU16(base, arguments + 8u * i),
                    LoadU16(base, arguments + 8u * i + 2u), LoadU32(base, arguments + 8u * i + 4u));
      listed += entry;
    }
    std::string bound;
    for (uint32_t sampler = 0; sampler < 16; ++sampler) {
      const TextureRef ref = DeviceTexture(base, device, sampler);
      if (ref.texture == 0) continue;
      char entry[64];
      std::snprintf(entry, sizeof entry, " s%u:%08X fmt %u %ux%u", sampler, ref.texture, ref.fetch[1] & 0x3Fu,
                    (ref.fetch[2] & 0x1FFFu) + 1, ((ref.fetch[2] >> 13) & 0x1FFFu) + 1);
      bound += entry;
    }
    float uv_low[2] = {1e30f, 1e30f}, uv_high[2] = {-1e30f, -1e30f};
    for (const uint32_t vertex : m.used) {
      for (uint32_t k = 0; k < 2; ++k) {
        const float value = GpuF32(base, m.vertices + vertex * stride + 0x1Cu + 4u * k);
        uv_low[k] = std::min(uv_low[k], value);
        uv_high[k] = std::max(uv_high[k], value);
      }
    }
    REXLOG_INFO("cod4: native side: sample: lightmap coordinates u {:.4f} to {:.4f}, v {:.4f} to {:.4f}", uv_low[0],
                uv_high[0], uv_low[1], uv_high[1]);
    // [waw-decomp-cod4] 08:55: the page: the surface's lightmap index beside the texture the lightmap is read from,
    // and the fetch constants' signs (dword 0 bits 2-9, two bits a channel x y z w: 0 unsigned, 1 signed, 2 biased,
    // 3 gamma)
    auto signs = [](uint32_t dword0) {
      char text[8];
      std::snprintf(text, sizeof text, "%u%u%u%u", (dword0 >> 2) & 3u, (dword0 >> 4) & 3u, (dword0 >> 6) & 3u,
                    (dword0 >> 8) & 3u);
      return std::string(text);
    };
    REXLOG_INFO("cod4: native side: sample: surface {} (lightmap index {}, +0x2D {}), first index {}, stream offset "
                "{} ({} corners); the lightmap read: sampler {} texture {:08X} fetch {:08X} {:08X} {:08X} signs {}; "
                "the color map's signs {} (format {})",
                m.surface, m.lightmap_index, m.probe_index, first_index, offset, offset / kWorldStride,
                primary_sampler, m.lightmap_primary.texture, m.lightmap_primary.fetch[0], m.lightmap_primary.fetch[1],
                m.lightmap_primary.fetch[2], signs(m.lightmap_primary.fetch[0]), signs(m.color.fetch[0]),
                m.color.fetch[1] & 0x3Fu);
    REXLOG_INFO("cod4: native side: sample arguments (type:destination:value):{}; the device's samplers:{}; world "
                "matrix at c{}: moves by {:.1f} {:.1f} {:.1f}", listed, bound, world_register, m.world_rows[0][3],
                m.world_rows[1][3], m.world_rows[2][3]);
    const uint32_t v = m.vertices + m.used[0] * stride;
    const float p[3] = {GpuF32(base, v), GpuF32(base, v + 4u), GpuF32(base, v + 8u)};
    float q[3] = {};
    for (int r = 0; r < 3; ++r)
      q[r] = m.world_columns
                 ? p[0] * m.world_rows[r][0] + p[1] * m.world_rows[r][1] + p[2] * m.world_rows[r][2] + m.world_rows[r][3]
                       : p[0] * m.world_rows[0][r] + p[1] * m.world_rows[1][r] + p[2] * m.world_rows[2][r] +
                             m.world_rows[3][r];
    float clip[4];
    for (int r = 0; r < 4; ++r)
      clip[r] = m.columns ? q[0] * m.rows[r][0] + q[1] * m.rows[r][1] + q[2] * m.rows[r][2] + m.rows[r][3]
                          : q[0] * m.rows[0][r] + q[1] * m.rows[1][r] + q[2] * m.rows[2][r] + m.rows[3][r];
    REXLOG_INFO("cod4: native side: sample: material \"{}\", technique type {} \"{}\", {} indices from {} (base "
                "vertex {}), vertices at {:08X}; matrix (code constant {}) "
                "at c{}, samplers color {} primary {} secondary {}; textures "
                "{:08X} {:08X} {:08X}, color fetch {:08X} {:08X} {:08X}; state word 0 {:08X}; first corner {:.1f} "
                "{:.1f} {:.1f} -> clip {:.2f} {:.2f} {:.4f} {:.2f}; sun {:.3f} {:.3f} {:.3f}, color {:.3f} {:.3f} "
                "{:.3f}",
                NameOf(base, material), technique_type, NameOf(base, LoadU32(base, state + kStateTechnique)),
                index_count, first_index, base_vertex, m.vertices, m.matrix_index,
                matrix_register, color_sampler, primary_sampler,
                secondary_sampler, m.color.texture, m.lightmap_primary.texture, m.lightmap_secondary.texture,
                m.color.fetch[0], m.color.fetch[1], m.color.fetch[2], m.state0, p[0], p[1], p[2], clip[0], clip[1],
                clip[2], clip[3], m.sun_position[0], m.sun_position[1], m.sun_position[2], m.sun_diffuse[0],
                m.sun_diffuse[1], m.sun_diffuse[2]);
  }
  if (surface_type >= 2) ++f.r7_kept[surface_type];  // [cod4-r7] 2026-11-24
  f.meshes.push_back(std::move(m));
}

// ---------------------------------------------------------------------------------------------------------------
// The helper thread: saves the native picture and the game's own of the same moment.

struct Job {
  uint64_t frame = 0;
  std::vector<uint8_t> rgba;  // the native picture, 4 bytes a pixel (red first)
  uint32_t width = 0, height = 0;
  std::string summary;  // what was drawn (without the word "to": the compare tool looks for " to <picture>")
  std::vector<std::vector<uint8_t>> variants;  // cod4_debug_native_side_variants: the same frame lit other ways
};

std::mutex g_jobs_mutex;
std::condition_variable g_jobs_cv;
std::deque<Job> g_jobs;
bool g_stop = false;
std::thread g_helper;
std::filesystem::path g_folder;
SideCaptureFn g_capture;

bool WritePpm(const std::filesystem::path& file, const uint8_t* rgba, size_t stride, uint32_t width,
              uint32_t height) {
  std::ofstream out(file, std::ios::binary);
  if (!out) return false;
  out << "P6\n" << width << " " << height << "\n255\n";
  std::string row(size_t(width) * 3, '\0');
  for (uint32_t y = 0; y < height; ++y) {
    const uint8_t* src = rgba + size_t(y) * stride;
    for (uint32_t x = 0; x < width; ++x) {
      row[x * 3] = char(src[x * 4]);
      row[x * 3 + 1] = char(src[x * 4 + 1]);
      row[x * 3 + 2] = char(src[x * 4 + 2]);
    }
    out.write(row.data(), std::streamsize(row.size()));
  }
  return bool(out);
}

uint32_t Crc32(const uint8_t* data, size_t size, uint32_t crc = 0) {
  static const std::array<uint32_t, 256> table = [] {
    std::array<uint32_t, 256> t{};
    for (uint32_t n = 0; n < 256; ++n) {
      uint32_t c = n;
      for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
      t[n] = c;
    }
    return t;
  }();
  crc = ~crc;
  for (size_t i = 0; i < size; ++i) crc = table[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
  return ~crc;
}

void PutU32(std::vector<uint8_t>& out, uint32_t v) {
  out.push_back(uint8_t(v >> 24));
  out.push_back(uint8_t(v >> 16));
  out.push_back(uint8_t(v >> 8));
  out.push_back(uint8_t(v));
}

// One PNG chunk: its length, its type, its data and the CRC of type and data.
void PutChunk(std::vector<uint8_t>& out, const char type[4], const std::vector<uint8_t>& data) {
  PutU32(out, uint32_t(data.size()));
  const size_t start = out.size();
  out.insert(out.end(), type, type + 4);
  out.insert(out.end(), data.begin(), data.end());
  PutU32(out, Crc32(out.data() + start, out.size() - start));
}

// The picture's red, green and blue as a PNG (the compare tool takes the game's picture as a .png), its data in stored
// (uncompressed) deflate blocks, so it needs nothing beyond standard C++; the file is about the size of a PPM. Written
// to <file>.part, then renamed, so a half-written file never has the real name.
bool WritePng(const std::filesystem::path& file, const rex::ui::RawImage& image) {
  const uint32_t width = image.width, height = image.height;
  std::vector<uint8_t> raw;  // each row: its filter (0, none), then its pixels
  raw.reserve((size_t(width) * 3 + 1) * height);
  for (uint32_t y = 0; y < height; ++y) {
    raw.push_back(0);
    const uint8_t* src = image.data.data() + size_t(y) * image.stride;
    for (uint32_t x = 0; x < width; ++x) raw.insert(raw.end(), src + x * 4, src + x * 4 + 3);
  }
  std::vector<uint8_t> z = {0x78, 0x01};  // zlib: deflate, a 32 KB window, no preset dictionary
  size_t at = 0;
  do {
    const uint16_t n = uint16_t(std::min<size_t>(65535, raw.size() - at));
    z.push_back(at + n == raw.size() ? 1 : 0);  // the last block, stored
    z.push_back(uint8_t(n));
    z.push_back(uint8_t(n >> 8));
    z.push_back(uint8_t(~n));
    z.push_back(uint8_t(uint16_t(~n) >> 8));
    z.insert(z.end(), raw.begin() + std::ptrdiff_t(at), raw.begin() + std::ptrdiff_t(at + n));
    at += n;
  } while (at < raw.size());
  uint32_t a = 1, b = 0;  // Adler-32 of the raw data
  for (uint8_t byte : raw) {
    a = (a + byte) % 65521u;
    b = (b + a) % 65521u;
  }
  PutU32(z, (b << 16) | a);
  std::vector<uint8_t> header;
  PutU32(header, width);
  PutU32(header, height);
  header.insert(header.end(), {8, 2, 0, 0, 0});  // 8 bits a channel, red green blue, no interlace
  std::vector<uint8_t> png = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
  PutChunk(png, "IHDR", header);
  PutChunk(png, "IDAT", z);
  PutChunk(png, "IEND", {});
  std::filesystem::path part = file;
  part += ".part";
  {
    std::ofstream out(part, std::ios::binary);
    if (!out) return false;
    out.write(reinterpret_cast<const char*>(png.data()), std::streamsize(png.size()));
    if (!out) return false;
  }
  std::error_code ec;
  std::filesystem::rename(part, file, ec);
  if (ec) std::filesystem::remove(part, ec);
  return !ec;
}

// The game's own picture (the frame the GPU emulation last sent out), as cod4_debug_screenshots reads it.
bool CaptureGame(rex::ui::RawImage& image) {
  for (int attempt = 0; attempt < 5; ++attempt) {
    rex::ui::RawImage shot;
    if (g_capture && g_capture(shot) && shot.width && shot.height && shot.stride >= size_t(shot.width) * 4 &&
        shot.data.size() >= shot.stride * (shot.height - 1) + size_t(shot.width) * 4) {
      image = std::move(shot);
      return true;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
  }
  return false;
}

void SaveJob(const Job& job) {
  std::error_code ec;
  std::filesystem::create_directories(g_folder, ec);
  const std::string stem = "ngl-side-" + std::to_string(job.frame);
  const std::filesystem::path native = g_folder / (stem + "-vk.ppm");
  if (!WritePpm(native, job.rgba.data(), size_t(job.width) * 4, job.width, job.height)) {
    REXLOG_WARN("cod4: native side: frame {}: the native picture couldn't be saved ({})", job.frame, native.string());
    return;
  }
  std::string variants;
  for (size_t k = 0; k < job.variants.size(); ++k) {
    const std::string name = stem + "-m" + std::to_string(k + 1) + ".ppm";
    if (job.variants[k].size() == job.rgba.size() &&
        WritePpm(g_folder / name, job.variants[k].data(), size_t(job.width) * 4, job.width, job.height))
      variants += " " + name;
  }
  if (!variants.empty()) REXLOG_INFO("cod4: native side: frame {}: variants:{}", job.frame, variants);
  std::string game = "not taken";
  rex::ui::RawImage image;
  if (CaptureGame(image)) {
    const std::string name = stem + "-game.png";
    if (WritePng(g_folder / name, image)) game = name;
  }
  REXLOG_INFO("cod4: native side: frame {}: {} to {}; the game's own: {}", job.frame, job.summary, native.string(),
              game);
}

void RunHelper() {
  for (;;) {
    Job job;
    {
      std::unique_lock lock(g_jobs_mutex);
      g_jobs_cv.wait(lock, [] { return g_stop || !g_jobs.empty(); });
      if (g_jobs.empty()) return;  // stopping, nothing left
      job = std::move(g_jobs.front());
      g_jobs.pop_front();
    }
    SaveJob(job);
  }
}

[[maybe_unused]] void HandOver(Job job) {
  {
    std::lock_guard lock(g_jobs_mutex);
    if (!g_helper.joinable() || g_jobs.size() >= 2) {
      REXLOG_WARN("cod4: native side: frame {}: no helper to save it (started with the check off?)", job.frame);
      return;
    }
    g_jobs.push_back(std::move(job));
  }
  g_jobs_cv.notify_one();
}

#if defined(COD4_NGL_VK)
// ---------------------------------------------------------------------------------------------------------------
// Xenos textures to BGRA8: the shared decoder (x360_native/gpu/xenos_texture.h) holds the formats, the tiling, the
// packed-mip rule and the size the console gives each level. It reads the GPU's memory through the host's whole mapping
// of physical memory, as GpuPointer does.

iw::x360::gpu::PhysicalSpan PhysicalSpanOf(const uint8_t* base) { return {GpuPointer(base, 0), kPhysicalBytes}; }

// A texture's top level from its fetch constant, BGRA8 rows. False (and why) when it can't be read.
bool DecodeFetch(const uint8_t* base, const std::array<uint32_t, 6>& fetch, std::vector<uint8_t>& bgra,
                 uint32_t& width, uint32_t& height, std::string& why) {
  return iw::x360::gpu::XenosTexture::DecodeTopLevel(PhysicalSpanOf(base), fetch, bgra, width, height, why);
}

// The game's own smaller levels of a texture (1 to its last), BGRA8 rows each; empty when it has none the decoder
// reads. With the top level alone, far alpha-tested surfaces (the pines) came out fuller than the game's.
void DecodeLevelsFetch(const uint8_t* base, const std::array<uint32_t, 6>& fetch,
                       std::vector<std::vector<uint8_t>>& levels) {
  iw::x360::gpu::XenosTexture::DecodeMipLevels(PhysicalSpanOf(base), fetch, levels);
}

// ---------------------------------------------------------------------------------------------------------------
// ngl_vk

int g_state = 0;  // 0 not started, 1 ready, -1 failed (no more tries)

// [cod4-r13] 2026-11-24: the largest 16:9 size inside width x height (whole pixels; within 1% of 16:9 kept as it is)
void FitSixteenByNine(uint32_t* width, uint32_t* height) {
  if (*width == 0 || *height == 0) return;
  const uint64_t w = *width, h = *height;
  if (w * 9 > h * 16) {  // wider than 16:9: the height decides
    const uint32_t fitted = static_cast<uint32_t>(h * 16 / 9);
    if (w * 100 > uint64_t{fitted} * 101) *width = fitted;
  } else if (w * 9 < h * 16) {  // taller: the width decides
    const uint32_t fitted = static_cast<uint32_t>(w * 9 / 16);
    if (h * 100 > uint64_t{fitted} * 101) *height = fitted;
  }
}

// [cod4-r13] the picture's size: cod4_native_resolution when it names one, else (with cod4_native_vulkan) the window's
// drawable size, else 1280x720; fitted to 16:9 and kept within 640x360 to 7680x4320. from says which.
void PictureSize(uint32_t* width, uint32_t* height, const char** from) {
  uint32_t w = 0, h = 0;
  *from = "cod4_native_resolution";
  const std::string asked = REXCVAR_GET(cod4_native_resolution);
  if (asked == "720p") {
    w = 1280, h = 720;
  } else if (asked == "1080p") {
    w = 1920, h = 1080;
  } else if (asked == "1440p") {
    w = 2560, h = 1440;
  } else if (asked == "2160p" || asked == "4k" || asked == "4K") {
    w = 3840, h = 2160;
  } else if (!asked.empty()) {
    unsigned a = 0, b = 0;
    if (std::sscanf(asked.c_str(), "%ux%u", &a, &b) == 2 || std::sscanf(asked.c_str(), "%uX%u", &a, &b) == 2) {
      w = a;
      h = b;
    }
  }
  if (!w || !h) {
    *from = "the window";
    if (!NativeVulkanOn() || !WindowPixelSize(&w, &h)) {
      w = kPictureWidth;
      h = kPictureHeight;
      *from = NativeVulkanOn() ? "no window size yet" : "the check's fixed size";
    }
  }
  FitSixteenByNine(&w, &h);
  w = std::clamp(w, 640u, 7680u);
  h = std::clamp(h, 360u, 4320u);
  *width = w;
  *height = h;
}
uint32_t g_2d_failures = 0;  // [cod4-r8b] frames whose 2D failed to draw (logged up to 8)

struct CachedTexture {
  std::array<uint32_t, 6> fetch{};
  uint32_t id = 0;  // ngl_vk's, 0 when it couldn't be decoded
};
std::unordered_map<uint32_t, CachedTexture> g_textures;  // by the Direct3D texture's address

// [cod4-r14] 2026-11-24: whether two fetch constants name the same texels: the address, format, endian, size, tiling
// and pitch, signs, swizzle, levels and mip address, but not the sampler state (clamping, filters, LOD bias,
// anisotropy) that the same texture is bound with by different materials. Run cod4r14 found ngl_vk's 2048 textures
// all used with 171 kept here: each texture bound with two sampler states was made again at every change, one
// ngl_vk texture more each time (ngl_vk gives none back until ngl_vk_forget), until ngl_vk refused every new one and
// those surfaces were drawn without their texture (the flat purple left after round 13).
bool SameTexture(const std::array<uint32_t, 6>& a, const std::array<uint32_t, 6>& b) {
  constexpr uint32_t kWord0 = 0xFFC003FFu;  // tiled, pitch, signs, type (not the clamps 10-18 or rf mode 19-21)
  constexpr uint32_t kWord3 = 0x00001FFEu;  // the swizzle (not the filters)
  constexpr uint32_t kWord4 = 0x000003FCu;  // the first and last level (not the LOD bias or anisotropy)
  constexpr uint32_t kWord5 = 0x1FFFFE00u;  // the mip address (physical), packed mips, dimension (not the border or aniso bias)
  // [cod4-r16] 2026-11-25: the base address (word 1's top 20 bits) and the mip address (word 5's) are compared as the
  // texels are read, through physical memory (& 0x1FFFFFFF), not by their top three bits: run cod4r16 found one
  // texture (A4DB6838, SP) bound by turns at 04E1B000 and A4E1B000, the same memory through the 0xA0000000 mirror,
  // made again at every turn (about 30 a second), each one more ngl_vk texture until the forget at three quarters.
  // Word 3's other difference (bit 24, the mip filter) is sampler state and was already left out.
  constexpr uint32_t kWord1 = 0x1FFFFFFFu;  // format, endian, request size, stacked, clamp policy, base address
  return (a[0] & kWord0) == (b[0] & kWord0) && (a[1] & kWord1) == (b[1] & kWord1) && a[2] == b[2] &&
         (a[3] & kWord3) == (b[3] & kWord3) &&
         (a[4] & kWord4) == (b[4] & kWord4) && (a[5] & kWord5) == (b[5] & kWord5);
}
std::map<std::string, int> g_failed;                     // why textures weren't decoded, and how many
constexpr size_t kMaxTextures = 1500;                    // ngl_vk has room for 2048
std::unordered_map<uint64_t, uint32_t> g_meshes;         // the meshes made so far, by MeshDraw::key
// by the primary's and the secondary's textures and the light's mode (LightmapFor)
std::map<std::tuple<uint32_t, uint32_t, int>, uint32_t> g_lightmaps;
bool g_forget = false;  // ngl_vk ran out of room: forget everything before the next frame
bool g_logged_lightmap = false;
// the world corners' colors in the meshes made so far (the lm_r0c0 shaders multiply the color map by them; ngl_vk's
// lightmap shading does not: how much that matters)
double g_corner_colors[4] = {};
uint64_t g_corner_count = 0, g_corners_not_white = 0;

// [waw-decomp-cod4] 2026-11-11 round 6: with every frame drawn (cod4_native_vulkan), Call of Duty 2's answer to
// forgetting too often (its 4z62, run nat5: forgets 15 -> 3 in 100 s, the 3D 35.9 -> 25.3 ms on average): everything is
// forgotten at three quarters of ngl_vk's room for mesh corners (DrawFrame), and past half of it a draw whose geometry
// has no mesh yet gets none: its corners are written out in order as this frame's corners (ngl_vk_frame_corners) and
// drawn with one shared mesh whose indices are 0, 1, 2, ... (InOrderMesh). Set by DrawFrame each frame; off for the
// check alone (cod4_debug_native_side: forgotten at half, as before).
bool g_mesh_room_tight = false;
uint32_t g_in_order = 0;  // the shared mesh, 0 until made
constexpr uint32_t kInOrder = 65535;

// [waw-decomp-cod4] 2026-11-11 round 6: what the native picture cost, every 600 frames drawn (cod4_native_vulkan)
struct NativeCost {
  uint64_t frames = 0, forgets = 0, made = 0, frame_corner_draws = 0, draws = 0;
  double setup_ms = 0.0, draw_ms = 0.0;
};
NativeCost g_native_cost;

double MillisecondsSince(std::chrono::steady_clock::time_point start) {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

// [cod4-r9] 2026-11-24: the sky's cube as six 2D textures (SkyFacesFor) and the box's six faces (SkyBoxFace)
struct SkyFaces {
  uint32_t texture = 0;
  std::array<uint32_t, 6> fetch{};
  uint32_t faces[6] = {};
  bool tried = false;
};
std::map<uint32_t, SkyFaces> g_skies;  // [cod4-r14] by the cube's address: two skies drawn by turns kept both
uint32_t g_sky_box[6] = {};
// how far from the eye the box's faces are: the 360's projection has no far plane (its z register is the near plane's
// 4 alone, run cod4r8b: "depth far away 0.0000"), so the box only has to be past the world's farthest corner
constexpr float kSkyBoxReach = 262144.0f;

// [acct2-bro] 2026-11-28 iw3fix1128 (A3): the world the game has loaded, as FrameEnd sees it at every frame's end:
// TheWorld() (kWorldPointer; GfxWorld's first field is its name, "maps/..."). A world seen with another name, at
// another address, or again after a frame that saw none is a new world: everything ngl_vk holds is forgotten before
// the next drawn frame (DrawFrame), because every cache here is keyed by guest addresses, which the next level's
// assets reuse (the lightmaps by their Direct3D textures alone, with no fetch constant). World at War's and Call of
// Duty 2's native sides have the same (their iw3fix1128 rounds).
struct WorldSeen {
  bool known = false, absent = false, changed = false;
  uint32_t address = 0;
  std::string name, was;
  uint64_t changes = 0;
};
WorldSeen g_world;

void NoteWorld(const uint8_t* base) {
  const uint32_t world = TheWorld(base);
  const std::string name = IsGuestData(world) ? Text(base, LoadU32(base, world)) : std::string();
  if (name.empty() || name == "-" || name == "?") {  // none now (or its name not readable yet)
    if (g_world.known) g_world.absent = true;
    return;
  }
  if (g_world.known && !g_world.absent && world == g_world.address && name == g_world.name) return;
  g_world.was = !g_world.known ? std::string("none")
                               : "\"" + g_world.name + (g_world.absent ? "\", then none" : "\"");
  g_world.known = true;
  g_world.absent = false;
  g_world.changed = true;
  g_world.address = world;
  g_world.name = name;
  ++g_world.changes;
}

void ForgetAll() {
  ngl_vk_forget();
  g_skies.clear();
  for (uint32_t& face : g_sky_box) face = 0;
  g_textures.clear();
  g_meshes.clear();
  g_lightmaps.clear();
  g_forget = false;
  g_in_order = 0;  // [waw-decomp-cod4] round 6: forgotten with the rest
}

// [waw-decomp-cod4] 2026-11-11 round 6: the shared mesh for corners written out in order (Call of Duty 2's InOrderMesh)
uint32_t InOrderMesh() {
  if (g_in_order != 0) return g_in_order;
  std::vector<uint16_t> indices(kInOrder);
  for (uint32_t i = 0; i < kInOrder; ++i) indices[i] = static_cast<uint16_t>(i);
  const float corner[NGL_VK_CORNER_FLOATS] = {};
  g_in_order = ngl_vk_mesh(corner, 1, indices.data(), kInOrder);
  if (g_in_order == 0) g_forget = true;
  return g_in_order;
}

// [cod4-r14] 2026-11-24: the material whose texture TextureFor is making (logged with a flat or refused texture)
uint32_t g_texture_material = 0;
const uint8_t* g_texture_base = nullptr;

// A draw's texture as an ngl_vk texture, with the game's own smaller levels when they can be read; 0 for none.
uint64_t g_textures_remade = 0, g_textures_new = 0;  // [cod4-r16] since the last forget
uint32_t TextureFor(const uint8_t* base, const TextureRef& ref) {
  if (ref.texture == 0) return 0;
  auto found = g_textures.find(ref.texture);
  if (found != g_textures.end() && SameTexture(found->second.fetch, ref.fetch)) return found->second.id;  // [cod4-r14]
  // [cod4-r16] 2026-11-24: cod4r15 still forgets every ~700 frames with ngl_vk's textures at three quarters (1538 of
  // 2048): a texture made again under the same address (its fetch constant differs past SameTexture) leaks the old
  // one in ngl_vk (no per-texture free). Each one is counted, and the first 24 logged with both fetch constants.
  if (found != g_textures.end()) {
    ++g_textures_remade;
    static int remade_logged = 0;
    if (remade_logged < 24) {
      ++remade_logged;
      const auto& was = found->second.fetch;
      REXLOG_INFO("cod4: native side: r16 texture {:08X} made again: was {:08X} {:08X} {:08X} {:08X} {:08X} {:08X}, now "
                  "{:08X} {:08X} {:08X} {:08X} {:08X} {:08X} (differs {:08X} {:08X} {:08X} {:08X} {:08X} {:08X})",
                  ref.texture, was[0], was[1], was[2], was[3], was[4], was[5], ref.fetch[0], ref.fetch[1],
                  ref.fetch[2], ref.fetch[3], ref.fetch[4], ref.fetch[5], was[0] ^ ref.fetch[0],
                  was[1] ^ ref.fetch[1], was[2] ^ ref.fetch[2], was[3] ^ ref.fetch[3], was[4] ^ ref.fetch[4],
                  was[5] ^ ref.fetch[5]);
    }
  } else {
    ++g_textures_new;
  }
  if (g_textures.size() >= kMaxTextures) g_forget = true;  // forgotten before the next frame
  CachedTexture& cached = g_textures[ref.texture];
  cached.fetch = ref.fetch;
  cached.id = 0;
  std::vector<uint8_t> bgra;
  uint32_t width = 0, height = 0;
  std::string why;
  if (DecodeFetch(base, ref.fetch, bgra, width, height, why)) {
    // [cod4-r14] 2026-11-24: the flat purple left after round 13 is one color over a whole surface although the color
    // map is the one the material names (cod4r13b's check): a texture of 16 x 16 or more that decodes to one color
    // (every channel within 8) is logged, with its fetch constant and the material, up to 24 of them
    static int flat_logged = 0;
    if (flat_logged < 24 && width * height >= 256 && bgra.size() >= size_t{width} * height * 4) {
      uint8_t low[4] = {255, 255, 255, 255}, high[4] = {0, 0, 0, 0};
      uint64_t sum[4] = {};
      for (size_t i = 0; i + 3 < bgra.size(); i += 4)
        for (int k = 0; k < 4; ++k) {
          low[k] = std::min(low[k], bgra[i + k]);
          high[k] = std::max(high[k], bgra[i + k]);
          sum[k] += bgra[i + k];
        }
      if (high[0] - low[0] <= 8 && high[1] - low[1] <= 8 && high[2] - low[2] <= 8) {
        ++flat_logged;
        const uint64_t n = bgra.size() / 4;
        REXLOG_INFO("cod4: native side: r14 flat texture {:08X} {}x{} format {} endian {} {} packed {} swizzle {:03X}: "
                    "one color, red {} green {} blue {} alpha {}; fetch {:08X} {:08X} {:08X} {:08X} {:08X} {:08X}; "
                    "material \"{}\"", ref.texture, width, height, ref.fetch[1] & 0x3Fu, (ref.fetch[1] >> 6) & 3u,
                    (ref.fetch[0] >> 31) ? "tiled" : "linear", (ref.fetch[5] >> 11) & 1u, (ref.fetch[3] >> 1) & 0xFFFu,
                    sum[2] / n, sum[1] / n, sum[0] / n, sum[3] / n, ref.fetch[0], ref.fetch[1], ref.fetch[2],
                    ref.fetch[3], ref.fetch[4], ref.fetch[5],
                    g_texture_material && g_texture_base ? NameOf(g_texture_base, g_texture_material) : std::string());
      }
    }
    std::vector<std::vector<uint8_t>> levels;
    DecodeLevelsFetch(base, ref.fetch, levels);
    std::vector<const void*> pictures{bgra.data()};
    for (const auto& level : levels) pictures.push_back(level.data());
    cached.id = ngl_vk_texture_levels(pictures.data(), static_cast<uint32_t>(pictures.size()), width, height);
    if (cached.id == 0) {
      why = "ngl_vk has no room";
      // [cod4-r14] each refusal, up to 16: ngl_vk's counts then, and the texture's size and levels
      static int refused_logged = 0;
      if (refused_logged++ < 16) {
        uint32_t textures = 0, texture_room = 0, corners = 0, corner_room = 0;
        ngl_vk_room(&textures, &texture_room, &corners, &corner_room);
        REXLOG_INFO("cod4: native side: r14 texture {:08X} {}x{} ({} levels) refused by ngl_vk: {} of {} textures, {} "
                    "of {} corners; {} kept here", ref.texture, width, height, pictures.size(), textures,
                    texture_room, corners, corner_room, g_textures.size());
      }
    }
  }
  if (cached.id == 0 && g_failed[why]++ == 0)
    REXLOG_INFO("cod4: native side: texture {:08X} not drawn ({}); its color alone is (further ones not logged)",
                ref.texture, why);
  return cached.id;
}

// [cod4-r9] 2026-11-24: the sky. The game draws its sky surfaces with the sky material's own color map, a cube,
// read by each pixel's direction from the eye (the PC copy's wc_sky shaders: the vertex shader hands the world
// matrix's position on as the cube's direction, and the world matrix of the world's surfaces moves them by the eye's
// place, so that is the direction from the eye in world axes; the pixel shader is the cube's color alone, no fog;
// World at War's mod tools' sky.tech: color_only, skyMapSampler = the material's color map). ngl_vk reads cubes only
// for reflections, so the cube's six faces are made into 2D textures and drawn on a box around the eye, far past the
// world: where nothing nearer is drawn, the box shows the cube as the game's sky shows it.

// The sky material's own cube (fetch dword 5 bits 9-10: 3 a cube): the draw's color map when it is one, else the
// first cube among the textures its pass binds from the material (the state's samplers); none when the material binds
// none. Not the device's other samplers: round 9's first run (cod4r9-sp) took sampler 1's cube there, a 64 x 64
// reflection probe (B216B614, B216B6F8: the images 0x4C apart that round 5 saw in samplers 1 and 2). What each
// place holds is logged once (the sky's first draw).
TextureRef FindSkyCube(const uint8_t* base, uint32_t state, uint32_t device, const TextureRef& color) {
  auto is_cube = [](const TextureRef& ref) { return ref.texture != 0 && ((ref.fetch[5] >> 9) & 3u) == 3u; };
  static bool logged = false;
  if (!logged) {
    logged = true;
    std::string text;
    char entry[96];
    std::snprintf(entry, sizeof entry, "color map %08X dimension %u", color.texture, (color.fetch[5] >> 9) & 3u);
    text += entry;
    for (uint32_t sampler = 0; sampler < 16; ++sampler) {
      const TextureRef own = BoundTexture(base, state, sampler);
      if (own.texture != 0) {
        std::snprintf(entry, sizeof entry, "; material sampler %u: %08X %ux%u dimension %u", sampler, own.texture,
                      (own.fetch[2] & 0x1FFFu) + 1, ((own.fetch[2] >> 13) & 0x1FFFu) + 1, (own.fetch[5] >> 9) & 3u);
        text += entry;
      }
      const TextureRef bound = DeviceTexture(base, device, sampler);
      if (bound.texture != 0) {
        std::snprintf(entry, sizeof entry, "; device sampler %u: %08X %ux%u dimension %u", sampler, bound.texture,
                      (bound.fetch[2] & 0x1FFFu) + 1, ((bound.fetch[2] >> 13) & 0x1FFFu) + 1,
                      (bound.fetch[5] >> 9) & 3u);
        text += entry;
      }
    }
    REXLOG_INFO("cod4: native side: the sky's draw: {}", text);
  }
  if (is_cube(color)) return color;
  for (uint32_t sampler = 0; sampler < 26; ++sampler) {
    const TextureRef own = BoundTexture(base, state, sampler);
    if (is_cube(own)) return own;
  }
  return TextureRef{};
}

// The cube's six faces as 2D textures, top level only, in Direct3D's order (+x, -x, +y, -y, +z, -z): on the Xenos a
// cube is six 2D faces one after another, each laid out (and tiled) as a 2D texture of its size, its pitch and rows
// rounded up to 32 blocks when tiled, and each face starting on a 4 KB boundary (Xenia's texture layout: array
// slices and cube faces aligned to xenos::kTextureSubresourceAlignmentBytes). Null when it can't be read.
const SkyFaces* SkyFacesFor(const uint8_t* base, const TextureRef& ref) {
  if (ref.texture == 0) return nullptr;
  // [cod4-r14] 2026-11-24: one entry a cube (round 9 kept one, and made six faces again at each change: cod4r13 drew
  // two skies a frame from frame 2400 on)
  if (auto found = g_skies.find(ref.texture); found != g_skies.end() && SameTexture(found->second.fetch, ref.fetch))
    return found->second.faces[0] != 0 ? &found->second : nullptr;
  if (g_skies.size() >= 8) g_forget = true;  // forgotten before the next frame
  SkyFaces& g_sky = g_skies[ref.texture];
  g_sky = SkyFaces{};
  g_sky.tried = true;
  g_sky.texture = ref.texture;
  g_sky.fetch = ref.fetch;
  const uint32_t format = ref.fetch[1] & 0x3Fu, physical = ref.fetch[1] & 0x1FFFF000u;
  const uint32_t width = (ref.fetch[2] & 0x1FFFu) + 1, height = ((ref.fetch[2] >> 13) & 0x1FFFu) + 1;
  const bool tiled = (ref.fetch[0] >> 31) != 0;
  std::string why;
  const uint32_t face_bytes = iw::x360::gpu::XenosTexture::CubeFaceBytes(ref.fetch);
  double sum[6][3] = {};
  if (face_bytes == 0) {
    why = "format " + std::to_string(format);
  } else if (width != height || width <= 16 || physical == 0) {
    why = "not a square face past 16 texels, or no address";  // a small cube's faces share packed tiles
  } else {
    for (uint32_t face = 0; face < 6; ++face) {
      std::array<uint32_t, 6> fetch = ref.fetch;
      fetch[1] = (fetch[1] & ~0x1FFFF000u) | ((physical + face * face_bytes) & 0x1FFFF000u);
      fetch[5] &= ~(1u << 11);  // the top level alone: not read as a packed tile
      std::vector<uint8_t> bgra;
      uint32_t w = 0, h = 0;
      if (!DecodeFetch(base, fetch, bgra, w, h, why)) break;
      for (size_t i = 0; i < bgra.size(); i += 4)
        for (int k = 0; k < 3; ++k) sum[face][k] += bgra[i + k];
      for (int k = 0; k < 3; ++k) sum[face][k] /= std::max<double>(1.0, double(w) * h);
      if (REXCVAR_GET(cod4_debug_native_side) && !g_folder.empty()) {
        char name[64];
        std::snprintf(name, sizeof name, "ngl-side-sky-%08X-%u.ppm", ref.texture, face);
        WritePpm(g_folder / name, bgra.data(), size_t(w) * 4, w, h);
      }
      g_sky.faces[face] = ngl_vk_texture(bgra.data(), w, h);
      if (g_sky.faces[face] == 0) {
        why = "ngl_vk has no room";
        g_forget = true;
        break;
      }
    }
  }
  const bool made = g_sky.faces[5] != 0;
  if (!made) g_sky.faces[0] = 0;
  REXLOG_INFO("cod4: native side: the sky's cube {:08X} (fetch {:08X} {:08X} {:08X} {:08X} {:08X} {:08X}): {}x{}, "
              "format {}, {}, faces {} bytes apart; {}; the faces' averages (blue green red) {:.0f} {:.0f} {:.0f} / "
              "{:.0f} {:.0f} {:.0f} / {:.0f} {:.0f} {:.0f} / {:.0f} {:.0f} {:.0f} / {:.0f} {:.0f} {:.0f} / {:.0f} "
              "{:.0f} {:.0f}", ref.texture, ref.fetch[0], ref.fetch[1], ref.fetch[2], ref.fetch[3], ref.fetch[4],
              ref.fetch[5], width, height, format, tiled ? "tiled" : "linear", face_bytes,
              made ? "made" : "not made (" + why + ")", sum[0][0], sum[0][1], sum[0][2], sum[1][0], sum[1][1],
              sum[1][2], sum[2][0], sum[2][1], sum[2][2], sum[3][0], sum[3][1], sum[3][2], sum[4][0], sum[4][1],
              sum[4][2], sum[5][0], sum[5][1], sum[5][2]);
  return made ? &g_sky : nullptr;
}

// One face of the box around the eye, in the eye-relative world axes the view-projection takes (kSkyBoxReach out),
// each corner's texture coordinate as Direct3D reads a cube in that corner's direction (the face's major axis ma and
// its sc, tc: u = (sc / |ma| + 1) / 2, v = (tc / |ma| + 1) / 2), white corners. 0 when there is no room.
uint32_t SkyBoxFace(uint32_t face) {
  if (g_sky_box[face] != 0) return g_sky_box[face];
  float corners[4 * NGL_VK_CORNER_FLOATS] = {};
  const uint16_t indices[6] = {0, 1, 3, 0, 3, 2};
  const uint32_t axis = face / 2, one = (axis + 1) % 3, two = (axis + 2) % 3;
  const float sign = (face & 1u) ? -1.0f : 1.0f;
  for (uint32_t c = 0; c < 4; ++c) {
    float d[3];
    d[axis] = sign;
    d[one] = (c & 1u) ? 1.0f : -1.0f;
    d[two] = (c & 2u) ? 1.0f : -1.0f;
    float sc = 0.0f, tc = 0.0f;
    switch (face) {
      case 0: sc = -d[2], tc = -d[1]; break;  // +x
      case 1: sc = d[2], tc = -d[1]; break;   // -x
      case 2: sc = d[0], tc = d[2]; break;    // +y
      case 3: sc = d[0], tc = -d[2]; break;   // -y
      case 4: sc = d[0], tc = -d[1]; break;   // +z
      default: sc = -d[0], tc = -d[1]; break; // -z
    }
    float* corner = &corners[c * NGL_VK_CORNER_FLOATS];
    for (int k = 0; k < 3; ++k) corner[k] = d[k] * kSkyBoxReach;
    corner[3] = (sc + 1.0f) * 0.5f;
    corner[4] = (tc + 1.0f) * 0.5f;
    const uint32_t white = 0xFFFFFFFFu;
    std::memcpy(&corner[7], &white, 4);
  }
  g_sky_box[face] = ngl_vk_mesh(corners, 4, indices, 6);
  if (g_sky_box[face] == 0) g_forget = true;
  return g_sky_box[face];
}

// The world's lightmap as ngl_vk takes it (its lightmap_scale shading), from the texture the device has bound beside
// the material's (KeepWorldDraw: sampler 3 in Killhouse, k_8_8_8_8, 512 x 1024 or 512 x 2048). [waw-decomp-cod4]
// 08:20: read as the lm_r0c0 pixel shaders read it (shader_CF291A36D8A094EF.ucode.frag, run cod4side9's dump; its
// literals c255 = 0.5, 1, 2, -1 by how they're used): two lightmaps stacked, the top half P fetched at (u, v / 2)
// and the bottom half S at (u, v / 2 + 1/2) from the corners' lightmap coordinates, and the light is
//     P.rgb + S.rgb x rsq_sat(1 + a^2 + b^2),  a = 2 P.a - 1, b = 2 S.a - 1
// (instructions 4-11: the two alphas are a direction's x and y with z 1, and rsq gives the flat surface's facing to
// it; no factor of its own), then the color map x the corners' color x that light, fogged (12-13). Made here as one
// texture of the half's size holding the light halved (up to 2 does not fit a byte); lightmap_scale 2 restores it
// (kLightScale). Run cod4side10 (08:16) drew that and its light did not fall where the game's does (cod4_lightcheck.py:
// correlation -0.1 with the game's picture over the unlit one); cod4side11's layouts (halves swapped, u and v swapped,
// v turned over, not tiled) did no better, and the lm vertex shaders hand the corners' +0x14..+0x20 on unchanged
// (866741BC87D80B5A: vfetch Offset=5 FMT_32_32_32_32_FLOAT, o0 = it), so the coordinates are the game's. 08:55: the
// variants (cod4_debug_native_side_variants) now test the page and the output's gamma, mode: 0 the shaders' reading;
// 1 the same from the page the draw's lightmap index is most often read with this frame (SetMeshes: a wrong page
// would show); 2 the light gamma-encoded (light^(1/2.2): the picture as a gamma render target would hold it, the
// color maps' fetch signs being 0); 4 P alone; 5 S alone. Alpha 0: no sun share (the shaders have none). 0 when the
// texture can't be read. The first lightmaps read are also saved as decoded (ngl-side-lightmap-<texture>.ppm, blue
// green red) for the tiling check on the PC.
uint32_t LightmapFor(const uint8_t* base, const TextureRef& ref, int mode) {
  if (ref.texture == 0) return 0;
  if (mode == 1) mode = 0;  // the same reading; only the page differs (SetMeshes)
  const auto key = std::make_tuple(ref.texture, ref.fetch[1], mode);
  if (auto found = g_lightmaps.find(key); found != g_lightmaps.end()) return found->second;
  uint32_t& id = g_lightmaps[key];
  id = 0;
  std::vector<uint8_t> texels;
  uint32_t width = 0, height = 0;
  std::string why;
  if (!DecodeFetch(base, ref.fetch, texels, width, height, why)) {
    if (!g_logged_lightmap) {
      g_logged_lightmap = true;
      REXLOG_INFO("cod4: native side: a world lightmap not made ({})", why);
    }
    return 0;
  }
  static std::vector<uint32_t> saved;
  // [waw-decomp-cod4] 2026-11-11 round 6: only when the check saves pictures (its folder is set then)
  if (mode == 0 && REXCVAR_GET(cod4_debug_native_side) && saved.size() < 3 &&
      std::find(saved.begin(), saved.end(), ref.texture) == saved.end()) {
    saved.push_back(ref.texture);
    char name[64];
    std::snprintf(name, sizeof(name), "ngl-side-lightmap-%08X.ppm", ref.texture);
    WritePpm(g_folder / name, texels.data(), size_t(width) * 4, width, height);
  }
  const uint32_t rows = height / 2;  // the size of each half, and of the light made
  std::vector<uint8_t> out(static_cast<size_t>(width) * rows * 4);
  double sum[4] = {};
  for (uint32_t y = 0; y < rows; ++y) {
    for (uint32_t x = 0; x < width; ++x) {
      const uint8_t* p = &texels[(static_cast<size_t>(y) * width + x) * 4];          // the top half
      const uint8_t* s = &texels[(static_cast<size_t>(y + rows) * width + x) * 4];   // the bottom half
      const float a = p[3] / 127.5f - 1.0f, b = s[3] / 127.5f - 1.0f;
      const float facing = std::min(1.0f, 1.0f / std::sqrt(1.0f + a * a + b * b));
      uint8_t* o = &out[(static_cast<size_t>(y) * width + x) * 4];
      for (int k = 0; k < 3; ++k) {
        float light = mode == 4 ? p[k] : mode == 5 ? s[k] : p[k] + s[k] * facing;  // 0 to 510
        if (mode == 2) light = 255.0f * std::pow(light / 255.0f, 1.0f / 2.2f);
        o[k] = static_cast<uint8_t>(std::min(255.0f, light * 0.5f + 0.5f));
        sum[k] += light;
      }
      sum[3] += facing;
      o[3] = 0;  // no sun share
    }
  }
  id = ngl_vk_texture(out.data(), width, rows);
  if (id == 0) g_forget = true;
  static uint32_t logged_modes = 0;
  if (!(logged_modes & (1u << mode))) {
    logged_modes |= 1u << mode;
    const double texels_read = static_cast<double>(width) * rows;
    REXLOG_INFO("cod4: native side: lightmap mode {}: texture {:08X} {}x{} format {} (fetch {:08X} {:08X} {:08X}), "
                "halves of {} rows; the light's averages (0-510) blue {:.1f} green {:.1f} red {:.1f}, facing "
                "{:.3f}", mode, ref.texture, width, height, ref.fetch[1] & 0x3Fu, ref.fetch[0], ref.fetch[1],
                ref.fetch[2], rows, sum[0] / texels_read, sum[1] / texels_read, sum[2] / texels_read,
                sum[3] / texels_read);
  }
  return id;
}

// A draw's geometry as an ngl_vk mesh, made once: the world's 44-byte corners (position, color +0x10, texture
// coordinate +0x14, lightmap coordinate +0x1C), no corner normals yet (ngl_vk then takes the face's).
// [waw-decomp-cod4] 2026-11-11 round 6: past half of the room (g_mesh_room_tight) a geometry without a mesh is drawn
// from this frame's corners instead: frame_corners and index_count are then set for its draw (else left 0).
uint32_t MeshFor(const uint8_t* base, const MeshDraw& m, uint32_t& built, uint32_t& frame_corners,
                 uint32_t& index_count) {
  frame_corners = index_count = 0;
  // [cod4-r7] 2026-11-24: a skinned model's corners, copied at its draw: this frame's corners, never kept
  if (m.dynamic) {
    const uint32_t count = static_cast<uint32_t>(m.own_corners.size() / NGL_VK_CORNER_FLOATS);
    if (count == 0 || count > kInOrder || InOrderMesh() == 0) return 0;
    const uint32_t first = ngl_vk_frame_corners(m.own_corners.data(), count);
    if (first == 0) return 0;
    frame_corners = first;
    index_count = count;
    ++g_native_cost.frame_corner_draws;
    return g_in_order;
  }
  if (auto found = g_meshes.find(m.key); found != g_meshes.end()) return found->second;
  std::unordered_map<uint32_t, uint16_t> local;
  std::vector<float> corners;
  std::vector<uint16_t> indices;
  indices.reserve(m.used.size());
  for (const uint32_t vertex_index : m.used) {
    auto [it, inserted] = local.emplace(vertex_index, static_cast<uint16_t>(corners.size() / NGL_VK_CORNER_FLOATS));
    if (inserted) {
      if (corners.size() / NGL_VK_CORNER_FLOATS >= 65535) {
        g_meshes[m.key] = 0;  // too many corners: remembered as not drawable
        return 0;
      }
      const uint32_t v = m.vertices + vertex_index * m.stride;
      const uint32_t color = GpuU32(base, v + 0x10u);  // 0xAARRGGBB
      for (int k = 0; k < 4; ++k) g_corner_colors[k] += (color >> (8 * k)) & 0xFFu;  // blue, green, red, alpha
      g_corner_count += 1;
      g_corners_not_white += (color & 0xFFFFFFu) != 0xFFFFFFu;
      float color_bits;
      std::memcpy(&color_bits, &color, 4);  // as ngl_vk takes it: bytes blue, green, red, alpha
      float tu, tv;  // [cod4-r13] the models' packed in one word
      TexCoordAt(base, v, m.model, &tu, &tv);
      const float corner[NGL_VK_CORNER_FLOATS] = {
          GpuF32(base, v), GpuF32(base, v + 4u), GpuF32(base, v + 8u),   // position
          tu, tv,                                                        // texture coordinate
          m.model ? 0.0f : GpuF32(base, v + 0x1Cu),                      // lightmap coordinate (none on a
          m.model ? 0.0f : GpuF32(base, v + 0x20u),                      // static model's 32-byte corner)
          color_bits, 0.0f, 0.0f, 0.0f};
      corners.insert(corners.end(), corner, corner + NGL_VK_CORNER_FLOATS);
    }
    indices.push_back(it->second);
  }
  // [waw-decomp-cod4] 2026-11-11 round 6: the room past half: this frame's corners, written out in order
  if (g_mesh_room_tight && indices.size() <= kInOrder && InOrderMesh() != 0) {
    std::vector<float> written(indices.size() * NGL_VK_CORNER_FLOATS);
    for (size_t i = 0; i < indices.size(); ++i)
      std::memcpy(&written[i * NGL_VK_CORNER_FLOATS], &corners[size_t{indices[i]} * NGL_VK_CORNER_FLOATS],
                  NGL_VK_CORNER_FLOATS * sizeof(float));
    const uint32_t first = ngl_vk_frame_corners(written.data(), static_cast<uint32_t>(indices.size()));
    if (first != 0) {
      frame_corners = first;
      index_count = static_cast<uint32_t>(indices.size());
      ++g_native_cost.frame_corner_draws;
      return g_in_order;
    }
  }
  uint32_t& id = g_meshes[m.key];
  id = ngl_vk_mesh(corners.data(), static_cast<uint32_t>(corners.size() / NGL_VK_CORNER_FLOATS), indices.data(),
                   static_cast<uint32_t>(indices.size()));
  if (id == 0) g_forget = true;
  ++built;
  ++g_native_cost.made;
  return id;
}

// How a material's pixels use alpha, from its state word 0 (IW3's GFXS0, the same bits as Call of Duty 2's): source
// blend in bits 0-3 and destination blend in bits 4-7 (0, or ONE and ZERO: not blended), bit 11 set turns the alpha
// test off.
uint32_t AlphaOf(uint32_t state0) {
  const uint32_t source = state0 & 0xFu, destination = (state0 >> 4) & 0xFu;
  if (source != 0 && !(source == 2 && destination == 1)) return NGL_VK_ALPHA_BLEND;
  return (state0 & 0x800u) == 0 ? NGL_VK_ALPHA_TEST : NGL_VK_ALPHA_OPAQUE;
}

// [waw-decomp-cod4] 2026-11-11 09:55: the page of a lightmap index. The world's tess loop 0x8210C618 (its context
// in r3: +0x08 the reflection probes' array, +0x0C and +0x10 two arrays indexed by the lightmap index, +0x28 which
// of them the pass wants) binds, when a surface's byte +0x2C changes (its lightmap index; 0x1F none), the entry at
// (+0x0C) + 4 x index with 0x820D4D28(state, 2) and the one at (+0x10) + 4 x index with 0x820D4D28(state, 3);
// r_lightMap other than 1 binds the debug images 0x835A0E88 / 8C / 90 instead. So each index has one page, a word
// pointing to its Direct3D texture, which the lm shaders read at tf3. Run cod4side15 read the pages at sampler 3
// (index 0 B21D8F84, 1 B21D9020, 2 B21D90BC) but 21 draws' sampler 3 held something else (index 1's 11, index 31's
// 10), so the scan took a reflection probe for them.
// [nglvk-oop] 2026-12-22: the pages come from the array that the game itself makes for sampler 3 (LoadedWorld in
// cod4_loaded_world.h, which also tells what was wrong before). When an entry holds no texture, the frame's most
// frequent checked page of the index is taken; index 0x1F has no lightmap.
constexpr uint32_t kNoLightmapIndex = 0x1Fu;

// Writes a level's lightmap pages to the log, once for each level: the pages in the game's own array beside those that
// its draws had at sampler 3 (`checked`, by lightmap index).
void LogLightmapPages(const uint8_t* base, uint32_t address, const std::map<uint32_t, uint32_t>& checked) {
  static uint32_t logged_world = 0;
  if (address == 0 || checked.empty() || logged_world == address) return;
  logged_world = address;
  const LoadedWorld world(base, address, LoadU32);
  std::string pages;
  for (const auto& [index, texture] : checked) {
    const uint32_t page = world.LightmapPage(index);
    char entry[96];
    std::snprintf(entry, sizeof entry, "; %u: %08X, drawn with %08X", index, page != 0 ? LoadU32(base, page) : 0u,
                  texture);
    pages += entry;
  }
  REXLOG_INFO("cod4: native side: the world {:08X} has {} lightmap pages and {} surfaces in {} brush models{}", address,
              world.lightmap_count(), world.surface_count(), world.brush_model_count(), pages);
}

// [waw-decomp-cod4] 2026-11-11 09:55: what the game does to its picture after the scene, read from the decompile:
//   - The display's gamma ramp. 0x821238C8 (r_gamma or r_ignorehwgamma changed, the latter 0, the byte 0x835A1028
//     set) builds a ramp with 0x82135430: entry i = (i / 255)^(1 / r_gamma) x 65535 + 0.5 (i x 0x101 when r_gamma is
//     1), copies it to red, green and blue (0x82123110) and hands it to Direct3D's SetGammaRamp 0x82097F48 with the
//     device at 0x835A0F88, which keeps the 0x600 bytes at device + 0x3A8C. The game's own picture is taken after the
//     ramp (Call of Duty 2's ShownColors, 4z36: the same reading at its device + 0x36DC), ngl_vk's before it.
//   - The film pass (r_filmTweak*, or the vision set's film when r_filmUseTweaks is 0): 0x8213A6B0 copies the film
//     settings (enabled, brightness, contrast, desaturation, invert, dark and light tint) and 0x8213A310 makes three
//     vectors of them at its +0x6700 / +0x6710 / +0x6720 (k contrast, b brightness, d = max(desaturation, 1/4096)):
//     bias = (b + 0.5 - 0.5 k) x 3, 1/d - 1; base = dark tint x k d; delta = (light tint - dark tint) x k d (with
//     invert: k d turned negative and bias + 1). With the film off they are (0, 0, 0, 4095), (1/4096) x 3 and 0,
//     for which out = bias + (base + delta x lum) x (color x bias.w + lum) is the color again: that is the form
//     taken here, lum = dot(color, (0.299, 0.587, 0.114)) (the shader's weights not read). 10:15: they are read
//     where the back end has them: 0x82331150 walks the frame's views, *(*0x835A13C4 + 0xB602C) + n x the view's
//     size, *(*0x835A13C4 + 0xB6028) of them, and for a view whose +0x13A4 is 0 draws the film pass (0x82127158 with
//     the material at 0x835A0F38) when 0x82110B28 says the film is on and not the defaults (contrast 1, brightness
//     0, desaturation 0, no invert, tints 1). The first view's film is read at the frame's end (FilmFrom; run
//     cod4side16 found the source state's code constants 45 to 47, KisakCOD's COLOR_BIAS / TINT_BASE / TINT_DELTA,
//     holding other values, so the 360's order differs there).
#if defined(COD4_MP)
// [waw-decomp-cod4] 2026-11-11 12:00: cod4mp: the device is the one its draws go to (SideDraw's), and r_gamma's and
// r_ignorehwgamma's records are taken only when their names say so (the campaign's 0x83781D18 / 0x83781D40 are
// 0x85009B54 / 0x85009B7C there, 0x1887E3C on; these two by the same step, not read from its own code)
constexpr uint32_t kDevicePointer = 0;
constexpr uint32_t kGammaDvar = 0x85009ABCu, kIgnoreHardwareGammaDvar = 0x85009B88u;
#else
constexpr uint32_t kDevicePointer = 0x835A0F88u;  // the device 0x82123110 hands to SetGammaRamp
constexpr uint32_t kGammaDvar = 0x83781C80u, kIgnoreHardwareGammaDvar = 0x83781D4Cu;  // dvar records; value +0xC
#endif
constexpr uint32_t kDeviceGammaRamp = 0x3A8Cu;    // where SetGammaRamp 0x82097F48 keeps the ramp

// The dvar record kept at `pointer` (0 when none, or in cod4mp when its name isn't `name`).
uint32_t DvarAt(const uint8_t* base, uint32_t pointer, const char* name) {
  const uint32_t dvar = LoadU32(base, pointer);
  if (!IsGuestData(dvar)) return 0;
#if defined(COD4_MP)
  if (Text(base, LoadU32(base, dvar)) != name) return 0;
#else
  (void)name;
#endif
  return dvar;
}

// The ramp as 8-bit values for each 8-bit value of each channel, and where it came from: 2 the device's, 1 made from
// r_gamma as 0x82135430 makes it (the device's not readable), 0 none (a plain ramp: r_ignorehwgamma set or nothing
// readable), 3 the device's in its PWL form.
// [waw-decomp-cod4] 2026-11-11 12:40: the 0x600 bytes at device + 0x3A8C are the ramp's hardware form, in one of two
// layouts of 3 x 256 big-endian 16-bit words (channel c at 0x200 x c), each a 10-bit value shifted left by 6:
// SetGammaRamp 0x82097F48 stores 0x8209F5C0's form, entry i = curve[ramp[i] >> 6] << 6 for the 256 entries; the PWL
// setter 0x82098010 (called only by the device's set-up 0x820A6D98, when the display format it reads is 7 or 0x36)
// stores 0x8209F658's, 128 pairs (curve[base >> 6] << 6, (curve[end] - curve[start]) << 6) per channel, a segment's
// start and its rise. Both go through a 1024-entry curve that 0x8209F308 hands them (its argument 0 from
// SetGammaRamp; the PWL setter's not read), so even a linear ramp (r_gamma 1) is stored as that curve: red 8 / 40 /
// 104 / 152 / 216 -> 3 / 24 / 90 / 141 / 212 in Killhouse (runs cod4side16 to 22), read right as the 256-entry form.
// The PWL form failed the 256-entry reading's rising test (a rise after each start) and fell back to r_gamma's ramp:
// it is read as such now.
// [waw-decomp-cod4] 12:00: `drawn_device` the device the frame's draws went to (cod4mp's ramp is read from it).
int ShownColors(const uint8_t* base, uint32_t drawn_device, uint8_t table[3][256], float& gamma) {
  for (int channel = 0; channel < 3; ++channel)
    for (int i = 0; i < 256; ++i) table[channel][i] = static_cast<uint8_t>(i);
  gamma = 0.0f;
  const uint32_t gamma_dvar = DvarAt(base, kGammaDvar, "r_gamma");
  const uint32_t ignore_dvar = DvarAt(base, kIgnoreHardwareGammaDvar, "r_ignorehwgamma");
  if (IsGuestData(gamma_dvar)) gamma = LoadF32(base, gamma_dvar + 0xCu);
  const bool ignored = IsGuestData(ignore_dvar) && LoadU8(base, ignore_dvar + 0xCu) != 0;
  const uint32_t device = kDevicePointer != 0 ? LoadU32(base, kDevicePointer) : drawn_device;
  if (device >= 0xA0000000u && device < 0xFFF00000u) {
    const uint32_t physical = (device & 0x1FFFFFFFu) + kDeviceGammaRamp;
    if (PhysicalRoom(physical) >= 3 * 512) {
      const uint8_t* p = GpuPointer(base, physical);
      uint8_t read[3][256];
      bool plausible = true;
      for (int channel = 0; channel < 3 && plausible; ++channel) {
        uint32_t before = 0;
        for (int i = 0; i < 256; ++i) {
          const uint32_t value = static_cast<uint32_t>(p[512 * channel + 2 * i]) << 8 | p[512 * channel + 2 * i + 1];
          if (value < before) {
            plausible = false;
            break;
          }
          before = value;
          read[channel][i] = static_cast<uint8_t>(std::lround((value >> 6) * 255.0 / 1023.0));
        }
        if (before < 0x8000u) plausible = false;
      }
      if (plausible) {
        std::memcpy(table, read, sizeof read);
        return 2;
      }
      // the PWL form: a 10-bit input's segment is its top 7 bits, the low 3 its place in the segment (eighths)
      plausible = true;
      for (int channel = 0; channel < 3 && plausible; ++channel) {
        uint32_t before = 0;
        for (int i = 0; i < 256; ++i) {
          const uint32_t input = static_cast<uint32_t>(std::lround(i * 1023.0 / 255.0));
          const uint8_t* pair = p + 512 * channel + 4 * (input >> 3);
          const uint32_t start = (static_cast<uint32_t>(pair[0]) << 8 | pair[1]) >> 6;
          const uint32_t rise = (static_cast<uint32_t>(pair[2]) << 8 | pair[3]) >> 6;
          const uint32_t value = start + rise * (input & 7u) / 8u;
          if (value < before || value > 1023u) {
            plausible = false;
            break;
          }
          before = value;
          read[channel][i] = static_cast<uint8_t>(std::lround(value * 255.0 / 1023.0));
        }
        if (before < 0x200u) plausible = false;
      }
      if (plausible) {
        std::memcpy(table, read, sizeof read);
        return 3;
      }
    }
  }
  if (ignored || !(gamma > 0.1f && gamma < 10.0f)) return 0;
  for (int i = 0; i < 256; ++i) {
    const double value = std::pow(i / 255.0, 1.0 / gamma) * 65535.0 + 0.5;
    const uint8_t shown = static_cast<uint8_t>(std::lround((static_cast<uint32_t>(value) >> 6) * 255.0 / 1023.0));
    for (int channel = 0; channel < 3; ++channel) table[channel][i] = shown;
  }
  return 1;
}

// The film pass's three vectors from the frame's first view (see above), and its settings as text for the log: true
// when the game draws the pass (0x82110B28's test) and the vectors look like 0x8213A310's.
struct Film {
  float bias[4], base[4], delta[4];
};

bool FilmFrom(const uint8_t* base, uint32_t view, Film& film, std::string& settings) {
  settings = "no view";
  if (!IsGuestData(view) || !IsGuestData(view + kViewFilmVectors + 0x30u)) return false;
  const uint32_t at = view + kViewFilm;
  const bool enabled = LoadU8(base, at) != 0, invert = LoadU8(base, at + 0x10u) != 0;
  float f[9];  // brightness, contrast, desaturation, dark tint, light tint
  const uint32_t offsets[9] = {0x04, 0x08, 0x0C, 0x14, 0x18, 0x1C, 0x20, 0x24, 0x28};
  for (int k = 0; k < 9; ++k) f[k] = LoadF32(base, at + offsets[k]);
  char text[320];
  std::snprintf(text, sizeof text, "view %08X: on %d, brightness %.3f, contrast %.3f, desaturation %.3f, invert %d, "
                "dark tint %.3f %.3f %.3f, light tint %.3f %.3f %.3f, no-film word %u", view, enabled ? 1 : 0, f[0],
                f[1], f[2], invert ? 1 : 0, f[3], f[4], f[5], f[6], f[7], f[8], LoadU32(base, view + kViewNoFilm));
  settings = text;
  bool defaults = f[0] == 0.0f && f[1] == 1.0f && f[2] == 0.0f && !invert;
  for (int k = 3; k < 9; ++k) defaults = defaults && f[k] == 1.0f;
  // 10:45: Killhouse's view has +0x13A4 = 1 (run cod4side20), for which 0x82331150 skips its own film pass, yet the
  // game's picture is warmer than the native one the way this film's tints make it (game red green blue 63 57 44,
  // native 61 61 59 at frame 4800): 0x82110CB8 takes another path for such a view (0x82110BD0, not read), so the
  // film is applied whatever +0x13A4 holds
  if (!enabled || defaults) return false;
  float* parts[3] = {film.bias, film.base, film.delta};
  for (uint32_t v = 0; v < 3; ++v)
    for (uint32_t k = 0; k < 4; ++k) parts[v][k] = LoadF32(base, view + kViewFilmVectors + 16u * v + 4u * k);
  bool plausible = std::isfinite(film.bias[3]) && film.bias[3] >= 0.0f && film.bias[3] <= 4096.0f;
  for (int k = 0; k < 3 && plausible; ++k)
    plausible = std::fabs(film.bias[k]) < 4.0f && std::fabs(film.base[k]) < 8.0f && std::fabs(film.delta[k]) < 8.0f;
  char vectors[160];
  std::snprintf(vectors, sizeof vectors, "; bias %.4f %.4f %.4f %.2f, base %.4f %.4f %.4f, delta %.4f %.4f %.4f",
                film.bias[0], film.bias[1], film.bias[2], film.bias[3], film.base[0], film.base[1], film.base[2],
                film.delta[0], film.delta[1], film.delta[2]);
  settings += vectors;
  return plausible;
}

// The film pass on one 8-bit picture, red first, 4 bytes a pixel.
void ApplyFilm(const Film& film, std::vector<uint8_t>& rgba) {
  for (size_t i = 0; i + 3 < rgba.size(); i += 4) {
    float c[3];
    for (int k = 0; k < 3; ++k) c[k] = rgba[i + k] / 255.0f;
    const float lum = 0.299f * c[0] + 0.587f * c[1] + 0.114f * c[2];
    for (int k = 0; k < 3; ++k) {
      const float out = film.bias[k] + (film.base[k] + film.delta[k] * lum) * (c[k] * film.bias[3] + lum);
      rgba[i + k] = static_cast<uint8_t>(std::clamp(out * 255.0f + 0.5f, 0.0f, 255.0f));
    }
  }
}

// [waw-decomp-cod4] 2026-11-11 round 5: a static model's light, as World at War's helper read the same engine's lit
// model pixel shaders (WAW-NATIVE.md round 3: the mod tools' PC "lp_sun" shader ps_3_0_022bfc47)
//     L = tex3D(model lighting, place + n / max(|n.x|, |n.y|, |n.z|) x lightingLookupScale)
//     light = 2 x L.rgb + L.a x saturate(dot(toward the sun, n)) x the sun's color
// the texture ("$model_lighting", code image 3) being a 3D 8_8_8_8 one the CPU fills, each model owning a 2 x 2 x 2
// block whose middle is its place (c8). Here: the eight texels around the place (red, green, blue, and in alpha the
// share of the sun that reaches the model), 0 to 1. False when the texture isn't such a 3D texture or the place is
// outside it (the model is then drawn unlit, as before). Read at the frame's end: the texture is the game's cache of
// the models' light, and a visible model's block stays as it is from one frame to the next.
bool ModelLightTexels(const uint8_t* base, const MeshDraw& m, float texels[8][4]) {
  const std::array<uint32_t, 6>& fetch = m.lighting_fetch;
  if (fetch[0] == 0) return false;
  const int32_t size[3] = {static_cast<int32_t>(fetch[2] & 0x7FFu) + 1,
                           static_cast<int32_t>((fetch[2] >> 11) & 0x7FFu) + 1,
                           static_cast<int32_t>((fetch[2] >> 22) & 0x3FFu) + 1};
  const uint32_t endian = (fetch[1] >> 6) & 3u;
  const bool volume = ((fetch[5] >> 9) & 3u) == 2u && (fetch[1] & 0x3Fu) == 6u && (endian == 2u || endian == 0u);
  const float* place = m.lighting_place;
  static bool logged = false;
  if (!logged) {
    logged = true;
    REXLOG_INFO("cod4: native side: the model lighting texture: fetch {:08X} {:08X} {:08X} {:08X} {:08X} {:08X}: "
                "{}x{}x{}, format {}, endian {}, {}, dimension {} ({}); the first model's place {:.5f} {:.5f} {:.5f} "
                "{:.5f} (from {})", fetch[0], fetch[1], fetch[2], fetch[3], fetch[4], fetch[5], size[0], size[1],
                size[2], fetch[1] & 0x3Fu, endian, (fetch[0] >> 31) ? "tiled" : "linear", (fetch[5] >> 9) & 3u,
                volume ? "read" : "not read: not a 3D 8_8_8_8 texture", place[0], place[1], place[2], place[3],
                m.lighting_place_from_packet ? "the command buffer's packet" : "the device's copy of c8");
  }
  if (!volume) return false;
  for (int k = 0; k < 3; ++k)
    if (!(place[k] > 0.0f && place[k] < 1.0f)) return false;
  const uint32_t pitch = std::max(((fetch[0] >> 22) & 0x1FFu) * 32u, static_cast<uint32_t>(size[0]));
  const uint32_t at = fetch[1] & 0x1FFFF000u;
  const bool tiled = (fetch[0] >> 31) != 0;
  int32_t low[3];
  for (int k = 0; k < 3; ++k) low[k] = static_cast<int32_t>(std::floor(place[k] * static_cast<float>(size[k]) - 0.5f));
  uint32_t words[8];
  for (int corner = 0; corner < 8; ++corner) {
    int32_t xyz[3];
    for (int k = 0; k < 3; ++k) xyz[k] = std::clamp(low[k] + ((corner >> k) & 1), 0, size[k] - 1);
    const int32_t offset = tiled ? iw::x360::gpu::XenosTexture::TiledOffset3D(xyz[0], xyz[1], xyz[2], pitch,
                                       static_cast<uint32_t>(size[1]), 2)
                                 : ((xyz[2] * size[1] + xyz[1]) * static_cast<int32_t>(pitch) + xyz[0]) * 4;
    uint32_t word = GpuU32(base, at + static_cast<uint32_t>(offset));  // 0xAARRGGBB with endian 2
    if (endian == 0u) word = __builtin_bswap32(word);
    words[corner] = word;
    texels[corner][0] = static_cast<float>((word >> 16) & 0xFFu) / 255.0f;
    texels[corner][1] = static_cast<float>((word >> 8) & 0xFFu) / 255.0f;
    texels[corner][2] = static_cast<float>(word & 0xFFu) / 255.0f;
    texels[corner][3] = static_cast<float>(word >> 24) / 255.0f;
  }
  static int logged_texels = 0;
  if (logged_texels < 3) {  // the first few blocks, to check the place against the texels
    ++logged_texels;
    REXLOG_INFO("cod4: native side: model light block at {:.5f} {:.5f} {:.5f} (texel {} {} {}): {:08X} {:08X} {:08X} "
                "{:08X} {:08X} {:08X} {:08X} {:08X}", place[0], place[1], place[2], low[0], low[1], low[2], words[0],
                words[1], words[2], words[3], words[4], words[5], words[6], words[7]);
  }
  return true;
}

// [waw-decomp-cod4] 2026-11-11 round 5: the model's light as ngl_vk's irradiance rows (World at War's helper's
// ModelLightRows, recomp_waw/src/waw_native_side.cpp, the same engine's shader): the lookup blends the eight texels by
// (1 +- t.x)(1 +- t.y)(1 +- t.z) / 8, t the normal divided by its largest part, taken here as the unit normal: the
// light 2 x L.rgb is A + B . t + the products of two parts + D t.x t.y t.z, sums of the texels with their corners'
// signs in the world's axes, turned into the mesh's own axes by the placement's rows (d.world, filled before). The
// sun's share is the texels' alpha blended toward the sun, and scales the sun's color (techniques with the sun only).
void ModelLightRows(const float texels[8][4], const float toward_sun[4], const float sun_color[4], bool sun,
                    ngl_vk_mesh_draw& d) {
  float axis[3][3];  // axis[j]: the mesh's axis j in the world, of unit length
  for (int j = 0; j < 3; ++j) {
    const float* row = &d.world[4 * j];
    const float length = std::sqrt(row[0] * row[0] + row[1] * row[1] + row[2] * row[2]);
    for (int k = 0; k < 3; ++k) axis[j][k] = length > 0.0f ? row[k] / length : (j == k ? 1.0f : 0.0f);
  }
  float a[3] = {}, b[3][3] = {}, pairs[3][3] = {}, cubic[3] = {};  // pairs: xy, yz, zx
  for (int corner = 0; corner < 8; ++corner) {
    float sign[3];
    for (int k = 0; k < 3; ++k) sign[k] = ((corner >> k) & 1) ? 1.0f : -1.0f;
    for (int c = 0; c < 3; ++c) {
      const float v = 2.0f * texels[corner][c] / 8.0f;  // the shader's 2 x L.rgb, the weights' 1/8
      a[c] += v;
      for (int k = 0; k < 3; ++k) b[k][c] += sign[k] * v;
      pairs[0][c] += sign[0] * sign[1] * v;
      pairs[1][c] += sign[1] * sign[2] * v;
      pairs[2][c] += sign[2] * sign[0] * v;
      cubic[c] += sign[0] * sign[1] * sign[2] * v;
    }
  }
  d.irradiance_rows = 9;
  for (int c = 0; c < 3; ++c) {
    float q[3][3] = {};  // the products of two parts as a symmetric form in the world's axes
    q[0][1] = q[1][0] = pairs[0][c] / 2.0f;
    q[1][2] = q[2][1] = pairs[1][c] / 2.0f;
    q[2][0] = q[0][2] = pairs[2][c] / 2.0f;
    float turned[3][3] = {};  // the same in the mesh's own axes
    for (int i = 0; i < 3; ++i)
      for (int j = 0; j < 3; ++j)
        for (int k = 0; k < 3; ++k)
          for (int l = 0; l < 3; ++l) turned[i][j] += axis[i][k] * q[k][l] * axis[j][l];
    for (int i = 0; i < 3; ++i) {
      d.irradiance[i][c] = a[c] + turned[i][i];  // xx, yy, zz: A once (x x + y y + z z = 1) and the form's own
      float linear = 0.0f;
      for (int k = 0; k < 3; ++k) linear += b[k][c] * axis[i][k];
      d.irradiance[6 + i][c] = linear;  // x, y, z
    }
    d.irradiance[3][c] = 2.0f * turned[0][1];  // xy
    d.irradiance[4][c] = 2.0f * turned[1][2];  // yz
    d.irradiance[5][c] = 2.0f * turned[2][0];  // zx
    d.irradiance_cubic[c] = cubic[c];
    d.ambient[c] = a[c];
  }
  for (int k = 0; k < 3; ++k)
    for (int j = 0; j < 3; ++j) d.irradiance_cubic_axes[k][j] = axis[j][k];  // world axis k in the mesh's space
  // the sun: the way it travels, and its color times its share toward the sun (the lookup at the sun's way divided by
  // its largest part)
  const float length = std::sqrt(toward_sun[0] * toward_sun[0] + toward_sun[1] * toward_sun[1] +
                                 toward_sun[2] * toward_sun[2]);
  const float largest = std::max({std::fabs(toward_sun[0]), std::fabs(toward_sun[1]), std::fabs(toward_sun[2])});
  float share = 0.0f;
  for (int corner = 0; corner < 8; ++corner) {
    float weight = 1.0f;
    for (int k = 0; k < 3; ++k) {
      const float t = largest > 0.0f ? toward_sun[k] / largest : 0.0f;
      weight *= 0.5f * (1.0f + (((corner >> k) & 1) ? t : -t));
    }
    share += weight * texels[corner][3];
  }
  for (int k = 0; k < 3; ++k) {
    d.light_direction[k] = length > 0.0f ? -toward_sun[k] / length : 0.0f;
    d.light_color[k] = sun ? std::clamp(sun_color[k], 0.0f, 4.0f) * std::clamp(share, 0.0f, 1.0f) : 0.0f;
  }
}

// [cod4-r19] 2026-11-25: split screen's 3D (the splitscreen audit; Call of Duty 3's per-player scissor in ngl_side.cpp
// and ngl_vk.h's scissor fields, its pattern, not its code). Each local player's world draws carry that player's
// viewport (state + 0xA5C, in the game's 3D pixels), and the GPU puts their clip space there. ngl_vk draws a mesh over
// its whole target, so round 18 showed every player's 3D over the whole screen, one on top of the other. Now
// split_screen::ViewPlaces moves each draw into its view's place and cuts it to that.
// [cod4-r19d] Runs cod4r22 to cod4r25: the 360 draws split screen one player a frame of the back end: frame n holds
// player 1's scene alone (every world draw's viewport 0,0 1024x300, the top), frame n + 1 player 2's (0,300 1024x300,
// the bottom), and the GPU's copy of each to its part keeps the other's. So each frame is joined with the other
// players' latest scenes before it is drawn (SplitJoin).
// [cod4-r19f] 2026-11-25: the depth ranges, as the console's viewport gives them (run cod4r28, both programs): the
// scene's draws go from 0.984 at the near plane to 0 far away, the gun and arms from 1 to 0.984 (IW3's view models in
// a band of their own in front of everything, so they never go into a wall). Its depth test keeps the larger; ngl_vk
// keeps the smaller of clip z over w, 0 near to 1 far (t, after the turn above). The console's depth at t is
// near + t (far - near); as ngl_vk's, 1 - that: d = (1 - near) + (near - far) t, column 2 of the row-vector matrix
// times (near - far) plus column 3 times (1 - near). A view model's band: d = 0.016 t, 0 to 0.016. Every scene draw
// takes the scene's band, d = 0.016 + 0.984 t, whatever its own (Killhouse's scene has draws at 1 to 0 as well: the
// same surfaces must keep one depth). The order this gives is the console's. True for a view model.
constexpr float kSceneDepthNear = 0.984f;
bool DepthBand(float depth_near, float depth_far, float view_projection[16]) {
  const bool view_model = depth_far > 0.5f && depth_near > depth_far;
  const float scale = view_model ? depth_near - depth_far : kSceneDepthNear;
  const float lift = view_model ? 1.0f - depth_near : 1.0f - kSceneDepthNear;
  for (int i = 0; i < 4; ++i)
    view_projection[4 * i + 2] = scale * view_projection[4 * i + 2] + lift * view_projection[4 * i + 3];
  return view_model;
}

// The places of these draws' views. [split-detail] 2026-12-22: from the size the game draws its scene at now, 1280 x
// 720 or the console's 1024 x 600 (game_draw_size). Counted from the last draw to the first: the frame's own view
// stands first (SplitJoin), and where a kept one of an older layout overlaps it, the own one is seen.
split_screen::ViewPlaces PlacesOfViews(const std::vector<MeshDraw>& meshes) {
  const f2::DrawSizes game = f2::DrawSizesNow();
  split_screen::ViewPlaces places({game.scene_width, game.scene_height},
                                  {static_cast<int32_t>(g_picture_width), static_cast<int32_t>(g_picture_height)});
  for (auto m = meshes.rbegin(); m != meshes.rend(); ++m) places.Add(m->viewport);
  return places;
}

// [acct2-bro] 2026-11-28 iw3fix1128 b2 (D1): the pass's depth state, GFXS1 (the material's state bits, word 1: the
// state table's entry + 4), as World at War's GameDepthState reads it (the same IW3 bits: 0 depth write, 1 no depth
// test, 2-3 the function in IW3's order ALWAYS, LESS, EQUAL, LESS_OR_EQUAL, 4-5 the polygon offset n, 6 stencil).
// R_SetPolygonOffset is World at War's code (its bias -n x r_polygonOffsetBias x 2^-16 turned over for the 360's
// depth; twice that and no slope part when the slope byte is 0). ngl_vk's z is 1 - the console's window depth (the
// turn and DepthBand: d = 1 - depth in the scene's band and the view models'), so the move is n x bias x 2^-16 x
// (1 or 2), times kSceneDepthNear / its range for a scene draw with a range of its own (d = 1 - 0.984 z there), and
// only on a draw whose z was turned. The slope part goes on ngl_vk's decal pipelines (ngl_vk_set_decal_depth_bias).
// Dvar pointers (their current value at +0xC): run iw3fix1128's decompile reads of the 360 programs.
#if defined(COD4_MP)
constexpr uint32_t kPolygonOffsetBiasDvar = 0x85009B1Cu, kPolygonOffsetScaleDvar = 0x85009B00u;
constexpr uint32_t kPolygonOffsetSlope = 0x84CD3965u;
#else
constexpr uint32_t kPolygonOffsetBiasDvar = 0x83781CE0u, kPolygonOffsetScaleDvar = 0x83781CC4u;
constexpr uint32_t kPolygonOffsetSlope = 0x835A1069u;
#endif
constexpr uint32_t kDvarCurrent = 0xCu;
constexpr uint32_t kGfxs1DepthWrite = 0x1u, kGfxs1NoDepthTest = 0x2u, kGfxs1DepthFunction = 0xCu;
constexpr uint32_t kGfxs1PolygonOffset = 0x30u, kGfxs1Stencil = 0x40u;
enum : uint32_t { kDepthAlways = 0, kDepthLess = 1, kDepthEqual = 2, kDepthLessEqual = 3 };  // bits 2-3

struct GameOffset {
  bool known = false;  // both dvars found under their names
  float bias = 0.0f, scale = 0.0f;
  bool slope = false;
};

GameOffset ReadGameOffset(const uint8_t* base) {
  GameOffset g;
  const uint32_t bias = LoadU32(base, kPolygonOffsetBiasDvar), scale = LoadU32(base, kPolygonOffsetScaleDvar);
  if (IsGuestData(bias) && IsGuestData(scale) && Text(base, LoadU32(base, bias)) == "r_polygonOffsetBias" &&
      Text(base, LoadU32(base, scale)) == "r_polygonOffsetScale") {
    g.bias = LoadF32(base, bias + kDvarCurrent);
    g.scale = LoadF32(base, scale + kDvarCurrent);
    g.known = std::isfinite(g.bias) && std::isfinite(g.scale) && std::fabs(g.bias) <= 64.0f &&
              std::fabs(g.scale) <= 64.0f;
  }
  g.slope = LoadU8(base, kPolygonOffsetSlope) != 0;
  static std::string logged;  // once, and again when any of it changes
  char text[160];
  std::snprintf(text, sizeof text, "%s, r_polygonOffsetBias %.3f, r_polygonOffsetScale %.3f, the slope byte %u",
                g.known ? "found" : "not found", g.bias, g.scale, g.slope ? 1u : 0u);
  if (logged != text) {
    logged = text;
    REXLOG_INFO("cod4: native side: iw3fix: the polygon offset's dvars {}", text);
  }
  return g;
}

struct DecalCensus {  // since the last 600-frame line (FrameEnd)
  uint64_t by_offset[4] = {}, moved = 0, to_decal = 0, to_decal_alpha = 0, kept_opaque = 0, kept_blend = 0;
  uint64_t unplaced = 0, opaque_no_write = 0, no_test = 0, no_test_honored = 0, always = 0, always_honored = 0;
  uint64_t less = 0, equal = 0, stencil = 0;
  float most_move = 0.0f;
};
DecalCensus g_decals;

void GameDepthState(const MeshDraw& m, const GameOffset& g, bool turned, ngl_vk_mesh_draw& d) {
  DecalCensus& c = g_decals;
  const uint32_t s1 = m.state1;
  const uint32_t n = (s1 & kGfxs1PolygonOffset) >> 4, function = (s1 & kGfxs1DepthFunction) >> 2;
  const bool writes = (s1 & kGfxs1DepthWrite) != 0, opaque = d.alpha != NGL_VK_ALPHA_BLEND;
  const bool untested = (s1 & kGfxs1NoDepthTest) != 0;
  ++c.by_offset[n];
  c.stencil += (s1 & kGfxs1Stencil) != 0;
  if (untested) ++c.no_test;
  else if (function == kDepthAlways) ++c.always;
  else if (function == kDepthEqual) ++c.equal;
  else if (function == kDepthLess) ++c.less;
  if (n == 1 || n == 2) {
    if (!g.known || !turned) {
      ++c.unplaced;
    } else {
      const bool view_model = m.depth_far > 0.5f && m.depth_near > m.depth_far;  // DepthBand's
      const float range = m.depth_near - m.depth_far;
      const float scale = view_model || !(std::fabs(range) > 0.01f) ? 1.0f : kSceneDepthNear / std::fabs(range);
      const float move = float(n) * g.bias * (1.0f / 65536.0f) * (g.slope ? 1.0f : 2.0f) * scale;
      for (int i = 0; i < 4; ++i) d.view_projection[4 * i + 2] += move * d.view_projection[4 * i + 3];
      ++c.moved;
      c.most_move = std::max(c.most_move, std::fabs(move));
      if (opaque && !writes) {
        d.decal_alpha = d.alpha;
        d.alpha = NGL_VK_ALPHA_BLEND;
        d.blend = NGL_VK_BLEND_DECAL;
        ++c.to_decal;
      } else if (!opaque && d.blend == NGL_VK_BLEND_ALPHA) {
        d.blend = NGL_VK_BLEND_DECAL_ALPHA;
        ++c.to_decal_alpha;
      } else {
        ++(opaque ? c.kept_opaque : c.kept_blend);
      }
    }
  } else if (opaque && !writes && n == 0) {
    ++c.opaque_no_write;
  }
  if ((untested || function == kDepthAlways) && d.alpha == NGL_VK_ALPHA_BLEND) {
    for (int i = 0; i < 4; ++i) d.view_projection[4 * i + 2] = 0.0f;
    ++(untested ? c.no_test_honored : c.always_honored);
  }
}

// Hands the kept frame's world draws to ngl_vk.
void SetMeshes(const uint8_t* base, uint64_t frame, const Frame& kept, int mode, std::string& summary) {
  std::vector<ngl_vk_mesh_draw> draws;
  draws.reserve(kept.meshes.size());
  uint32_t built = 0, failed = 0, textured = 0, lightmapped = 0, turned = 0;
  const double asked = REXCVAR_GET(cod4_debug_native_light_scale);
  const float light_scale = asked > 0.0 ? static_cast<float>(asked) : kLightScale;
  bool logged = false;
  // [acct2-bro] 2026-11-28 iw3fix1128 b2 (D1): the game's polygon offset this frame (GameDepthState), its slope part
  // on the decal pipelines
  const GameOffset game_offset = ReadGameOffset(base);
  ngl_vk_set_decal_depth_bias(0.0f, game_offset.known && game_offset.slope ? game_offset.scale : 0.0f);
  // [waw-decomp-cod4] 08:55: the pages: for each surface lightmap index (FindSurface) the textures its draws read
  // the lightmap from, and how often (logged once). 09:55: and the pages the draws are given (page_of).
  std::map<uint32_t, std::map<uint32_t, uint32_t>> seen;
  std::map<uint32_t, std::map<uint32_t, uint32_t>> checked_seen;  // the same, of the draws whose page was checked
  std::map<uint32_t, TextureRef> by_texture;
  for (const MeshDraw& m : kept.meshes) {
    if (m.model) continue;
    const TextureRef& own = m.lightmap_primary.texture != 0 ? m.lightmap_primary : m.lightmap_secondary;
    ++seen[m.surface < 0 ? 0x100u : m.lightmap_index][own.texture];
    if (m.surface >= 0 && m.page_checked && m.lightmap_index < kNoLightmapIndex)
      ++checked_seen[m.lightmap_index][own.texture];
    by_texture[own.texture] = own;
  }
  std::map<uint32_t, uint32_t> checked;  // lightmap index -> its most frequent checked page
  for (const auto& [index, textures] : checked_seen) {
    uint32_t most = 0;
    for (const auto& [texture, count] : textures)
      if (count > most) most = count, checked[index] = texture;
  }
  std::string listed;
  for (const auto& [index, textures] : seen) {
    char entry[48];
    if (index == 0x100u) {
      listed += "; no surface found:";
    } else {
      std::snprintf(entry, sizeof entry, "; index %u:", index);
      listed += entry;
    }
    for (const auto& [texture, count] : textures) {
      std::snprintf(entry, sizeof entry, " %08X x%u", texture, count);
      listed += entry;
    }
  }
  const uint32_t world_address = TheWorld(base);
  LogLightmapPages(base, world_address, checked);
  // the page a draw is lit from: by its surface's lightmap index (kNoLightmapIndex's comment); `none` when the index
  // says it has no lightmap
  auto page_of = [&](const MeshDraw& m, bool& none) -> TextureRef {
    none = false;
    const TextureRef& own = m.lightmap_primary.texture != 0 ? m.lightmap_primary : m.lightmap_secondary;
    if (m.surface < 0 || m.lightmap_index > kNoLightmapIndex) return own;  // no surface found: as read
    if (m.lightmap_index == kNoLightmapIndex) {
      none = true;
      return TextureRef{};
    }
    if (world_address != 0) {
      const LoadedWorld world(base, world_address, LoadU32);
      const TextureRef ref = TextureAt(base, world.LightmapPage(m.lightmap_index));
      if (ref.texture != 0) return ref;
    }
    if (const auto found = checked.find(m.lightmap_index); found != checked.end())
      if (const auto ref = by_texture.find(found->second); ref != by_texture.end()) return ref->second;
    return own;
  };
  static uint64_t pages_logged = ~0ull;
  if (mode == 0 && pages_logged == ~0ull && !kept.meshes.empty()) {
    pages_logged = frame;
    REXLOG_INFO("cod4: native side: frame {}: the lightmap textures read by the surfaces' lightmap index{}", frame,
                listed);
  }
  const bool quiet = !SavedFrame(frame);  // [waw-decomp-cod4] 2026-11-11 round 6: drawn for the window alone
  if (mode == 0 && !quiet) {  // every kept frame: the pages given, and how many draws they changed
    std::map<uint32_t, std::pair<uint32_t, uint32_t>> given;  // index -> (page, draws given another than read)
    for (const MeshDraw& m : kept.meshes) {
      if (m.model || m.surface < 0) continue;
      bool none = false;
      const TextureRef page = page_of(m, none);
      const TextureRef& own = m.lightmap_primary.texture != 0 ? m.lightmap_primary : m.lightmap_secondary;
      auto& entry = given[m.lightmap_index];
      entry.first = page.texture;
      entry.second += page.texture != own.texture;
    }
    std::string pages;
    for (const auto& [index, entry] : given) {
      char text[64];
      std::snprintf(text, sizeof text, "; index %u: %08X (%u draws changed)", index, entry.first, entry.second);
      pages += text;
    }
    REXLOG_INFO("cod4: native side: frame {}: lightmap pages by index{}", frame, pages);
  }
  uint32_t models = 0;
  // [waw-decomp-cod4] 2026-11-11 round 5: the static models lit by their block of the model lighting texture
  // (ModelLightTexels)
  uint32_t models_lit = 0, omni_draws = 0, sky_draws = 0;
  uint32_t view_models = 0;  // [cod4-r19f] draws in the view models' depth band (DepthBand)
  // [cod4-r12] 2026-11-24: the sky's box is drawn after the other draws, through the first world surface's
  // view-projection (the box is in the eye-relative world axes that one takes), not the sky draw's own registers:
  // rounds 7 to 10 drew the sky black both as itself and as the box, the one thing those share being its registers
  // [cod4-r19] one sky and one first world surface for each view (split screen: each player's viewport)
  struct SkyView {
    const SkyFaces* sky_faces = nullptr;
    float sky_own_vp[16] = {}, world_vp[16] = {};
    bool have_world_vp = false;
    float shape = 0.0f;  // [split-detail] the width by the height that the game made its picture for
  };
  std::map<std::array<int32_t, 4>, SkyView> views;
  const split_screen::ViewPlaces places = PlacesOfViews(kept.meshes);  // [split-detail]
  uint32_t split_draws = 0;
  for (const MeshDraw& m : kept.meshes) {
    if (m.model && mode == 6) continue;  // 10:10: mode 6 is mode 0 without the static models
    uint32_t frame_corners = 0, index_count = 0;  // [waw-decomp-cod4] round 6 (g_mesh_room_tight)
    const uint32_t mesh = MeshFor(base, m, built, frame_corners, index_count);
    if (mesh == 0) {
      ++failed;
      continue;
    }
    ngl_vk_mesh_draw d{};
    d.mesh = mesh;
    d.corners = frame_corners;  // [waw-decomp-cod4] round 6: this frame's corners, or 0: the mesh's own
    d.index_count = index_count;  // and how many of the shared mesh's indices, or 0: all
    d.tint = 0x7F7F7Fu;  // a draw without a texture: mid grey (not 0x808080: bit 23 is a flag on lit draws)
    g_texture_material = m.material;  // [cod4-r14]
    g_texture_base = base;
    d.texture = TextureFor(base, m.color);
    g_texture_material = 0;
    bool no_lightmap = m.model;  // the surface's lightmap index is 0x1F (or a static model): drawn unlit
    const TextureRef page = m.model ? TextureRef{} : page_of(m, no_lightmap);
    models += m.model;
    d.lightmap = mode == 3 || no_lightmap ? 0 : LightmapFor(base, page, mode == 6 ? 0 : mode);
    d.shading = d.lightmap                  ? NGL_VK_SHADE_LIGHTMAP
                : mode == 3 || no_lightmap ? NGL_VK_SHADE_UNLIT
                                           : NGL_VK_SHADE_LIGHT;
    textured += d.texture != 0;
    lightmapped += d.lightmap != 0;
    if (d.lightmap) {
      // the light: scale x (the lightmap's color + the sun's color x the lightmap's alpha x the normal against the
      // sun); the sun only for the techniques that have it
      d.lit = 1;
      d.lightmap_scale = light_scale;
      const bool sun = mode == 0 && m.technique_type >= kSunTechniqueFirst && m.technique_type <= kSunTechniqueLast;
      const float* s = m.sun_position;  // a direction: toward the sun
      const float length = std::sqrt(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]);
      for (int k = 0; k < 3; ++k) {
        d.light_direction[k] = length > 0.0f ? -s[k] / length : 0.0f;  // the way it travels
        d.light_color[k] = sun ? std::clamp(m.sun_diffuse[k] / light_scale, 0.0f, 4.0f) : 0.0f;
      }
    }
    d.alpha = AlphaOf(m.state0);
    if (d.alpha == NGL_VK_ALPHA_BLEND) d.blend = ((m.state0 >> 4) & 0xFu) == 2 ? NGL_VK_BLEND_ADD : NGL_VK_BLEND_ALPHA;
    // the world matrix (KeepWorldDraw; for the world's surfaces a move by the eye's place) in Direct3D's row-vector
    // form
    for (int i = 0; i < 4; ++i)
      for (int r = 0; r < 4; ++r) d.world[4 * i + r] = m.world_columns ? m.world_rows[r][i] : m.world_rows[i][r];
    // Direct3D's row-vector matrix from the four registers: as columns, entry [i][r] = register r's part i; as
    // rows, entry [i][r] = register i's part r
    for (int i = 0; i < 4; ++i)
      for (int r = 0; r < 4; ++r) d.view_projection[4 * i + r] = m.columns ? m.rows[r][i] : m.rows[i][r];
    // [waw-decomp-cod4] 2026-11-11 round 5: a static model lit by its block of the model lighting texture (else
    // unlit, as before); not in mode 3 (nothing lit there)
    if (m.model && mode != 3) {
      float texels[8][4];
      const bool found = m.light_kept ? m.light_found : ModelLightTexels(base, m, texels);  // [cod4-r19e]
      if (m.light_kept) std::memcpy(texels, m.light_texels, sizeof texels);
      if (found) {
        d.shading = NGL_VK_SHADE_LIGHT;
        d.lit = 1;
        const bool sun = mode == 0 && m.technique_type >= kSunTechniqueFirst && m.technique_type <= kSunTechniqueLast;
        ModelLightRows(texels, m.sun_position, m.sun_diffuse, sun, d);
        ++models_lit;
      }
    }
    // [cod4-r9] 2026-11-24: the omni lights found for this draw (AttachOmni), in the same eye-relative space its world
    // matrix maps it to; their color taken before the lightmap's scale, as the sun's is; mode 0 only, lit draws only
    if (d.lit && mode == 0 && m.omni_count > 0) {
      d.point_light_count = m.omni_count;
      for (uint32_t l = 0; l < m.omni_count; ++l) {
        for (int k = 0; k < 8; ++k) d.point_light[l][k] = m.omni[l][k];
        if (d.lightmap)
          for (int k = 4; k < 7; ++k) d.point_light[l][k] = std::clamp(m.omni[l][k] / light_scale, 0.0f, 16.0f);
      }
      ++omni_draws;
    }
    // The console's depth runs the other way (1 at the near plane, 0 far away: the state's depth range is 1 to 0,
    // run cod4cap1): far along the view (the w register's direction) clip z over w nears `limit`, and where that is
    // below one half, z is turned over (w - z) for ngl_vk, which takes Direct3D's usual 0 near to 1 far.
    const float z[3] = {d.view_projection[2], d.view_projection[6], d.view_projection[10]};
    const float w[3] = {d.view_projection[3], d.view_projection[7], d.view_projection[11]};
    const float along = w[0] * w[0] + w[1] * w[1] + w[2] * w[2];
    const float limit = along > 0.0f ? (z[0] * w[0] + z[1] * w[1] + z[2] * w[2]) / along : 1.0f;
    if (limit < 0.5f) {
      ++turned;
      for (int i = 0; i < 4; ++i)
        d.view_projection[4 * i + 2] = d.view_projection[4 * i + 3] - d.view_projection[4 * i + 2];
    }
    view_models += DepthBand(m.depth_near, m.depth_far, d.view_projection);  // [cod4-r19f]
    if (!m.sky) GameDepthState(m, game_offset, limit < 0.5f, d);  // [acct2-bro] 2026-11-28 iw3fix1128 b2 (D1)
    if (!logged && mode == 0 && !quiet) {  // [waw-decomp-cod4] round 6: saved frames only
      logged = true;
      REXLOG_INFO("cod4: native side: frame {}: the first draw's registers: x {:.4f} {:.4f} {:.4f} {:.2f}, y {:.4f} "
                  "{:.4f} {:.4f} {:.2f}, z {:.5f} {:.5f} {:.5f} {:.3f}, w {:.4f} {:.4f} {:.4f} {:.2f} (taken as {}); "
                  "depth far away {:.4f}{}; lightmap scale {:.2f}", frame, m.rows[0][0], m.rows[0][1], m.rows[0][2],
                  m.rows[0][3], m.rows[1][0], m.rows[1][1], m.rows[1][2], m.rows[1][3], m.rows[2][0], m.rows[2][1],
                  m.rows[2][2], m.rows[2][3], m.rows[3][0], m.rows[3][1], m.rows[3][2], m.rows[3][3],
                  m.columns ? "columns" : "rows", limit, limit < 0.5f ? " (turned over)" : "", light_scale);
    }
    // [cod4-r9] 2026-11-24: the sky's draw as the box of its cube's faces (SkyFacesFor), seen through the same
    // view-projection (its depth already turned over), unlit and without fog as the sky's pixel shader is
    SkyView& view = views[m.viewport];
    if (!m.model && !m.dynamic && m.surface >= 0) view.shape = split_screen::ShapeOf(d.view_projection);
    places.MoveInto(m.viewport, d.view_projection);
    split_draws += places.IsPart(m.viewport);
    if (m.sky) {
      if (const SkyFaces* faces = SkyFacesFor(base, m.cube)) {
        view.sky_faces = faces;  // [cod4-r12] drawn after the loop (below)
        std::memcpy(view.sky_own_vp, d.view_projection, sizeof view.sky_own_vp);
        ++sky_draws;
        continue;
      }
    }
    if (!view.have_world_vp && !m.model && !m.dynamic && m.surface >= 0) {  // [cod4-r12] the first world surface's
      std::memcpy(view.world_vp, d.view_projection, sizeof view.world_vp);
      view.have_world_vp = true;
    }
    places.AddDraw(m.viewport, d, draws);
  }
  for (auto& entry : views) {
    SkyView& view = entry.second;
    const SkyFaces* sky_faces = view.sky_faces;
    const float* sky_own_vp = view.sky_own_vp;
    const float* world_vp = view.world_vp;
    const bool have_world_vp = view.have_world_vp;
    // [cod4-r12] 2026-11-24: the sky's box, unlit and without fog as the sky's pixel shader is, through the first world
    // surface's view-projection (its own when the frame has none). On saved frames, where the middle of each face lands
    // (clip x y z w) under both, so a black sky can be told from a box off the screen.
    if (sky_faces != nullptr) {
      const float* vp = have_world_vp ? world_vp : sky_own_vp;
      for (uint32_t face = 0; face < 6; ++face) {
        const uint32_t box = SkyBoxFace(face);
        if (box == 0) continue;
        ngl_vk_mesh_draw s{};
        s.mesh = box;
        s.tint = 0x7F7F7Fu;
        s.texture = sky_faces->faces[face];
        s.shading = NGL_VK_SHADE_UNLIT;
        s.alpha = NGL_VK_ALPHA_OPAQUE;
        for (int i = 0; i < 16; ++i) s.world[i] = (i % 5 == 0) ? 1.0f : 0.0f;
        std::memcpy(s.view_projection, vp, sizeof s.view_projection);
        places.AddDraw(entry.first, s, draws);  // [cod4-r19] its view's part
      }
      if (mode == 0 && !quiet) {
        std::string where;
        for (uint32_t face = 0; face < 6; ++face) {
          float p[3] = {0.0f, 0.0f, 0.0f};
          p[face / 2] = (face & 1u) ? -kSkyBoxReach : kSkyBoxReach;
          for (const float* m4 : {world_vp, sky_own_vp}) {
            float c[4];
            for (int k = 0; k < 4; ++k) c[k] = p[0] * m4[k] + p[1] * m4[4 + k] + p[2] * m4[8 + k] + m4[12 + k];
            char text[96];
            std::snprintf(text, sizeof text, "%s%u%s %.2f %.2f %.6f w %.0f", m4 == world_vp ? (face ? "; " : "") : " / ",
                          face, m4 == world_vp ? ":" : " own:", c[3] != 0.0f ? c[0] / c[3] : 0.0f,
                          c[3] != 0.0f ? c[1] / c[3] : 0.0f, c[3] != 0.0f ? c[2] / c[3] : 0.0f, c[3]);
            where += text;
          }
        }
        REXLOG_INFO("cod4: native side: frame {}: the sky's box through {} view-projection; the faces' middles (x y z "
                    "over w): {}", frame, have_world_vp ? "the first world surface's" : "its own", where);
      }
    }
  }  // [cod4-r19] each view
  if (split_screen::ViewLog::On()) {  // [split-detail] 2026-12-22
    static split_screen::ViewLog log("cod4");
    for (const auto& [viewport, view] : views) log.View("3D", viewport, view.shape);
    for (const auto& [viewport, count] : kept.viewports_2d)
      log.View("2D", viewport, float(viewport[2]) / float(viewport[3]));
    for (const Draw2D& d : kept.draws_2d)
      log.Cover(NameOf(base, d.material), d.view, kept.corners_2d.data() + d.first, d.count);
    log.Write(frame, places.Text());
  }
  if (mode == 0 && !quiet) {  // [cod4-r19] the world draws' viewports, and how many were moved into their part
    std::string listed_views;
    for (const auto& [viewport, count] : kept.viewports_3d) {
      char entry[64];
      std::snprintf(entry, sizeof entry, " %d,%d %dx%d:%u", viewport[0], viewport[1], viewport[2], viewport[3], count);
      listed_views += entry;
    }
    REXLOG_INFO("cod4: native split 3D: frame {}: viewports:{}; {}; {} draws moved into their part; "
                "target {}x{}; {} draws in the view models' depth band", frame,  // [cod4-r19f]
                listed_views.empty() ? " none" : listed_views, places.Text(), split_draws, g_picture_width,
                g_picture_height, view_models);
  }
  ngl_vk_set_meshes(draws.data(), static_cast<uint32_t>(draws.size()));
  ngl_vk_set_sun_shadow(nullptr, nullptr);
  summary = std::to_string(draws.size()) + " world draws (" + std::to_string(models) + " of them static models', " +
            std::to_string(models_lit) + " models lit by their light's texture, " +
            std::to_string(textured) + " textured, " + std::to_string(lightmapped) + " lightmapped, " +
            std::to_string(turned) + " with the depth turned over, " + std::to_string(built) + " meshes made, " +
            std::to_string(failed) + " not made, " + std::to_string(omni_draws) + " with omni lights, " +
            std::to_string(sky_draws) + " sky drawn as the cube's box) drawn";
  if (g_corner_count > 0) {
    const double n = static_cast<double>(g_corner_count);
    char line[256];
    std::snprintf(line, sizeof(line),
                  " (the corners' colors so far: averages blue %.1f green %.1f red %.1f alpha %.1f, %.1f%% not white)",
                  g_corner_colors[0] / n, g_corner_colors[1] / n, g_corner_colors[2] / n, g_corner_colors[3] / n,
                  100.0 * static_cast<double>(g_corners_not_white) / n);
    summary += line;
  }
}

// [cod4-r17] 2026-11-25: split screen's 2D (the splitscreen audit; Call of Duty 3's SplitScissor and CutToViewports in
// ngl_side.cpp, its pattern, not its code). A 2D draw's corners are in its viewport's pixels; the GPU puts them at the
// viewport's place and cuts them to it. Round 8 drew them at the screen's top left on a screen the size of the last
// viewport, so in split screen every view's HUD landed on the first view's place, stretched. Now each corner is moved
// by its viewport's x and y, the screen is the viewports' whole extent, and a draw whose viewport isn't the whole
// screen has its triangles cut to the viewport (ngl_vk_draw_quads has no scissor): each triangle is clipped against
// the four edges (Sutherland-Hodgman), u, v and the color's four channels interpolated, and the polygon left is put
// back as a fan. With one view (viewport 0, 0 and the whole screen) nothing changes.
namespace split2d {
struct V {
  float x, y, u, v, c[4];
};
V FromCorner(const Corner2D& k, float dx, float dy) {
  V r{k.x + dx, k.y + dy, k.u, k.v, {}};
  for (int i = 0; i < 4; ++i) r.c[i] = static_cast<float>((k.color >> (8 * i)) & 0xFFu);
  return r;
}
uint32_t ColorOf(const V& r) {
  uint32_t color = 0;
  for (int i = 0; i < 4; ++i) {
    const float x = std::clamp(r.c[i], 0.0f, 255.0f);
    color |= static_cast<uint32_t>(x + 0.5f) << (8 * i);
  }
  return color;
}
V Lerp(const V& a, const V& b, float t) {
  V r{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.u + (b.u - a.u) * t, a.v + (b.v - a.v) * t, {}};
  for (int i = 0; i < 4; ++i) r.c[i] = a.c[i] + (b.c[i] - a.c[i]) * t;
  return r;
}
// keeps the part of poly where side * (axis value - edge) >= 0
std::vector<V> Clip(const std::vector<V>& poly, int axis, float edge, float side) {
  std::vector<V> out;
  const size_t n = poly.size();
  for (size_t i = 0; i < n; ++i) {
    const V& a = poly[i];
    const V& b = poly[(i + 1) % n];
    const float da = side * ((axis == 0 ? a.x : a.y) - edge), db = side * ((axis == 0 ? b.x : b.y) - edge);
    if (da >= 0) out.push_back(a);
    if ((da >= 0) != (db >= 0)) out.push_back(Lerp(a, b, da / (da - db)));
  }
  return out;
}
}  // namespace split2d

// Draws a kept frame natively and hands the picture to the helper thread. [waw-decomp-cod4] 2026-11-11 round 6: with
// cod4_native_vulkan every frame, each picture handed to the window (cod4_native_window.h); only the saved frames (the
// check's) are logged, read back and saved then.
// [waw-decomp] 2026-12-08 stale C4-1: the drawn frame's other parts' films (SplitJoin) for DrawFrame
struct SplitFilm {
  std::array<int32_t, 4> part{};
  bool on = false;
  Film film{};
};
std::vector<SplitFilm> g_split_films;
std::array<int32_t, 4> g_split_own_part{};
bool g_split_own = false;
uint64_t g_split_film_parts = 0;  // parts given their own film so far (logged with the frame's summary)

void DrawFrame(const uint8_t* base, uint64_t frame, const Frame& kept) {
  if (g_state < 0) return;
  const bool saved = SavedFrame(frame);
  // [cod4-r13] 2026-11-24: the window's size changed (and has stayed so for a third of a second): ngl_vk closed and
  // opened again at the new size, between two frames (every texture and mesh then made again as they are drawn);
  // [cod4-r15] with an ngl_vk that has ngl_vk_set_target_size, only the target is remade
  if (g_state == 1 && NativeVulkanOn()) {
    static uint32_t pending_width = 0, pending_height = 0;
    static auto pending_since = std::chrono::steady_clock::now();
    uint32_t width = 0, height = 0;
    const char* from = "";
    PictureSize(&width, &height, &from);
    const int32_t resize_test = REXCVAR_GET(cod4_debug_native_resize_test);
    if (resize_test > 0 && frame >= uint64_t(resize_test) && frame < 2 * uint64_t(resize_test)) {
      width = 1920;
      height = 1080;
      from = "cod4_debug_native_resize_test";
    }
    if (width == g_picture_width && height == g_picture_height) {
      pending_width = pending_height = 0;
    } else if (width != pending_width || height != pending_height) {
      pending_width = width;
      pending_height = height;
      pending_since = std::chrono::steady_clock::now();
    } else if (MillisecondsSince(pending_since) >= 300.0) {
      REXLOG_INFO("cod4: native side: frame {}: the picture's size changes from {}x{} to {}x{} ({})", frame,
                  g_picture_width, g_picture_height, width, height, from);
      pending_width = pending_height = 0;
      bool resized = false;
#ifdef NGL_VK_SET_TARGET_SIZE
      // [cod4-r15] 2026-11-24: ngl_vk remakes only the target and what is sized from it, keeping every texture, mesh
      // and pipeline (rexglue-native's ngl_vk_set_target_size); between frames, as it asks. CoD4 doesn't take
      // ngl_vk_backend, so there is no view of the old target to take again. On failure the old target stays whole
      // and the close-and-open below is used.
      if (ngl_vk_set_target_size(width, height) == 0) {
        g_picture_width = width;
        g_picture_height = height;
        resized = true;
        REXLOG_INFO("cod4: native side: ngl_vk's picture is now {}x{} (textures and meshes kept)", width, height);
      } else {
        REXLOG_WARN("cod4: native side: ngl_vk_set_target_size({}x{}) failed; ngl_vk is closed and opened again",
                    width, height);
      }
#endif
      if (!resized) {
        ForgetAll();
        ngl_vk_shutdown();
        g_picture_width = width;
        g_picture_height = height;
        g_state = 0;  // started again below
      }
    }
  }
  if (g_state == 0) {
    // [waw-decomp-cod4] round 6: with cod4_native_vulkan, on the window's own device when it can
    // [cod4-r13] at the window's size (PictureSize), not a fixed 1280x720
    const char* from = "";
    PictureSize(&g_picture_width, &g_picture_height, &from);
    if ((NativeVulkanOn() ? StartNglVkForWindow(g_picture_width, g_picture_height)
                          : ngl_vk_init(g_picture_width, g_picture_height)) != 0) {
      REXLOG_WARN("cod4: native side: ngl_vk couldn't start (see its reason on stderr); nothing more is drawn");
      g_state = -1;
      return;
    }
    g_state = 1;
    REXLOG_INFO("cod4: native side: ngl_vk started on {}, a {}x{} picture ({})", ngl_vk_device_name(),
                g_picture_width, g_picture_height, from);
  }
  const auto setup_start = std::chrono::steady_clock::now();
  // between frames, on the drawing thread: forgotten when ngl_vk ran out of room, or before a frame could
  // [waw-decomp-cod4] 2026-11-11 round 6: with cod4_native_vulkan at three quarters, and no new meshes past half
  // (g_mesh_room_tight); the check alone forgets at half, as before
  uint32_t corners_used = 0, corner_room = 0;
  ngl_vk_room(nullptr, nullptr, &corners_used, &corner_room);
  // [cod4-r14] 2026-11-24: and when ngl_vk's textures pass three quarters of its room (cod4r14: all 2048 used)
  uint32_t textures_used = 0, texture_room = 0;
  ngl_vk_room(&textures_used, &texture_room, nullptr, nullptr);
  const bool textures_full = texture_room > 0 && textures_used > texture_room / 4 * 3;
  // [acct2-bro] 2026-11-28 iw3fix1128 (A3): and at a new world (NoteWorld), once per level, logged every time
  if (g_world.changed)
    REXLOG_INFO("cod4: native side: frame {}: a new world, \"{}\" at {:08X} (was {}): everything made is forgotten "
                "({} of {} textures in ngl_vk, {} kept here, {} lightmaps, {} of {} mesh corners)", frame, g_world.name,
                g_world.address, g_world.was, textures_used, texture_room, g_textures.size(), g_lightmaps.size(),
                corners_used, corner_room);
  if (g_forget || textures_full || g_world.changed ||
      corners_used > (NativeVulkanOn() ? corner_room / 4 * 3 : corner_room / 2)) {
    g_world.changed = false;  // [acct2-bro] 2026-11-28 iw3fix1128 (A3)
    static int forgets_logged = 0;
    if (NativeVulkanOn() && forgets_logged < 12) {
      ++forgets_logged;
      REXLOG_INFO("cod4: native side: frame {}: everything forgotten: {}; {} of {} textures in ngl_vk, {} of {} mesh "
                  "corners; [r16] {} kept here, {} made new and {} made again since the last forget, {} skies, {} lightmaps", frame,
                  g_forget ? "something found no room" : textures_full ? "the textures past three quarters" : "the corners past three quarters",
                  textures_used, texture_room, corners_used, corner_room, g_textures.size(), g_textures_new,
                  g_textures_remade, g_skies.size(), g_lightmaps.size());
    }
    ForgetAll();
    g_textures_new = g_textures_remade = 0;
    ++g_native_cost.forgets;
    corners_used = 0;
  }
  g_mesh_room_tight = NativeVulkanOn() && corners_used > corner_room / 2;
  // mode 0 the picture; with cod4_debug_native_side_variants the light's modes 2 to 5 too (LightmapFor, SetMeshes).
  // [waw-decomp-cod4] 2026-11-11 09:55: every picture then goes through the film pass and the display's gamma ramp
  // as the game's does (ShownColors, FilmFrom); m1 is mode 0 before both, m7 mode 0 through the ramp alone; 10:10: m6
  // is mode 0 without the static models. Round 6: on the saved frames only.
  const int modes = saved && REXCVAR_GET(cod4_debug_native_side_variants) && !kept.meshes.empty() ? 7 : 1;
  uint8_t shown[3][256];
  float gamma = 0.0f;
  const int ramp = ShownColors(base, kept.device, shown, gamma);
  Film film{};
  std::string film_settings;
  const bool film_on = FilmFrom(base, kept.film_view, film, film_settings);
  auto through_ramp = [&shown](std::vector<uint8_t>& rgba) {
    for (size_t i = 0; i + 3 < rgba.size(); i += 4)
      for (int channel = 0; channel < 3; ++channel) rgba[i + channel] = shown[channel][rgba[i + channel]];
  };
  if (saved) {  // [waw-decomp-cod4] round 6: saved frames only
    std::string constants;  // the source's code constants 43 to 48 as read, to check the film's index by
    for (uint32_t index = 43; index <= 48 && IsGuestData(kept.source); ++index) {
      char entry[96];
      const uint32_t at = kept.source + kSourceCodeConstants + 16u * index;
      std::snprintf(entry, sizeof entry, " %u: %.4f %.4f %.4f %.4f;", index, LoadF32(base, at), LoadF32(base, at + 4u),
                    LoadF32(base, at + 8u), LoadF32(base, at + 12u));
      constants += entry;
    }
    REXLOG_INFO("cod4: native side: frame {}: after the scene: gamma ramp {} (r_gamma {:.3f}; red 8 / 40 / 104 / 152 "
                "/ 216 -> {} / {} / {} / {} / {}), film pass {}; source {:08X} code constants{}", frame,
                ramp == 2   ? "from the device"
                : ramp == 3 ? "from the device (PWL form)"
                : ramp == 1 ? "made from r_gamma"
                            : "none (plain)",
                gamma,
                int{shown[0][8]}, int{shown[0][40]}, int{shown[0][104]}, int{shown[0][152]}, int{shown[0][216]},
                film_on ? "applied" : "not applied (off, the defaults, or not recognized)", kept.source, constants);
    REXLOG_INFO("cod4: native side: frame {}: the film: {}", frame, film_settings);
  }
  // [waw-decomp-cod4] 2026-11-11 round 6: a picture that goes to the window on the GPU is read back only when it is
  // also saved
  const bool on_gpu = NativeVulkanOn() && PictureOnGpu();
  if (on_gpu) ngl_vk_set_readback(saved ? 1 : 0);
  // [cod4-r8] 2026-11-24: the 2D over the 3D (SideTess), in the order the game drew it, on the 2D's own screen size;
  // a draw's texture as the world's are made (TextureFor), blended as its state word 0 says (AlphaOf)
  std::vector<ngl_vk_vertex> quads;
  float screen_width = static_cast<float>(kPictureWidth), screen_height = static_cast<float>(kPictureHeight);
  if (REXCVAR_GET(cod4_native_2d) && !kept.draws_2d.empty()) {
    // [cod4-r17] the screen is the viewports' whole extent (one view: its own size, as before)
    float extent_w = 0, extent_h = 0;
    for (const Draw2D& d : kept.draws_2d) {
      extent_w = std::max(extent_w, d.view[0] + d.view[2]);
      extent_h = std::max(extent_h, d.view[1] + d.view[3]);
    }
    if (g_split_own) {  // [split-detail] 2026-12-22: also while the other players' views are still to come
      const f2::DrawSizes game = f2::DrawSizesNow();
      extent_w = std::max(extent_w, float(game.screen_width));
      extent_h = std::max(extent_h, float(game.screen_height));
    }
    if (extent_w > 0 && extent_h > 0) {
      screen_width = extent_w;
      screen_height = extent_h;
    }
    quads.reserve(kept.corners_2d.size());
    for (const Draw2D& d : kept.draws_2d) {
      const uint32_t texture = TextureFor(base, d.texture);
      const uint32_t alpha = AlphaOf(d.state0);
      float textured = texture == 0 ? 0.0f : alpha == NGL_VK_ALPHA_OPAQUE ? 1.0f : 2.0f;
      if (texture != 0 && alpha == NGL_VK_ALPHA_BLEND && ((d.state0 >> 4) & 0xFu) == 2) textured += NGL_VK_QUAD_ADD;
      const float x0 = d.view[0], y0 = d.view[1], x1 = x0 + d.view[2], y1 = y0 + d.view[3];
      const bool whole = x0 <= 0 && y0 <= 0 && x1 >= screen_width && y1 >= screen_height;
      for (uint32_t i = d.first; i + 2 < d.first + d.count && i + 2 < kept.corners_2d.size(); i += 3) {
        if (whole) {  // one view: as before, the corners as they are
          for (uint32_t k = 0; k < 3; ++k) {
            const Corner2D& c = kept.corners_2d[i + k];
            quads.push_back(ngl_vk_vertex{c.x, c.y, c.u, c.v, c.color, textured, texture});
          }
          continue;
        }
        std::vector<split2d::V> poly;
        for (uint32_t k = 0; k < 3; ++k) poly.push_back(split2d::FromCorner(kept.corners_2d[i + k], x0, y0));
        poly = split2d::Clip(poly, 0, x0, 1.0f);
        if (poly.size() >= 3) poly = split2d::Clip(poly, 0, x1, -1.0f);
        if (poly.size() >= 3) poly = split2d::Clip(poly, 1, y0, 1.0f);
        if (poly.size() >= 3) poly = split2d::Clip(poly, 1, y1, -1.0f);
        for (size_t k = 1; k + 1 < poly.size(); ++k) {
          for (const split2d::V* r : {&poly[0], &poly[k], &poly[k + 1]}) {
            quads.push_back(ngl_vk_vertex{r->x, r->y, r->u, r->v, split2d::ColorOf(*r), textured, texture});
          }
        }
      }
    }
  }
  Job job;
  job.frame = frame;
  for (int mode = 0; mode < modes; ++mode) {
    if (mode == 1) continue;  // m1 is mode 0's picture before the film and the ramp (below)
    std::string summary;
    SetMeshes(base, frame, kept, mode, summary);
    if (mode == 0) g_native_cost.setup_ms += MillisecondsSince(setup_start);
    // [cod4-r7] 2026-11-24: the film pass on the GPU (COD4-NATIVE.md round 4 (4)): IW3 draws it over the whole 3D
    // picture, the gun included, so no depth is kept (keep_depth 0). ngl_vk applies it only in a frame with meshes;
    // the picture read back then has it, so the CPU's ApplyFilm is skipped for it (below)
    const bool film_on_gpu = film_on && mode == 0 && on_gpu && !kept.meshes.empty();
    // [waw-decomp] 2026-12-08 stale C4-1: in split screen each part's own film inside its rectangle
    // (cod4_native_film_per_part; ngl_vk_set_post_view), a part with none left as drawn
    bool per_part = false;
#if defined(NGL_VK_POST_VIEWS)
    if (g_split_own && mode == 0 && on_gpu && !kept.meshes.empty() && REXCVAR_GET(cod4_native_film_per_part)) {
      per_part = true;
      int view = 0;
      const split_screen::ViewPlaces places = PlacesOfViews(kept.meshes);  // [split-detail]
      auto give = [&view, &places](const std::array<int32_t, 4>& p, bool on, const Film& pf) {
        if (!on || view >= NGL_VK_POST_VIEWS) return;
        ngl_vk_set_post_view(view++, places.Fractions(p).data());
        ngl_vk_set_film_tweak(pf.bias, pf.base, pf.delta, 0.0f);
      };
      give(g_split_own_part, film_on, film);
      for (const SplitFilm& other : g_split_films) give(other.part, other.on, other.film);
      ngl_vk_set_post_view(-1, nullptr);
      g_split_film_parts += static_cast<uint64_t>(view);
    }
#endif
    if (film_on_gpu && !per_part) ngl_vk_set_film_tweak(film.bias, film.base, film.delta, 0.0f);
    const auto draw_start = std::chrono::steady_clock::now();
    const ngl_vk_vertex none{};
    if (quads.size() > kMax2DCorners) quads.resize(kMax2DCorners);
    int drawn = ngl_vk_draw_quads(quads.empty() ? &none : quads.data(), static_cast<uint32_t>(quads.size()),
                                  screen_width, screen_height, nullptr, 0, 0, 0);
    // [cod4-r8b] 2026-11-24: round 8 lost the whole picture at frame 444 when the 2D's draw failed; now the 2D is
    // dropped for that frame (logged with its sizes) and the 3D drawn alone, and only a failure without 2D stops
    if (drawn != 0 && !quads.empty()) {
      if (g_2d_failures++ < 8)
        REXLOG_WARN("cod4: native side: frame {}: the 2D failed to draw ({} corners, {} draws, screen {}x{}); drawn "
                    "without it", frame, quads.size(), kept.draws_2d.size(), screen_width, screen_height);
      quads.clear();
      drawn = ngl_vk_draw_quads(&none, 0, static_cast<float>(kPictureWidth), static_cast<float>(kPictureHeight),
                                nullptr, 0, 0, 0);
    }
    if (drawn != 0) {
      REXLOG_WARN("cod4: native side: drawing frame {} failed; nothing more is drawn", frame);
      g_state = -1;
      return;
    }
    // [waw-decomp-cod4] 2026-11-11 round 6: with cod4_native_vulkan this picture is the game's: to the window on the
    // GPU through the gamma ramp (ngl_vk_output takes one table per channel, so the film pass, which mixes the
    // channels, isn't applied there yet: COD4-NATIVE.md round 4's ngl_vk_set_film_tweak), or through the CPU with the
    // film applied first (below)
    if (mode == 0 && on_gpu) {
      ShowOnGpu(shown, g_picture_width, g_picture_height);  // [cod4-r16] the window's picture follows the target
      g_native_cost.draw_ms += MillisecondsSince(draw_start);
      if (!saved) break;
    }
    uint32_t out_width = 0, out_height = 0;
    const uint8_t* pixels = static_cast<const uint8_t*>(ngl_vk_target_pixels(&out_width, &out_height));
    if (!pixels || !out_width || !out_height) {
      REXLOG_WARN("cod4: native side: frame {}: ngl_vk gave no picture back", frame);
      return;
    }
    std::vector<uint8_t> picture(pixels, pixels + size_t(out_width) * out_height * 4);
    if (mode == 0) {
      job.width = out_width;
      job.height = out_height;
      job.summary = summary;
      if (modes > 1) job.variants.push_back(picture);  // m1: before the film and the ramp
    }
    if (film_on && !film_on_gpu) ApplyFilm(film, picture);
    if (mode == 0 && NativeVulkanOn() && !on_gpu) {  // round 6: through the CPU, the ramp applied on the way
      ShowPixels(picture.data(), out_width, out_height, shown);
      g_native_cost.draw_ms += MillisecondsSince(draw_start);
      if (!saved) break;
    }
    through_ramp(picture);
    if (mode == 0) {
      job.rgba = std::move(picture);
    } else {
      job.variants.push_back(std::move(picture));
    }
  }
  // [waw-decomp-cod4] 2026-11-11 round 6: what the native picture cost, a line every 600 frames drawn
  g_native_cost.draws += kept.meshes.size();
  {  // [cod4-r8] 2026-11-24: the 2D, a line every 600 frames drawn (with the cost's) and at its first frame
    static uint64_t corners_2d = 0, draws_2d = 0, frames_2d = 0;
    static bool first_logged = false;
    corners_2d += quads.size();
    draws_2d += kept.draws_2d.size();
    if (!kept.draws_2d.empty()) ++frames_2d;
    if (NativeVulkanOn() && !first_logged && !quads.empty()) {
      first_logged = true;
      REXLOG_INFO("cod4: native 2D: frame {}: the first 2D drawn natively: {} draws, {} corners on a {:.0f}x{:.0f} "
                  "screen", frame, kept.draws_2d.size(), quads.size(), screen_width, screen_height);
    }
    if (NativeVulkanOn() && g_native_cost.frames + 1 == 600) {
      REXLOG_INFO("cod4: native 2D: frame {}: over the last 600 frames {} had 2D; on average {:.1f} draws, {:.0f} "
                  "corners", frame, frames_2d, static_cast<double>(draws_2d) / 600.0,
                  static_cast<double>(corners_2d) / 600.0);
      corners_2d = draws_2d = frames_2d = 0;
    }
  }
  if (NativeVulkanOn() && ++g_native_cost.frames == 600) {
    const NativeCost& c = g_native_cost;
    REXLOG_INFO("cod4: native Vulkan: frame {}: over the last 600 frames {} times everything was forgotten; on average "
                "{:.0f} 3D draws, their set-up {:.1f} ms, the drawing and the hand-over {:.1f} ms; {} meshes made, {} "
                "draws from this frame's corners (the room past half)", frame, c.forgets,
                static_cast<double>(c.draws) / 600.0, c.setup_ms / 600.0, c.draw_ms / 600.0, c.made,
                c.frame_corner_draws);
    g_native_cost = NativeCost{};
  }
  if (!saved) return;  // round 6: drawn for the window alone
  if (modes > 1 && !job.variants.empty()) {  // m7: mode 0 through the ramp alone
    std::vector<uint8_t> ramp_only = job.variants.front();
    through_ramp(ramp_only);
    job.variants.push_back(std::move(ramp_only));
  }
  HandOver(std::move(job));
}
#endif  // COD4_NGL_VK

// What the kept frame held, in one line.
void LogFrame(const uint8_t* base, uint64_t frame, const Frame& kept) {
  std::string kinds;
  for (const auto& [kind, count] : kept.kinds) {
    char entry[64];
    std::snprintf(entry, sizeof entry, " %u/%u:%u(%u)", kind.first, kind.second, count.first, count.second);
    kinds += entry;
  }
  REXLOG_INFO("cod4: native side: frame {} kept: {} indexed draws, {} world draws kept ({} of them static models', {} "
              "placed by their instance); left out: {} without a state, {} lit of other kinds, {} misread, {} without "
              "the matrix, {} past the room; by surface type/technique type:draws(triangles):{}", frame, kept.seen,
              kept.meshes.size(), kept.model_draws, kept.model_placed, kept.no_state, kept.not_world, kept.misread,
              kept.no_matrix, kept.dropped, kinds);
  {  // [cod4-r7] 2026-11-24
    std::string kept_kinds, misread_kinds;
    for (const auto& [kind, count] : kept.r7_kept) kept_kinds += " " + std::to_string(kind) + ":" + std::to_string(count);
    for (const auto& [kind, count] : kept.r7_misread) {
      char entry[64];
      std::snprintf(entry, sizeof entry, " %u/stride %u/declaration %u:%u", std::get<0>(kind), std::get<1>(kind),
                    std::get<2>(kind), count);
      misread_kinds += entry;
    }
    REXLOG_INFO("cod4: native side: frame {}: brush models, models and skinned models kept (surface type:draws):{}; "
                "left out as misread (surface type/stride/vertex declaration type:draws):{}", frame,
                kept_kinds.empty() ? " none" : kept_kinds, misread_kinds.empty() ? " none" : misread_kinds);
  }
  {  // [cod4-r8] 2026-11-24: the 2D (SideTess)
    std::string tess, viewports, materials;
    for (const auto& [kind, count] : kept.tess_kinds) {
      char entry[48];
      std::snprintf(entry, sizeof entry, " %u/%u:%u", kind.first, kind.second, count);
      tess += entry;
    }
    for (const auto& [viewport, count] : kept.viewports_2d) {
      char entry[64];
      std::snprintf(entry, sizeof entry, " %d,%d %dx%d:%u", viewport[0], viewport[1], viewport[2], viewport[3], count);
      viewports += entry;
    }
    std::vector<std::pair<uint32_t, uint32_t>> by_draws;
    for (const auto& [material, count] : kept.materials_2d) by_draws.push_back({count, material});
    std::sort(by_draws.rbegin(), by_draws.rend());
    for (size_t i = 0; i < by_draws.size() && i < 16; ++i)
      materials += " \"" + NameOf(base, by_draws[i].second) + "\":" + std::to_string(by_draws[i].first);
    REXLOG_INFO("cod4: native 2D: frame {}: {} draws kept, {} corners ({} misread, {} past the room), x {:.1f} to "
                "{:.1f}, y {:.1f} to {:.1f}; tess draws by view mode/technique type:{}; viewports:{}; materials:{}; "
                "state {:08X}", frame, kept.draws_2d.size(), kept.corners_2d.size(), kept.misread_2d, kept.dropped_2d,
                kept.min_x_2d, kept.max_x_2d, kept.min_y_2d, kept.max_y_2d, tess.empty() ? " none" : tess,
                viewports.empty() ? " none" : viewports, materials.empty() ? " none" : materials, kept.tess_state);
  }
  // [cod4-r9] 2026-11-24
  REXLOG_INFO("cod4: native side: frame {}: omni light passes: {} attached to a lit draw, {} with no lit draw found, "
              "{} past two on one draw; the sky: {} draws kept as the cube's box, {} named sky with no cube bound "
              "(drawn as before); 2D left out: {} post-effect copies, {} cinematic quads", frame, kept.omni_attached,
              kept.omni_unmatched, kept.omni_full, kept.sky_kept, kept.sky_no_cube, kept.postfx_2d, kept.cinematic_2d);
  std::string depth_kinds;
  for (const auto& [kind, count] : kept.depth_kinds) {
    char entry[80];
    std::snprintf(entry, sizeof entry, " %u/%d/%.3f-%.3f:%u(%u)", std::get<0>(kind),
                  static_cast<int>(std::get<1>(kind)), std::get<2>(kind) / 1000.0, std::get<3>(kind) / 1000.0,
                  count.first, count.second);
    depth_kinds += entry;
  }
  REXLOG_INFO("cod4: native side: frame {}: by surface type/depth range kind/near-far (state +0x12C, +0x130, "
              "+0x134):draws(triangles):{}", frame, depth_kinds);
  std::string last;
  for (const auto& draw : kept.last_draws)
    last += " \"" + NameOf(base, draw[0]) + "\" " + std::to_string(draw[1]) + "/" + std::to_string(draw[2]) + ";";
  REXLOG_INFO("cod4: native side: frame {}: the last draws (material surface type/technique type):{} the film "
              "material (0x835A0F1C) \"{}\", the plain one (0x835A0F18) \"{}\"; the film's draw: {}", frame, last,
              NameOf(base, LoadU32(base, kFilmMaterialPointer)),
              NameOf(base, LoadU32(base, kPlainPostMaterialPointer)),
              kept.film_draw.empty() ? std::string("not seen at the indexed draw") : kept.film_draw);
  std::string offsets;
  for (uint32_t k = 0; k < 16; ++k) {
    if (const uint32_t n = g_fetch_found[k].load(std::memory_order_relaxed)) {
      char entry[32];
      std::snprintf(entry, sizeof entry, " +0x%X:%u", 4u * k, n);
      offsets += entry;
    }
  }
  REXLOG_INFO("cod4: native side: frame {}: {} matrices taken as rows; textures' fetch constants found at{} (missed "
              "{}), all told", frame, kept.as_rows, offsets.empty() ? std::string(" -") : offsets,
              g_fetch_missed.load(std::memory_order_relaxed));
  // [waw-decomp-cod4] 2026-11-11 round 5: what draws the sky: the first material of each kind, and where the draws
  // without a run's state come from; and how many static models had their light's texture and place
  std::string materials;
  for (const auto& [kind, material] : kept.kind_materials) {
    materials += " " + std::to_string(kind.first) + "/" + std::to_string(kind.second) + " \"" + NameOf(base, material) +
                 "\"";
    // [waw-decomp-cod4] 2026-11-11 round 6: its technique's name, and past the lit range its pass's arguments
    if (const auto t = kept.kind_techniques.find(kind); t != kept.kind_techniques.end())
      materials += " (technique \"" + NameOf(base, t->second) + "\")";
    if (const auto a = kept.kind_arguments.find(kind); a != kept.kind_arguments.end())
      materials += " arguments" + a->second;
    materials += ";";
  }
  std::string callers;
  for (const auto& [caller, count] : kept.no_state_callers) {
    char entry[32];
    std::snprintf(entry, sizeof entry, " %08X x%u", caller, count);
    callers += entry;
  }
  std::string skies;
  for (const auto& [name, seen] : kept.sky_materials)
    skies += " \"" + name + "\" " + std::to_string(seen.first.first) + "/" + std::to_string(seen.first.second) + " x" +
             std::to_string(seen.second) + ";";
  REXLOG_INFO("cod4: native side: frame {}: the first material of each kind (surface type/technique type):{} the "
              "draws without a state come from (return address):{}; {} of {} static model draws with their light's "
              "texture, {} with their place from the command buffer; materials named \"sky\":{}", frame, materials,
              callers.empty() ? std::string(" none") : callers, kept.model_light_found, kept.model_draws,
              kept.model_light_from_packet, skies.empty() ? std::string(" none") : skies);
}

#if defined(COD4_NGL_VK)
// [cod4-r19d] 2026-11-25: split screen's frames (SplitView's comment): each player's latest scene, by its part's
// top-left corner, and the frame it came in. A part not seen for 8 frames is dropped (a player left, or split screen
// ended); a frame that isn't a split-screen player's drops them all.
struct SplitPartKept {
  Frame frame;
  uint64_t at = 0;
  std::array<int32_t, 4> part{};  // [cod4-r19e] its rectangle
  bool film_on = false;  // [waw-decomp] 2026-12-08 stale C4-1: its film, read at its own frame's end (SplitKeep)
  Film film{};
};
std::map<std::pair<int32_t, int32_t>, SplitPartKept> g_split_parts;

// The part a frame's scene is drawn in: its draws' one viewport, when that is a split-screen player's (not the whole 3D
// screen); false for one view, or for a frame whose draws have more than one.
bool SplitPartOf(const Frame& f, std::array<int32_t, 4>& part) {
  const auto only = PlacesOfViews(f.meshes).OnlyPart();
  if (only) part = *only;
  return only.has_value();
}

// What of a joined frame is its own (the first draws and corners), to be kept for the next frames (SplitKeep).
struct SplitOwn {
  bool split = false;
  std::pair<int32_t, int32_t> key{};
  std::array<int32_t, 4> part{};  // [cod4-r19e] its rectangle
  size_t meshes = 0, draws_2d = 0, corners_2d = 0;
};

// Adds the other players' latest scenes (world draws and 2D) to this frame's, so every frame shows every part.
SplitOwn SplitJoin(uint64_t frame, Frame& kept) {
  SplitOwn own;
  std::array<int32_t, 4> part{};
  g_split_films.clear();  // [waw-decomp] 2026-12-08 stale C4-1
  g_split_own = false;
  if (!SplitPartOf(kept, part)) {
    g_split_parts.clear();
    return own;
  }
  g_split_own = true;
  g_split_own_part = part;
  own.split = true;
  own.key = {part[0], part[1]};
  own.part = part;
  own.meshes = kept.meshes.size();
  own.draws_2d = kept.draws_2d.size();
  own.corners_2d = kept.corners_2d.size();
  for (auto it = g_split_parts.begin(); it != g_split_parts.end();) {
    if (frame - it->second.at > 8) {
      it = g_split_parts.erase(it);
      continue;
    }
    if (it->first != own.key) {
      g_split_films.push_back({it->second.part, it->second.film_on, it->second.film});  // stale C4-1
      const Frame& other = it->second.frame;
      kept.meshes.insert(kept.meshes.end(), other.meshes.begin(), other.meshes.end());
      const uint32_t first_corner = static_cast<uint32_t>(kept.corners_2d.size());
      kept.corners_2d.insert(kept.corners_2d.end(), other.corners_2d.begin(), other.corners_2d.end());
      for (Draw2D d : other.draws_2d) {
        d.first += first_corner;
        kept.draws_2d.push_back(d);
      }
      for (const auto& [viewport, count] : other.viewports_3d) kept.viewports_3d[viewport] += count;
    }
    ++it;
  }
  // [cod4-r19d] run cod4r26: player 1's part had 9 to 1686 draws in the kept frames against about 2500 a frame in
  // cod4r25. Sixteen frames in a row from the first with 200 draws of its own: its part, its own draws, the joined.
  static uint64_t joins_from = 0;
  if (joins_from == 0 && own.meshes >= 200) joins_from = frame;
  if (joins_from != 0 && frame < joins_from + 16)
    REXLOG_INFO("cod4: native split join: frame {}: part {},{}: {} draws of its own, {} joined, {} parts kept", frame,
                own.key.first, own.key.second, own.meshes, kept.meshes.size(), g_split_parts.size());
  return own;
}

// Keeps this frame's own scene (moved out of the joined frame, which is dropped after it is drawn) as its part's.
void SplitKeep(const uint8_t* base, uint64_t frame, Frame& kept, const SplitOwn& own) {
  if (!own.split) return;
  // [cod4-r19e] a player joining or leaving changes the layout (2 halves, a half and two quarters, 4 quarters): a
  // kept part this one overlaps is another layout's, dropped now rather than drawn over this one until it ages out
  for (auto it = g_split_parts.begin(); it != g_split_parts.end();) {
    const std::array<int32_t, 4>& o = it->second.part;
    const bool overlaps = o[0] < own.part[0] + own.part[2] && own.part[0] < o[0] + o[2] &&
                          o[1] < own.part[1] + own.part[3] && own.part[1] < o[1] + o[3];
    it = it->first != own.key && overlaps ? g_split_parts.erase(it) : std::next(it);
  }
  SplitPartKept& slot = g_split_parts[own.key];
  slot.part = own.part;
  slot.at = frame;
  {  // [waw-decomp] 2026-12-08 stale C4-1: this part's film now, from this frame's own view (not at a later frame)
    std::string settings;
    slot.film_on = FilmFrom(base, kept.film_view, slot.film, settings);
  }
  Frame& f = slot.frame;
  f.meshes.assign(std::make_move_iterator(kept.meshes.begin()),
                  std::make_move_iterator(kept.meshes.begin() + static_cast<std::ptrdiff_t>(own.meshes)));
  f.corners_2d.assign(kept.corners_2d.begin(), kept.corners_2d.begin() + static_cast<std::ptrdiff_t>(own.corners_2d));
  f.draws_2d.assign(kept.draws_2d.begin(), kept.draws_2d.begin() + static_cast<std::ptrdiff_t>(own.draws_2d));
  f.viewports_3d.clear();
  for (MeshDraw& m : f.meshes) {
    ++f.viewports_3d[m.viewport];
    if (m.model && !m.light_kept) {  // [cod4-r19e] the light as at this part's own frame's end
      m.light_found = ModelLightTexels(base, m, m.light_texels);
      m.light_kept = true;
    }
  }
}
#endif

// The kept frame's end, on the back end's render thread.
void FrameEnd(const uint8_t* base) {
  const uint64_t frame = g_frames.fetch_add(1, std::memory_order_relaxed) + 1;
#if defined(COD4_NGL_VK)
  NoteWorld(base);  // [acct2-bro] 2026-11-28 iw3fix1128 (A3): every frame's end
#endif
  if (!DrawnFrame(frame)) return;  // [waw-decomp-cod4] round 6: or every frame (cod4_native_vulkan)
  Frame kept;
  {
    std::lock_guard lock(g_frame_mutex);
    std::swap(kept, g_frame);
    g_frame.Clear();
  }
  if (SavedFrame(frame)) LogFrame(base, frame, kept);  // [waw-decomp-cod4] round 6: saved frames only
#if defined(COD4_NGL_VK)
  const SplitOwn own = SplitJoin(frame, kept);  // [cod4-r19d] split screen: every player's part in every frame
  DrawFrame(base, frame, kept);
  SplitKeep(base, frame, kept, own);
  if (NativeVulkanOn() && frame % kKeepEvery == 0) {  // [acct2-bro] 2026-11-28 iw3fix1128 b2 (D1): GameDepthState
    const DecalCensus& e = g_decals;
    REXLOG_INFO("cod4: native Vulkan: frame {}: iw3fix depth: polygon offset 0/1/2/3 in {} {} {} {} draws; moved {} "
                "(at most {:.2e}): to decals {}, to alpha decals {}, kept opaque {}, kept on another blend {}; not "
                "moved (z not turned or no dvars) {}; opaque without depth write and no offset {}; no depth test {} "
                "({} given z 0), ALWAYS {} ({} given z 0), LESS {}, EQUAL {}; stencil {}", frame, e.by_offset[0],
                e.by_offset[1], e.by_offset[2], e.by_offset[3], e.moved, e.most_move, e.to_decal, e.to_decal_alpha,
                e.kept_opaque, e.kept_blend, e.unplaced, e.opaque_no_write, e.no_test, e.no_test_honored, e.always,
                e.always_honored, e.less, e.equal, e.stencil);
    g_decals = DecalCensus{};
    if (REXCVAR_GET(cod4_native_film_per_part))  // [waw-decomp] 2026-12-08 stale C4-1: the A/B's count
      REXLOG_INFO("cod4: native Vulkan: frame {}: film per part: {} parts given their own film so far ({} parts kept "
                  "now)", frame, g_split_film_parts, g_split_parts.size());
  }
#else
  (void)base;
  if (frame == kKeepEvery && SavedFrame(frame))
    REXLOG_INFO("cod4: native side: this build has no ngl_vk (Vulkan headers or glslc missing): counts only");
#endif
}

}  // namespace

// [waw-decomp-cod4] 2026-11-11 round 6: or the native picture is the game's (cod4_native_vulkan)
bool SideOn() { return REXCVAR_GET(cod4_debug_native_side) || NativeVulkanOn(); }

void AttachOmni(const uint8_t* base, uint32_t state, uint32_t source, uint32_t base_vertex, uint32_t first_index,
                uint32_t index_count, Frame& f) {
  const uint32_t vertex_buffer = LoadU32(base, state + kStateStream0 + 4u);
  if (!IsGuestData(vertex_buffer)) {
    ++f.omni_unmatched;
    return;
  }
  const uint32_t vertices =
      (LoadU32(base, vertex_buffer + kBufferData) & 0x1FFFFFFCu) + LoadU32(base, state + kStateStream0 + 8u);
  const uint32_t at = source + kSourceCodeConstants;
  const float inverse_radius = LoadF32(base, at + 16u * kCodeConstantLightPosition + 12u);
  if (!(inverse_radius > 0.0f) || !std::isfinite(inverse_radius)) {
    ++f.omni_unmatched;
    return;
  }
  // the lit draws of this frame, newest first (the light pass follows its surface's lit draw)
  const size_t stop = f.meshes.size() > 256 ? f.meshes.size() - 256 : 0;
  for (size_t i = f.meshes.size(); i-- > stop;) {
    MeshDraw& m = f.meshes[i];
    if (m.vertices != vertices || m.first_index != first_index || m.index_count != index_count ||
        m.base_vertex != base_vertex)
      continue;
    if (m.omni_count >= 2) {
      ++f.omni_full;
      return;
    }
    float* light = m.omni[m.omni_count++];
    for (int k = 0; k < 3; ++k) {
      light[k] = LoadF32(base, at + 16u * kCodeConstantLightPosition + 4u * k);
      light[4 + k] = LoadF32(base, at + 16u * kCodeConstantLightDiffuse + 4u * k);
    }
    light[3] = inverse_radius;
    light[7] = 0.0f;
    ++f.omni_attached;
    return;
  }
  ++f.omni_unmatched;
}

void SideDraw(const uint8_t* base, uint32_t context, uint32_t surface_type, uint32_t device, uint32_t caller,
              uint32_t base_vertex, uint32_t first_index, uint32_t index_count) {
  if (!SideOn()) return;
  const uint64_t next = g_frames.load(std::memory_order_relaxed) + 1;
  if (!DrawnFrame(next)) return;  // [waw-decomp-cod4] round 6: or every frame (cod4_native_vulkan)
  std::lock_guard lock(g_frame_mutex);
  Frame& f = g_frame;
  f.quiet = !SavedFrame(next);  // round 6: no samples logged for a frame drawn for the window alone
  ++f.seen;
  if (!IsGuestData(context) || !IsGuestData(device)) {
    ++f.no_state;
    return;
  }
  const uint32_t source = LoadU32(base, context), state = LoadU32(base, context + 4u);
  // the run's state must be the one this draw goes through (a draw outside the draw lists, the 2D's, comes after
  // the last run's context has gone)
  if (!IsGuestData(source) || !IsGuestData(state) || LoadU32(base, state + kStateDevice) != device) {
    ++f.no_state;
    // [waw-decomp-cod4] 2026-11-11 round 5: where they come from (the sky may be one of them: LogFrame)
    if (f.no_state_callers.size() < 8 || f.no_state_callers.count(caller)) ++f.no_state_callers[caller];
    return;
  }
  const uint32_t technique_type = LoadU32(base, state + kStateTechniqueType);
  auto& kind = f.kinds[{surface_type, technique_type}];
  ++kind.first;
  kind.second += index_count / 3;
  if (kind.first == 1) f.kind_materials[{surface_type, technique_type}] = LoadU32(base, state + kStateMaterial);
  // [waw-decomp-cod4] 2026-11-11 round 6: the technique, and past the lit range its pass's arguments (saved frames)
  if (kind.first == 1 && !f.quiet) {
    f.kind_techniques[{surface_type, technique_type}] = LoadU32(base, state + kStateTechnique);
    const uint32_t pass = LoadU32(base, state + kStatePass);
    if (technique_type > kLastLitTechnique && technique_type <= 16 && IsGuestData(pass)) {
      const uint32_t count = uint32_t(LoadU8(base, pass + kPassArgumentCounts)) +
                             LoadU8(base, pass + kPassArgumentCounts + 1u) +
                             LoadU8(base, pass + kPassArgumentCounts + 2u);
      const uint32_t arguments = LoadU32(base, pass + kPassArguments);
      std::string text;
      for (uint32_t i = 0; i < count && i < 16 && IsGuestData(arguments); ++i) {
        char entry[48];
        std::snprintf(entry, sizeof entry, " %u:%u:%08X", LoadU16(base, arguments + 8u * i),
                      LoadU16(base, arguments + 8u * i + 2u), LoadU32(base, arguments + 8u * i + 4u));
        text += entry;
      }
      f.kind_arguments[{surface_type, technique_type}] = text;
    }
  }
  const int depth_near = static_cast<int>(std::lround(LoadF32(base, state + kStateDepthNear) * 1000.0f));
  const int depth_far = static_cast<int>(std::lround(LoadF32(base, state + kStateDepthFar) * 1000.0f));
  auto& depth_kind = f.depth_kinds[{surface_type, LoadU32(base, state + kStateDepthRange), depth_near, depth_far}];
  ++depth_kind.first;
  depth_kind.second += index_count / 3;
  f.source = source;
  f.device = device;
  // 10:40: the view while it is drawn (run cod4side19 found the back end with no view at the frame's end, where
  // FilmFrom first looked); 12:00: not in cod4mp yet (kBackEndDataPointer 0)
  if (f.film_view == 0 && kBackEndDataPointer != 0) {
    const uint32_t back_end = LoadU32(base, kBackEndDataPointer);
    if (IsGuestData(back_end) && LoadU32(base, back_end + kBackEndViewCount) != 0)
      f.film_view = LoadU32(base, back_end + kBackEndViews);
  }
  const uint32_t material = LoadU32(base, state + kStateMaterial);
  bool sky_named = false;  // [cod4-r9] 2026-11-24: drawn as the cube's box when it has a cube bound (below)
  if (const std::string name = NameOf(base, material); name.find("sky") != std::string::npos) {
    auto& sky = f.sky_materials[name];
    sky.first = {surface_type, technique_type};
    ++sky.second;
    sky_named = name.rfind("sky", 0) == 0 || name.find("/sky") != std::string::npos;
  }
  f.last_draws.push_back({material, surface_type, technique_type});
  if (f.last_draws.size() > 8) f.last_draws.pop_front();
  if (f.film_draw.empty() && material != 0 &&
      (material == LoadU32(base, kFilmMaterialPointer) || material == LoadU32(base, kPlainPostMaterialPointer))) {
    // the film pass's arguments, and for each pixel code constant (type 5) the registers' values as set now
    const uint32_t pass = LoadU32(base, state + kStatePass);
    const uint32_t count = IsGuestData(pass) ? uint32_t(LoadU8(base, pass + kPassArgumentCounts)) +
                                                   LoadU8(base, pass + kPassArgumentCounts + 1u) +
                                                   LoadU8(base, pass + kPassArgumentCounts + 2u)
                                             : 0u;
    const uint32_t arguments = IsGuestData(pass) ? LoadU32(base, pass + kPassArguments) : 0u;
    std::string text = "\"" + NameOf(base, material) + "\" arguments";
    for (uint32_t i = 0; i < count && i < 16 && IsGuestData(arguments); ++i) {
      const uint32_t type = LoadU16(base, arguments + 8u * i), destination = LoadU16(base, arguments + 8u * i + 2u);
      const uint32_t value = LoadU32(base, arguments + 8u * i + 4u);
      char entry[160];
      std::snprintf(entry, sizeof entry, " %u:%u:%08X", type, destination, value);
      text += entry;
      if (type == 5) {
        const uint32_t rows = std::min<uint32_t>(value & 0xFFu, 4u);
        for (uint32_t r = 0; r < rows && destination + r < 256; ++r) {
          const uint32_t at = device + kDevicePixelConstants + 16u * (destination + r);
          std::snprintf(entry, sizeof entry, " [c%u %.4f %.4f %.4f %.4f]", destination + r, LoadF32(base, at),
                        LoadF32(base, at + 4u), LoadF32(base, at + 8u), LoadF32(base, at + 12u));
          text += entry;
        }
      }
    }
    f.film_draw = text;
  }
  // [cod4-r9] 2026-11-24: an omni light pass draws the same triangles as a lit draw kept just before it; its light goes
  // on that draw (at most two: ngl_vk's point_light)
  if (technique_type == kLightOmniTechnique && REXCVAR_GET(cod4_native_omni)) {
    AttachOmni(base, state, source, base_vertex, first_index, index_count, f);
    return;
  }
  if (technique_type < kFirstLitTechnique || technique_type > kLastLitTechnique) return;
  // the world's lit surfaces come through its tess function (run cod4side4: none of them from 0x8210C468, the
  // world's draw of its own index buffer, which draws the shadow maps and the depth prepass), with the world's
  // 44-byte corners (KeepWorldDraw checks the stride)
  (void)caller;
  // [waw-decomp-cod4] 2026-11-11 round 6: and always in the game's own native picture (cod4_native_vulkan)
  const bool static_model = surface_type == kStaticModelSurfaces &&
                            (REXCVAR_GET(cod4_debug_native_side_models) || NativeVulkanOn());
  // [cod4-r7] 2026-11-24: the brush models, the models and the skinned models, with the native display mode on;
  // as models when their corners are 32 bytes, else as the world's
  const bool other_kind = surface_type >= kBrushModelSurfaces && surface_type <= kSkinnedModelSurfaces &&
                          NativeVulkanOn() &&
                          (REXCVAR_GET(cod4_debug_native_kinds) & (1 << (surface_type - kBrushModelSurfaces))) != 0;
  if (other_kind) {
    const bool as_model = LoadU32(base, state + kStateStream0) == kModelStride;
    KeepWorldDraw(base, state, source, device, base_vertex, first_index, index_count, technique_type, f, as_model,
                  surface_type);
    return;
  }
  if (surface_type != kWorldSurfaces && !static_model) {
    ++f.not_world;
    return;
  }
  const size_t kept_before = f.meshes.size();
  KeepWorldDraw(base, state, source, device, base_vertex, first_index, index_count, technique_type, f, static_model,
                surface_type);
  // [cod4-r9] 2026-11-24: the sky (a world surface whose material is named sky): kept with its view-projection and
  // the cube the device has bound for it, and drawn as the box of the cube's faces (SetMeshes)
  if (sky_named && surface_type == kWorldSurfaces && REXCVAR_GET(cod4_native_sky) && f.meshes.size() > kept_before) {
#if defined(COD4_NGL_VK)
    MeshDraw& m = f.meshes.back();
    m.cube = FindSkyCube(base, state, device, m.color);
    if (m.cube.texture != 0) {
      m.sky = true;
      ++f.sky_kept;
    } else {
      ++f.sky_no_cube;
    }
#endif
  }
}

// [cod4-r8] 2026-11-24: the 2D. At the tess's pass draw (0x8210B678; cod4mp 0x82142BB0): `state` the command
// buffer's state (r3), `counts` its {vertex count, triangle count} (r4). Each draw in the 2D view or the identity view
// is kept, its triangles laid out as corners in screen pixels; every other tess draw is only counted.
void SideTess(const uint8_t* base, uint32_t state, uint32_t counts) {
  if (!SideOn() || !REXCVAR_GET(cod4_native_2d)) return;
  const uint64_t next = g_frames.load(std::memory_order_relaxed) + 1;
  if (!DrawnFrame(next)) return;
  if (!IsGuestData(state) || !IsGuestData(counts)) return;
  std::lock_guard lock(g_frame_mutex);
  Frame& f = g_frame;
  f.quiet = !SavedFrame(next);
  const uint32_t technique_type = LoadU32(base, state + kStateTechniqueType);
  const uint32_t view_mode = LoadU32(base, kViewModeAddress);
  ++f.tess_kinds[{view_mode, technique_type}];
  f.tess_state = state;
  if (view_mode != kViewMode2D && view_mode != kViewModeIdentity) return;
  const uint32_t vertex_count = LoadU32(base, counts), triangle_count = LoadU32(base, counts + 4u);
  const uint32_t vertices = LoadU32(base, state + kStateTessVertices);
  const uint32_t indices = LoadU32(base, state + kStateTessIndices);
  if (vertex_count == 0 || vertex_count > kTessMaxVertices || triangle_count == 0 ||
      3u * triangle_count > kTessMaxIndices || !IsGuestData(vertices) || !IsGuestData(indices)) {
    ++f.misread_2d;
    return;
  }
  if (f.corners_2d.size() + 3u * triangle_count > kMax2DCorners) {
    ++f.dropped_2d;
    return;
  }
  std::array<int32_t, 4> viewport{};
  for (uint32_t k = 0; k < 4; ++k) viewport[k] = static_cast<int32_t>(LoadU32(base, state + kStateViewport + 4u * k));
  ++f.viewports_2d[viewport];
  const float width = viewport[2] >= 64 && viewport[2] <= 8192 ? static_cast<float>(viewport[2]) : float(kPictureWidth);
  const float height =
      viewport[3] >= 64 && viewport[3] <= 8192 ? static_cast<float>(viewport[3]) : float(kPictureHeight);
  const uint32_t material = LoadU32(base, state + kStateMaterial);
  // [cod4-r10] 2026-11-24 "postfx*" draws a full-screen copy of the scene the GPU emulation drew, which is black
  // when the native renderer draws the scene instead, and "cinematic*" draws the video's full-screen quad, which
  // holds the white texture when no video plays. Either one, drawn opaque over the native 3D, hid the whole scene.
  if (IsGuestData(material)) {
    const std::string name = NameOf(base, material);
    if (name.rfind("postfx", 0) == 0) {
      ++f.postfx_2d;
      return;
    }
    if (name.rfind("cinematic", 0) == 0) {
      ++f.cinematic_2d;
      return;
    }
  }
  Draw2D d;
  d.material = material;
  d.first = static_cast<uint32_t>(f.corners_2d.size());
  const bool view_ok = viewport[0] >= 0 && viewport[1] >= 0 && viewport[0] <= 8192 && viewport[1] <= 8192;
  d.view[0] = view_ok ? static_cast<float>(viewport[0]) : 0.0f;
  d.view[1] = view_ok ? static_cast<float>(viewport[1]) : 0.0f;
  d.view[2] = width;
  d.view[3] = height;
  if (IsGuestData(material) && technique_type < 0x20u) {
    const uint32_t entry = LoadU8(base, material + kMaterialStateEntries + technique_type);
    const uint32_t state_table = LoadU32(base, material + kMaterialStateTable);
    if (entry != 0xFFu && IsGuestData(state_table)) d.state0 = LoadU32(base, state_table + 8u * entry);
  }
  const uint32_t device = LoadU32(base, state + kStateDevice);
  if (IsGuestData(device)) d.texture = DeviceTexture(base, device, 0);
  const bool identity = view_mode == kViewModeIdentity;
  for (uint32_t i = 0; i < 3u * triangle_count; ++i) {
    const uint32_t index = LoadU16(base, indices + 2u * i);
    if (index >= vertex_count) {
      f.corners_2d.resize(d.first);
      ++f.misread_2d;
      return;
    }
    const uint32_t at = vertices + kTessCornerBytes * index;
    Corner2D c;
    c.x = LoadF32(base, at);
    c.y = LoadF32(base, at + 4u);
    if (identity) {  // -1..1 across the viewport, y up
      c.x = (c.x + 1.0f) * 0.5f * width;
      c.y = (1.0f - c.y) * 0.5f * height;
    }
    c.color = LoadU32(base, at + 0x10u);
    c.u = LoadF32(base, at + 0x14u);
    c.v = LoadF32(base, at + 0x18u);
    if (f.corners_2d.empty()) {
      f.min_x_2d = f.max_x_2d = c.x;
      f.min_y_2d = f.max_y_2d = c.y;
    }
    f.min_x_2d = std::min(f.min_x_2d, c.x);
    f.max_x_2d = std::max(f.max_x_2d, c.x);
    f.min_y_2d = std::min(f.min_y_2d, c.y);
    f.max_y_2d = std::max(f.max_y_2d, c.y);
    f.corners_2d.push_back(c);
  }
  d.count = 3u * triangle_count;
  f.screen_2d[0] = width;
  f.screen_2d[1] = height;
  ++f.materials_2d[material];
  if (!f.quiet && f.samples_2d < 6) {
    ++f.samples_2d;
    const uint32_t first = vertices + kTessCornerBytes * LoadU16(base, indices);
    std::string words;
    for (uint32_t k = 0; k < 8; ++k) {
      char w[12];
      std::snprintf(w, sizeof w, " %08X", LoadU32(base, first + 4u * k));
      words += w;
    }
    REXLOG_INFO("cod4: native 2D: frame {}: draw \"{}\" view mode {} technique type {}: {} corners, {} triangles; "
                "viewport {} {} {} {}; state word 0 {:08X}; texture {:08X} fetch {:08X} {:08X} {:08X}; state {:08X}; "
                "first corner:{}", next, NameOf(base, material), view_mode, technique_type, vertex_count,
                triangle_count, viewport[0], viewport[1], viewport[2], viewport[3], d.state0, d.texture.texture,
                d.texture.fetch[0], d.texture.fetch[1], d.texture.fetch[2], state, words);
  }
  f.draws_2d.push_back(d);
}

void SideFrame(const uint8_t* base) {
  if (!SideOn()) return;
  FrameEnd(base);
}

void SideStart(const std::filesystem::path& folder, SideCaptureFn capture) {
  // [waw-decomp-cod4] 2026-11-11 round 6: the check alone saves pictures (cod4_native_vulkan saves none)
  if (!REXCVAR_GET(cod4_debug_native_side) || g_helper.joinable()) return;
  g_folder = folder;
  g_capture = std::move(capture);
  g_stop = false;
  g_helper = std::thread(RunHelper);
  REXLOG_INFO("cod4: native side: on; frames {} to {}, every {}, saved in {}", kKeepEvery, kKeepLast, kKeepEvery,
              folder.string());
}

void SideStop() {
  {
    std::lock_guard lock(g_jobs_mutex);
    g_stop = true;
  }
  g_jobs_cv.notify_all();
  if (g_helper.joinable()) g_helper.join();
}

}  // namespace cod4::native

// [waw-decomp-cod4] 2026-11-11 12:00: cod4mp's two hooks (cod4_capture_draw, cod4_native_frame in cod4_census.cpp) are
// midasm hooks in mp/config/default.toml, at the campaign's code's places there. 12:20: Direct3D's indexed draw
// 0x820AB660 (the campaign's 0x8209BD80) and the back end's frame 0x82159AC8 (0x82128488): each the one place in
// cod4mp's code equal to the campaign function's first instructions with branch targets and 16-bit fields left out,
// reading both images flat (file offset = address - 0x82000000; round 3's 0x820A9058 / 0x821574C8 came from reading
// the code by the sections' raw offsets, wrong for these images).
