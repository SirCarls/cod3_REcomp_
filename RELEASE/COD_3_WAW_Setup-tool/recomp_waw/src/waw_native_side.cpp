// waw - World at War's native renderer: a frame's draws drawn natively by ngl_vk, beside the game's own picture
// (waw_native_side.h). [waw-decomp-waw] 2026-11-11
//
// A check only, off by default: the game keeps drawing through the GPU emulation, and with waw_debug_native_side off
// nothing here runs. With it on, the frames 600, 1200, ... 4800 (counted at Direct3D's swap from when it is on, so
// about every 10 s for the first 80 s, as Call of Duty 2's cod2_debug_native_side does) are kept:
//
//   - every draw is counted by its kind (indexed or from the tess buffers, surface type, technique type), and the
//     kept frame logs the counts: what a frame is made of, for the steps to come (models, effects, sky, 2D);
//   - the lit draws of the world and of the models are kept with what they submit (technique types 8 and up: 8
//     "lm_*", 10 "lm_sun_*" and "lp_sun_*", 14 "lm_spot_*" in runs waw-decomp-waw-cap1 and -side1b; the first pass
//     of the technique). The world's: surface types 0 (its triangles, tess function 0x82444988) and 2 (brush models,
//     0x82444BE0) with the world's 44-byte vertices. The models': surface types 1 (static models), 3 (rigid models)
//     and 4 (skinned models, from the cache the game's own skinning fills) with the 32-byte packed vertices. Kept:
//       - the vertex buffer's address (stream 0: the Direct3D vertex buffer's fetch constant at +0x18, plus the
//         stream's offset, which for the world is the surface's first vertex x 44) and the draw's 16-bit indices,
//         copied from the index buffer (+0x18 its address; the draw's arguments: +4 the triangle count, +8 the
//         first index);
//       - the textures, as Direct3D's device holds their fetch constants for the GPU at the draw (device + 0x480 +
//         24 x sampler slot): the color map in the slot the pass's "colorMap" argument names, and for the world the
//         two lightmaps the pass asks for (its custom sampler flags, pass + 0x4F: bit 1 the primary one in slot 2,
//         bit 2 the secondary one in slot 3; the world's draw function 0x82441CE0 binds them surface by surface
//         without telling the command buffer state, so the state's own slot table doesn't have them);
//       - the render state bits (state + 0x1154);
//       - the two matrices: the registers the pass's arguments give code constant 0x7B (the view-projection, c0-c3)
//         and 0x6B (the object's placement, c4-c7), read from Direct3D's own copy of the vertex shader constants
//         (device + 0x780). Both are relative to the eye: the placement of the world itself is a move by minus the
//         eye's place. The static and the rigid models' functions write the placement straight into the GPU's
//         command stream (0x8245E1E0) and leave the device's copy alone: theirs is read from where they wrote it
//         (kStaticModelDrawReturn);
//       - the sun, when the pass takes it: its direction and color from the pixel shader registers its arguments
//         give code constants 0x24 and 0x25 (device + 0x1780).
//
// At the swap a kept frame is drawn by ngl_vk (the project's ngl_vk/, as Call of Duty 2's, Call of Duty 3's and Big
// Red One's native renderers draw): each draw's geometry becomes an ngl_vk mesh once (by its vertex buffer and
// indices), its textures are decoded once each (waw_native_textures.h), and the picture is saved as
// userdata/logs/screenshots/ngl-side-<frame>-vk.ppm; a helper thread then saves the game's own picture of the same
// moment (the SDK presenter's CaptureGuestOutput) as ngl-side-<frame>-game.png, and one log line names both, for
// tools/ngl_side_compare.py. The world is lit by its lightmaps and the sun (LightmapFor), the models by the sun and
// their block of the model lighting texture (ModelLightAt, [waw-decomp-waw] 2026-11-11 round 3; a flat stand-in when
// that block can't be read).
//
// The game's projection is an infinite one with the depth turned over (clip z is the near distance, a constant, so
// depth = near / w: 1 at the near plane, 0 far away; c2 = (0, 0, 0, 4) in the capture). ngl_vk tests depth the usual
// way, so the z row handed to it is rebuilt from the w row: z = w x far / (far - near) - near x far / (far - near).
//
// The world's layered materials get their second layer drawn over the first (LayerOf, round 3), with their tints and
// the first layer's cut (BakedTextureFor, round 4); the lit draws are fogged (FogOf, round 4, as near as ngl_vk's
// linear fog comes); the sky's model is drawn unlit (a "sky" technique, round 4; a sky cube would be drawn as a box,
// AddSkyBox). Not yet drawn: effects, decals' own blends, the film (only logged: LogFilm), 2D (logged at frame 4200:
// LogSkyAnd2D). A build without ngl_vk (no Vulkan headers or glslc) only counts.
//
// [waw-decomp-waw] 2026-11-11 round 5: the native picture as the game's own (waw_native_vulkan, on by default;
// waw_native_window.h). With it on, the GPU emulation is off and every frame is drawn here (DrawnFrame), on the
// window's Vulkan device when ngl_vk can use it, and handed to the window through the game's gamma table
// (ShownColors): on the GPU, read back only for a saved frame; else through the CPU. What is logged or checked for the
// record alone (the frame's counts, the film, the world check, the sky and 2D lines) is done on the saved frames only
// (SavedFrame: waw_debug_native_side's 600, 1200, ... 4800), as Call of Duty 2's step 4z61 does: with every frame
// drawn it would fill the log. With waw_native_vulkan off everything here runs as before (the drawn frames are the
// saved ones). With it on, the 2D is drawn too (Keep2D, from the tess buffers) and the skinned models' corners are
// given frame by frame (SkinnedMeshFor).
//
// [waw-decomp-waw] 2026-11-11 round 6: with waw_native_vulkan, new textures go to the GPU with the frame (ngl_vk's
// batched textures, as Call of Duty 3's native picture sends them), the 2D's texture coordinates are read as the two
// floats they are, and KeepMesh reads a draw's indices through one pointer and fingerprints them a word at a time; the
// cost line every 600 frames says where a frame's time goes (WindowCost).
//
// [waw-decomp/waw2] 2026-11-23 round 7: the film is drawn (FilmOf, ngl_vk_set_film_tweak), an unblended draw's alpha
// test is the one the Direct3D device has at the draw (AlphaTestOf), and the fog is the game's exponential curve from
// where it starts when ngl_vk can draw that (FogOf, NGL_VK_FOG_START). Each can be turned off (waw_native_film,
// waw_native_device_alpha, waw_native_fog_start) to size it against the game's own picture.

#include "waw_native_side.h"
#include "f2/f2_render_size.h"  // [split-detail] 2026-12-22: the size the game draws its 3D scene at
#include "split_screen/view_places.h"  // [split-detail] 2026-12-22: each view's place in the picture
#include "split_screen/view_clip.h"  // [split-detail] 2026-12-23: each view's HUD and fades
#include "waw_view_films.h"  // [split-detail] 2026-12-23: each player's film over that view

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <system_error>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/ui/presenter.h>

#include "waw_lighting.h"  // [waw-lighting-1215] 2026-12-15 waw_lighting: console or PC lighting
#include "waw_light_passes.h"
#include "waw_display_ramp.h"
#include "waw_lamp_light.h"
#include "waw_lamp_shadow_maps.h"
#include "waw_draw_data.h"
#include "waw_draw_writes.h"
#include "waw_native_layout.h"
#include "waw_native_textures.h"
#include "waw_skinned_vertices.h"
#include "waw_stencil_use.h"
#include "waw_native_window.h"  // [waw-decomp-waw] 2026-11-11 round 5: waw_native_vulkan
#if defined(WAW_NGL_VK)
#include "waw_cut_outs.h"
#include "waw_sea_water.h"
#endif

#if defined(WAW_NGL_VK)
extern "C" {
#include "ngl_vk.h"
}
#include "waw_dropped_side.h"
#include "waw_lamp_frame.h"
#endif

REXCVAR_DEFINE_BOOL(waw_debug_native_side, false, "waw",
                    "Tests: at frames 600, 1200, ... 4800, draw the frame natively (ngl_vk) and save it beside the "
                    "game's own picture (userdata/logs/screenshots/ngl-side-*), for tools/ngl_side_compare.py");
// [waw-decomp/waw2] 2026-11-24 round 10 (the split-screen thread's depth audit, via the coordinator 03:05Z)
REXCVAR_DEFINE_BOOL(waw_debug_native_depth_skips, false, "waw",
                    "Debug: count the native picture's 3D draws whose depth is left as the game gave it (their "
                    "projection's z column isn't the infinite one UsualDepth expects), every 600 frames, and log each "
                    "such material and technique once");
// [acct2-bro] 2026-11-28 iw3fix1128 b2 (D1): the decals' order on their walls (DecalOrder)
REXCVAR_DEFINE_BOOL(waw_debug_native_decal_order, false, "waw",
                    "Debug: every 600 frames, test the native picture's offset decals against the walls they lie on "
                    "(coplanar opaque world triangles): how many would be drawn behind their wall with and without "
                    "the game's polygon offset");
REXCVAR_DEFINE_INT32(waw_debug_native_side_from, 0, "waw",
                     "Debug: with waw_debug_native_side, the eight saved frames start this many frames later (frames "
                     "N+600 to N+4800, every 600)");
REXCVAR_DEFINE_INT32(waw_debug_native_light_test, 0, "waw",
                     "Tests: one part of the native picture's light changed, to find by pictures where it differs "
                     "from the game's. 0 nothing changed; 1 no sun; 2 the world without its lightmaps; 3 no color "
                     "maps (the light alone); 5 the world's lightmap light halved; 6 that light doubled; 7 the models "
                     "lit by the flat stand-in of before round 3, not by the model lighting texture; 8 the world's "
                     "layered materials without their second layer; 9 no fog; 10 the layers without their tints "
                     "and cut; 11 no sky box");
// [waw-decomp-waw] 2026-11-11 09:42: runs side3 and cand1 still show large grey shapes across the middle of the native
// picture with every model from an unknown caller left out, so they come from a kind not suspected yet: this draws
// one kind alone, to find it by pictures.
REXCVAR_DEFINE_INT32(waw_debug_native_only_surface, -1, "waw",
                     "Tests: with waw_debug_native_side, draw only the 3D draws of one surface type (0 the world's "
                     "triangles, 1 static models, 2 brush models, 3 rigid models, 4 skinned models); -1 all of them");
// [waw-decomp/waw2] 2026-11-23 round 7: round 7's three changes, each on by default and each with its own switch, so
// a run without one shows what it adds against the game's own picture (the paired compare).
REXCVAR_DEFINE_BOOL(waw_native_film, true, "waw",
                    "The native picture's film: the level's tint, contrast and desaturation as the game's post effect "
                    "makes them (its view's colorBias, colorTintBase and colorTintDelta); off: none");
REXCVAR_DEFINE_BOOL(waw_native_device_alpha, true, "waw",
                    "The native picture's alpha test as the Direct3D device has it at each draw (its function and "
                    "reference); off: the pass's state word alone (on or off, at one half)");
REXCVAR_DEFINE_BOOL(waw_native_fog_start, true, "waw",
                    "The native picture's fog as the game makes it (exponential from where it starts), when this "
                    "build's ngl_vk can draw that; off: round 4's linear stand-in");
REXCVAR_DEFINE_BOOL(waw_native_lamps, true, "waw",
                    "The native picture's lamps: the light of a level's lamps on what they shine on, with their "
                    "shadows, and the spot lights that come and go; off: left out, as before");
REXCVAR_DEFINE_BOOL(waw_native_one_side, true, "waw",
                    "The native picture's triangles from the side the game draws them from (thatch, leaves and cloth "
                    "are there twice, a sheet for each side); off: from both sides, as before");
REXCVAR_DEFINE_BOOL(waw_native_cut_outs, true, "waw",
                    "The native picture keeps the sea out of the closed shapes that the game marks for it (the boxes "
                    "in the landing craft); off: the sea is drawn over them, as before");
// [waw-decomp] 2026-12-08 stale W-1 (waw-decomp-stale/AUDIT.md): the film read at the game's own film draw
// [waw-decomp] 2026-12-14 movies (owner 12-15 01:25Z "it has no playing movies"): with waw_native_vulkan the GPU
// emulation is off, and the 2D's "cinematic" quad (the intro films and the loading screens' movies) was left out as
// what the game's GPU made (11-11 round 5), so a movie was black. Now its picture is made here from the planes the
// game's Bink decoder writes (MovieTexture).
REXCVAR_DEFINE_BOOL(waw_native_movies, true, "waw",
                    "With the native Vulkan renderer: draw the movies (intro films, loading screens) from the "
                    "game's own decoded Bink pictures; off: left out (black), as before");

REXCVAR_DEFINE_BOOL(waw_native_film_at_draw, false, "waw",
                    "The native film from the game's own film pass as it draws it (its pixel constants, each split-"
                    "screen view's in its own rectangle; needs ngl_vk's per-view post effects); off: the front end's "
                    "current view at the swap, over the whole picture");
// [waw-decomp] 2026-12-08 stale W-2 (waw-decomp-stale/AUDIT.md): a sky model with no view of its own, its own view's
REXCVAR_DEFINE_BOOL(waw_native_sky_view_per_view, false, "waw",
                    "A sky model drawn without its own view-projection takes the first world draw's of its own "
                    "viewport (split screen: each player's camera); off: the frame's first world draw's");
// [waw-decomp] 2026-12-08 stale W-5 (waw-decomp-stale/AUDIT.md): the placed models' light never from the device's c8
REXCVAR_DEFINE_BOOL(waw_native_model_light_strict, false, "waw",
                    "A model placed by the command stream takes its light place only from there (the device's c8 is "
                    "the last other model's then); off: the device's c8 as a fallback");
// [waw-decomp/waw2] 2026-11-24 round 9 (owner 07:48: every native renderer draws at the requested output resolution,
// nothing up- or downscaled; RESOLUTION-WAW-2026-11-24.md)
REXCVAR_DEFINE_STRING(waw_native_size, "", "waw",
                      "The native picture's size: empty or 0, the window's (fitted to 16:9); or WxH (1920x1080), "
                      "720p, 1080p, 1440p or 2160p. From 640x360 to 7680x4320");
// [acct2-bro] 2026-11-28 iw3fix1128 (A2): the 2D refusal path forced on purpose, to see the 3D go on without it
REXCVAR_DEFINE_INT32(waw_debug_native_2d_cap, 0, "waw",
                     "Debug: a frame's 2D corners past which ngl_vk_draw_quads is taken as refusing the 2D (as it does "
                     "past 49,152): that frame is drawn without its 2D, the way a real refusal is; 0 off");
// [acct2-bro] 2026-11-28 pools1128 (2D, on iw3fix1128 b2): the 2D made to pass ngl_vk's 8192 quads for real, for a
// while, to see each such frame drawn and the 2D come back after
REXCVAR_DEFINE_INT32(waw_debug_native_2d_overflow, 0, "waw",
                     "Debug: invisible 2D added past ngl_vk's 8192 quads: 1 cut back as a frame's 2D is, 2 handed to "
                     "ngl_vk as it is, which refuses it (the frame drawn without its 2D); 0 off");
REXCVAR_DEFINE_INT32(waw_debug_native_2d_overflow_from, 0, "waw",
                     "Debug: the first native frame waw_debug_native_2d_overflow pads");
REXCVAR_DEFINE_INT32(waw_debug_native_2d_overflow_frames, 0, "waw",
                     "Debug: how many native frames waw_debug_native_2d_overflow pads (0: to the end)");

namespace waw {
uint64_t BinkPicturesSoFar();  // [waw-decomp] 2026-12-14 movies: waw_hooks.cpp, Bink pictures decoded so far
}  // namespace waw

namespace waw::native {
namespace {

constexpr uint64_t kKeepEvery = 600;  // frames
constexpr uint64_t kKeepLast = 4800;
constexpr uint32_t kSurfaceTypes = 17;          // 0-15, and 16 for a draw outside the draw lists
constexpr uint32_t kWorldSurfaceType = 0;       // the world's triangles (tess function 0x82444988)
constexpr uint32_t kStaticModelSurfaceType = 1;  // static models (0x8244A818 draws them)
constexpr uint32_t kBrushModelSurfaceType = 2;  // brush models: the world's vertices, placed by their own matrix
constexpr uint32_t kRigidModelSurfaceType = 3;  // models in one piece (0x82449DB0)
constexpr uint32_t kSkinnedSurfaceType = 4;     // skinned models, from the cache the game's skinning fills
constexpr uint32_t kWorldStride = 44;
constexpr uint32_t kModelStride = 32;
constexpr uint32_t kFirstLitType = 8;  // technique types 8 and up light a surface (0-7: depth, shadow, unlit ones)
constexpr uint32_t kShadowMapDepthType = 2;  // "build shadowmap depth": the sun's and the lamps' shadow casters
constexpr uint32_t kLastLitType = 49;
// Where the model functions call R_DrawIndexedPrimitive after writing the placement's registers (c4-c7) for the GPU
// themselves through 0x8245E1E0 (which leaves Direct3D's own copy of the registers as it was): the return addresses
// of the calls in 0x82449DB0 (rigid models) and 0x8244A818 (static models). At both, r11 points at the four
// registers just written (the second 0x8245E1E0's result kept in r11, at 0x8244A088 and 0x8244AABC).
constexpr uint32_t kRigidModelDrawReturn = 0x8244A0D0u;
constexpr uint32_t kStaticModelDrawReturn = 0x8244AB04u;
// [waw-decomp-waw] 2026-11-11 09:35: three more model functions do the same, read in the generated code (gen.py):
// each sets r4 = 0, r5 = 4 (the first register), r6 = 4 (the count), calls 0x8245E1E0, keeps its result in r11 and
// doesn't write r11 again before its R_DrawIndexedPrimitive call, as 0x8244A818 does at 0x8244AAA4-0x8244AB00. The
// draws they make were left out (counted "for an unknown placement") until now. 0x82449028, 0x82449308 and
// 0x824495C8 also call R_DrawIndexedPrimitive (returns 0x82449228, 0x824494E8, 0x8244977C) but not 0x8245E1E0
// (below).
constexpr std::array<uint32_t, 5> kPlacedModelDrawReturns = {
    kRigidModelDrawReturn, kStaticModelDrawReturn,
    0x82449A58u,   // 0x824497C0: 0x8245E1E0 called at 0x82449A08, its result kept at 0x82449A10, the draw at 0x82449A54
    0x82449D5Cu,   // 0x82449B50: 0x82449D0C, 0x82449D14, 0x82449D58
    0x8244A7E4u};  // 0x8244A598: 0x8244A794, 0x8244A79C, 0x8244A7E0
// [waw-decomp-waw] 2026-11-11 09:40: the one caller run waw-decomp-waw-side3 logged for the left-out draws (rigid
// models, 16-40 a kept frame): 0x82449028's draw at 0x82449224. It writes the placement less the eye into the source
// state's first matrix (+0x00, four rows as c4-c7 hold them): 0x8243FE40 bumps the matrices' version numbers and
// returns the source unchanged, then four vector stores at the result + 0, 16, 32, 48 (0x824491A0-0x824491B8),
// the source being its r30 (its third argument; it also reads the eye's place at +0x12FC), the same source the draw
// list's run hands every draw (waw_native.cpp). 0x82449308 and 0x824495C8 call 0x8243FE40 too but store elsewhere:
// not read yet.
constexpr uint32_t kSourceMatrixDrawReturn = 0x82449228u;
// [waw-decomp-waw] 2026-11-11 11:00: the world's record, for the check of its draws (WorldCheck). 0x82441B78 (which
// sets the world's stream before a batch's draw) reads the record's address from 0x84A84C20: its vertex buffer is
// the Direct3D record at +0x68, the layers' at +0x90; 0x82441CE0 walks its surfaces from the pointer at +0x30C, 0x4C
// bytes each: +0x04 the first vertex, +0x08 the vertex count (16 bits), +0x0A the triangle count, +0x0C the first
// index. A batch is consecutive surfaces with one first vertex and following indices, drawn with its first surface's
// first index once the stream is set to that first vertex x 44.
constexpr uint32_t kWorldPointer = 0x84A84C20u;
constexpr uint32_t kWorldSurfaces = 0x30Cu, kWorldSurfaceBytes = 0x4Cu, kMaxWorldSurfaces = 65536u;
constexpr uint32_t kWorldIndexBuffer = 0x18u;  // the world's own index buffer record (run r2c1: all its lit draws)
constexpr size_t kMaxMeshDraws = 16000;           // a kept frame's (ngl_vk takes 16384)
constexpr uint32_t kLargestLampMap = 1024;       // a side in texels (ngl_vk's NGL_VK_LAMP_MAP_SIZE)
constexpr uint32_t kMaxMeshTriangles = 0x20000u;  // one draw's; more is taken as a misread
constexpr uint32_t kPictureWidth = 1280, kPictureHeight = 720;  // the screen the game's picture is shown on
constexpr float kFarDistance = 65536.0f;  // the far plane given to ngl_vk in place of the game's infinite one
constexpr int kSamples = 2;               // draws logged whole for each surface type, over the run
// The world's light is kept in the lightmap texture divided by this (it reaches 2: LightmapFor), and ngl_vk multiplies
// it back. [waw-decomp-waw] 2026-11-11 09:40: no longer a guess, the game's shaders add two maps and don't double.
constexpr float kLightmapScale = 2.0f;
constexpr float kModelAmbient = 0.45f;    // the models' light besides the sun: a stand-in for their light probes
// [waw-decomp-waw] 2026-11-11 round 3: the static and the rigid models' functions write c8-c11 (the place in the model
// lighting texture first) through 0x8245E1E0 just before c4-c7 (0x8244A818: r5 = 8, r6 = 4 at 0x8244AA68, the call
// at 0x8244AA74, then 0x82433908 fills it; c4-c7 at 0x8244AAB4). Both go into the GPU's command stream one after the
// other, so c8 is taken to lie one packet before the placement: 64 bytes of c8-c11 and 16 bytes between the two
// packets' data before the placement's registers (ModelLightAt checks the numbers and falls back). Run
// waw-decomp-waw-r3d1 tried 0x48 and read there the device's c8.z and c8.w (0.50195 1.0) and a 0: c8 is 8 bytes
// earlier.
constexpr uint32_t kStreamLightingCoordsBefore = 0x50;

// [waw-decomp/waw2] 2026-11-24 round 10 (debug): waw_debug_native_side_from moves the eight kept frames later (frames
// FROM + 600 .. FROM + 4800), for levels whose first 4800 frames are a cutscene or a fade (see1, ber3, ber3b)
bool KeptFrame(uint64_t frame) {
  const int64_t from = std::max<int64_t>(0, REXCVAR_GET(waw_debug_native_side_from));
  if (frame <= static_cast<uint64_t>(from)) return false;
  const uint64_t after = frame - static_cast<uint64_t>(from);
  return after % kKeepEvery == 0 && after <= kKeepLast;
}
// [waw-decomp-waw] 2026-11-11 round 5: a frame whose pictures are saved and whose record lines are logged (the check,
// waw_debug_native_side), and a frame drawn at all: those, or every frame when the native picture is the game's
// (waw_native_vulkan, waw_native_window.h). With waw_native_vulkan off the two are the same frames.
bool SavedFrame(uint64_t frame) { return REXCVAR_GET(waw_debug_native_side) && KeptFrame(frame); }
bool DrawnFrame(uint64_t frame) { return SavedFrame(frame) || NativeVulkanOn(); }

// One 3D draw kept for ngl_vk.
// [acct2-bro] 2026-11-28 iw3fix1128 b2 (D2): the state's viewport, x, y, width, height (SplitView's proof)
constexpr uint32_t kStateViewport = 0x116Cu;
struct MeshDraw {
  uint32_t surface_type = 0, technique_type = 0;
  uint32_t vertices = 0;       // the physical address of the draw's vertex 0
  uint32_t stride = 0;         // 44: the world's vertices; 32: the models' packed ones
  std::vector<uint32_t> used;  // the vertices its triangles use, three a triangle
  uint64_t key = 0;            // its geometry's fingerprint: the vertices' address and those indices
  uint64_t shape_key = 0;      // [waw-decomp-waw] 2026-11-11 round 5: the stride and the indices alone (SkinnedMeshFor)
  SkinnedVertices skinned;     // a skinned model's own copy of its vertices (VertexWord)
  uint32_t material = 0, pass = 0;
  uint32_t state_bits = 0;     // the pass's first state word (IW3's GFXS0: blend, alpha test, cull)
  // [acct2-bro] 2026-11-28 iw3fix1128 b2 (D1): its second (GFXS1: depth write, test and function, polygon offset,
  // stencil; GameDepthState), and how much ngl_vk's depth moves for one of the console's (UsualDepth's scale; 0: the
  // depth was left as the game's, so no offset is placed)
  uint32_t state_bits1 = 0;
  float depth_scale = 0.0f;
  // [acct2-bro] 2026-11-28 iw3fix1128 b2 (D2): the draw's viewport (state + kStateViewport: x, y, width, height in
  // the game's 3D pixels; SplitView)
  std::array<int32_t, 4> viewport{};
  // [waw-decomp/waw2] 2026-11-23 round 7: the alpha test as the Direct3D device has it at the draw (AlphaTestOf):
  // RB_COLORCONTROL (bits 0-2 the function, bit 3 on) and RB_ALPHA_REF (0 to 1); device_alpha false when not read
  bool device_alpha = false;
  uint32_t color_control = 0;
  float alpha_ref = 0.0f;
  // the textures' fetch constants as the device has them at the draw (first word 0: none)
  std::array<uint32_t, 6> color_fetch{}, lightmap_fetch{}, sun_map_fetch{};
  float world[16] = {}, view_projection[16] = {};  // Direct3D's row-vector matrices, row by row
  bool sunlit = false;         // its pass takes the sun (code constants 0x24 and 0x25)
  float sun_direction[3] = {}, sun_color[3] = {};  // toward the sun, and its color
  float fog_color[3] = {};
  // [waw-decomp-waw] 2026-11-11 round 3: a model's light, its block of the model lighting texture (ModelLightAt): the
  // eight texels around its place, red, green, blue and alpha (0 to 1), texel k at the high side of axis a when bit a
  // of k is set; model_light false when it couldn't be read (the flat stand-in then)
  bool model_light = false;
  float light_texels[8][4] = {};
  // [waw-decomp-waw] 2026-11-11 round 3: a layered world draw's second layer (LayerOf): its color map's fetch constant,
  // and where each corner's second coordinates are (stream 1: the corner's number x layer_stride + layer_uv_offset)
  bool layer = false;
  std::array<uint32_t, 6> layer_fetch{};
  uint32_t layer_vertices = 0, layer_stride = 0, layer_uv_offset = 0;
  // [waw-decomp-waw] 2026-11-11 round 4: the layers' tints (the material's colorTint and colorTint1, 1 1 1 1 when it
  // has none) and whether the first layer is cut where its alpha is under one half (a "b0c0" technique; "r0c0" ones
  // replace, uncut)
  float tint[4] = {1.0f, 1.0f, 1.0f, 1.0f}, layer_tint[4] = {1.0f, 1.0f, 1.0f, 1.0f};
  bool layer_cut = false;
  // [waw-decomp-waw] 2026-11-11 round 4: the fog's numbers (code constant 0x2A, vertex c21 in the world's passes;
  // FogOf), when the pass takes them
  bool fogged = false;
  float fog_consts[4] = {};
  LightPass light_pass;  // the one light this draw adds, when it is an added light pass (waw_light_passes.h)
  LampLight lamp;        // the lamp worked into this draw, or the one an added spot light pass adds
  uint32_t lamp_map = LampShadowMaps::kNone;  // a caster's: the lamp's shadow map it is drawn into
  // [waw-decomp-waw] 2026-11-11 round 4: the sky's model (a "sky" technique: pel1a's "sky_noncubemap_m", surface type
  // 3, technique type 10, run waw-decomp-waw-r4b1), drawn unlit; its farthest corner from its middle (its own units),
  // and whether its pass names no view-projection (then the first world draw's is taken)
  bool sky = false, sky_view_missing = false;
  float sky_radius = 0.0f;
  // [waw-decomp/waw2] 2026-11-24 round 8 (draft): the sky's cloud scroll this frame, uvScroll x gameTime.w (the PC's
  // sky vertex shaders: uv + uvScroll.xy x gameTime.w, mod tools shader_bin), kept to 0..1; 0 0: none
  // (SkyScrollMeshFor)
  float uv_scroll[2] = {0.0f, 0.0f};
  // [waw-decomp/waw2] 2026-11-24 round 10 (owner 04:02Z: the water drawn pink): still water ("water" in the technique's
  // name, technique type 8: ponds and flooded rooms, "water_l_sun"), drawn unlit in water_rgb (WaterColorOf) in place
  // of its color map. The sea isn't among the meshes: it has a shader of its own (Frame::sea)
  bool water = false;
  float water_rgb[3] = {0.0f, 0.0f, 0.0f};
  // [waw-decomp/waw2] 2026-11-24 round 8 (draft): a "transition" sky (pby_fly): its second map and the share of it,
  // skyTransition (code constant 0x32, the PC's sky_noncubemap_transition.hlsl: lerp(map 1, map 2, its x)); share < 0:
  // not a transition sky (SkyTransitionDraw)
  std::array<uint32_t, 6> sky_second_fetch{};
  float sky_transition = -1.0f;
};

// [waw-decomp-waw] 2026-11-11 round 3: how the models' light was found in a kept frame (record only).
struct ModelLightCounts {
  uint32_t from_stream = 0, from_device = 0;  // where the place in the texture was read
  uint32_t no_sampler = 0, no_texture = 0, not_volume = 0, outside = 0;
  uint32_t strict_unlit = 0;  // [waw-decomp] 2026-12-08 stale W-5: placed, no place in the stream, device's c8 left
  uint32_t found_by_search = 0;  // the sampler or the place found by the fallbacks (ModelLightAt), not by number
  uint32_t layered = 0;  // the world's draws of declaration types 3, 4 and 7 (two color maps; LogLayer)
  // [waw-decomp-waw] 2026-11-11 round 4: of those, with a second layer found (LayerOf), with a tint not 1 1 1 1, and
  // with the first layer cut ("b0c0")
  uint32_t layers_found = 0, tinted = 0, cut = 0;
};

// [waw-decomp-waw] 2026-11-11 11:00: what the check of the world's draws (WorldCheck) found in a kept frame: record
// only, logged at the frame's end. Run waw-decomp-waw-cand3 (the world alone) drew long stretched triangles across
// the picture with holes; these numbers showed why (FirstIndexAddress) and keep showing that it holds.
struct WorldCheckCounts {
  uint32_t draws = 0, brush_draws = 0, wide = 0;
  uint64_t triangles = 0;
  uint32_t unaligned = 0;  // draws whose index buffer's address is not 4-byte aligned
  uint32_t own_buffer = 0, other_buffer = 0, first_other_buffer = 0;
  uint64_t degenerate_before = 0, degenerate_now = 0;  // triangles with two corners alike, read as before and now
  uint32_t offset_same = 0, offset_differs = 0, surface_not_found = 0;
  uint32_t stream1 = 0, stream2 = 0;
  std::map<uint32_t, uint32_t> declaration_types;
};

// [waw-decomp-waw] 2026-11-11 round 5: one corner of a kept 2D draw (Keep2D), and the draw.
struct Corner2D {
  float x = 0.0f, y = 0.0f;  // the screen's pixels
  float u = 0.0f, v = 0.0f;
  uint32_t color = 0;        // a D3DCOLOR, 0xAARRGGBB
};
struct Draw2D {
  uint32_t first_corner = 0, corner_count = 0;  // into Frame::corners_2d
  uint32_t material = 0;
  std::array<uint32_t, 6> fetch{};  // its color map's fetch constant (first word 0: none)
  bool opaque = false;              // its pass doesn't blend (source blend off): the texture's alpha isn't used
  // [waw-decomp] 2026-12-14 movies: the "cinematic" quad's planes (Y, Cr, Cb, A; a first word 0: none)
  bool movie = false;
  std::array<std::array<uint32_t, 6>, 4> planes{};
};

// [waw-decomp] 2026-12-08 stale W-1: a film as the game's film pass (postfx_color) drew it: its three pixel constants
// as the device held them at that draw, and the quad's rectangle in the 2D screen's units (Keep2D)
struct DrawnFilm {
  float color_bias[4] = {}, tint_base[3] = {}, tint_delta[3] = {};
  float rect[4] = {};  // left, top, right, bottom
};

struct Frame {
  std::vector<MeshDraw> meshes;
  std::vector<MeshDraw> cut_out_draws;  // closed shapes, not seen, that the sea stays out of (StencilUse)
  // the lamps' shadow maps, and what the game drew into them (never part of the picture)
  LampShadowMaps lamp_shadow_maps;
  std::vector<MeshDraw> lamp_casters;
  uint32_t dropped = 0;      // draws not kept (too many, or a misread)
  uint32_t no_matrices = 0;  // draws whose pass names no view-projection or placement
  uint32_t writes_nothing = 0;  // draws that write nothing (DrawWrites) and aren't cut-outs
  uint32_t direct = 0;       // model draws whose placement was read where their function wrote it
  uint32_t stale = 0;        // static and rigid model draws from another caller: no placement known, left out
  std::map<uint32_t, uint32_t> stale_callers;  // those draws by their return address [waw-decomp-waw] 2026-11-11
  // (0 indexed / 1 from the tess buffers, surface type, technique type) -> {draws, triangles}
  std::map<std::tuple<uint32_t, uint32_t, uint32_t>, std::pair<uint32_t, uint64_t>> kinds;
  WorldCheckCounts world_check;  // [waw-decomp-waw] 2026-11-11 11:00
  ModelLightCounts model_light;  // [waw-decomp-waw] 2026-11-11 round 3
  LightPassCounts light_passes;
  // [waw-decomp-waw] 2026-11-11 round 4: the sky's cube (KeepSky): its color map's fetch constant, when it is a cube
  bool sky = false;
  std::array<uint32_t, 6> sky_fetch{};
  // [waw-decomp-waw] 2026-11-11 round 5: the 2D for the window's picture (Keep2D): the kept draws and their corners,
  // the screen as the frame's whole-screen quads give its size (0: none seen), the "feedbackblend" quads' largest
  // alpha (0 to 1) and the draws left out, by why
  std::vector<Corner2D> corners_2d;
  std::vector<Draw2D> draws_2d;
  float screen_width = 0.0f, screen_height = 0.0f;
  float movie_width = 0.0f, movie_height = 0.0f;  // [waw-decomp] 2026-12-14 movies: the movie's quad, the whole screen
  float blur = 0.0f;
  uint32_t left_gpu_made = 0, left_additive = 0, left_no_color = 0, left_unread = 0;
  uint32_t left_over_cap = 0;  // [acct2-bro] 2026-11-28 iw3fix1128 (A2): past kMax2DCorners
  std::vector<DrawnFilm> films;  // [waw-decomp] 2026-12-08 stale W-1: the film pass's draws (one per view)
#if defined(WAW_NGL_VK)
  SeaWater sea;  // the far sea and its moving tiles (waw_sea_water.h)
  CutOuts cut_outs;  // what it stays out of (waw_cut_outs.h)
#endif

  void Clear() {
    meshes.clear();
    cut_out_draws.clear();
    lamp_shadow_maps.Clear();
    lamp_casters.clear();
    films.clear();  // [waw-decomp] 2026-12-08 stale W-1
#if defined(WAW_NGL_VK)
    sea.Clear();
#endif
    dropped = no_matrices = writes_nothing = direct = stale = 0;
    stale_callers.clear();
    kinds.clear();
    world_check = WorldCheckCounts{};
    model_light = ModelLightCounts{};
    light_passes = LightPassCounts{};
    sky = false;
    sky_fetch.fill(0);
    corners_2d.clear();  // [waw-decomp-waw] 2026-11-11 round 5
    draws_2d.clear();
    screen_width = screen_height = blur = 0.0f;
    movie_width = movie_height = 0.0f;
    left_gpu_made = left_additive = left_no_color = left_unread = 0;
    left_over_cap = 0;  // [acct2-bro] 2026-11-28 iw3fix1128 (A2)
  }
};

// [waw-decomp-waw] 2026-11-11 round 6: parts of the frames drawn for the window (waw_native_vulkan), in ms summed since
// the last cost line (WindowCost), record only: KeepMesh in the game's draws, and in SetMeshes the skinned models'
// corners (SkinnedMeshFor) and ngl_vk_set_meshes (which first waits for the GPU's last frame), and the 2D (Quads2D,
// with its textures).
struct FrameParts {
  double keep_ms = 0.0, skinned_ms = 0.0, set_meshes_ms = 0.0, quads_ms = 0.0;
};
FrameParts g_parts;

double MillisecondsSince(std::chrono::steady_clock::time_point start) {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

// The draws and the swap run on one thread at a time (the back end's; at the start the movies' and the loading
// screen's threads swap too), so everything here is under one lock, and a frame's draws count only on the thread that
// swapped last.
std::mutex g_side_mutex;
Frame g_frame;
uint64_t g_frames = 0;         // swaps so far
std::thread::id g_swap_thread;  // the thread of the last swap
int g_samples[kSurfaceTypes] = {};  // draws logged whole, by surface type

// The register a pass's arguments give a code constant (type 3: a vertex shader's, 5: a pixel shader's), or -1.
int RegisterOf(const uint8_t* base, uint32_t pass, uint32_t type, uint32_t code_constant) {
  int found = -1;
  ForEachArgument(base, pass, [&](uint32_t arg_type, uint32_t destination, uint32_t word1) {
    if (found < 0 && arg_type == type && (word1 >> 16) == code_constant && destination < 252)
      found = static_cast<int>(destination);
  });
  return found;
}

// The sampler slot of the material's color map in a pass: the material sampler argument named "colorMap", else the
// first one whose texture has the color map's semantic in the material's table; -1 when the pass reads none.
int ColorMapSlot(const uint8_t* base, uint32_t material, uint32_t pass) {
  int named = -1, by_semantic = -1;
  const uint32_t count = Load8(base, material + kMaterialTextureCount);
  const uint32_t table = Load32(base, material + kMaterialTextures);
  ForEachArgument(base, pass, [&](uint32_t arg_type, uint32_t destination, uint32_t hash) {
    if (arg_type != kArgMaterialSampler || destination >= 16) return;
    if (hash == kHashColorMap && named < 0) named = static_cast<int>(destination);
    if (by_semantic >= 0 || !Readable(table)) return;
    for (uint32_t i = 0; i < count; ++i) {
      const uint32_t entry = table + kMaterialTextureBytes * i;
      if (Load32(base, entry) == hash && Load8(base, entry + 7) == kSemanticColorMap) by_semantic = int(destination);
    }
  });
  return named >= 0 ? named : by_semantic;
}

// Whether a pass reads a picture that the game's own GPU made (the scene, its depth, particles drawn small, a movie):
// such a picture comes from a code sampler, never from the material.
bool ReadsTheGamesPictures(const uint8_t* base, uint32_t pass) {
  bool found = false;
  ForEachArgument(base, pass, [&](uint32_t arg_type, uint32_t, uint32_t) { found = found || arg_type == kArgCodeSampler; });
  return found;
}

// The game's infinite, turned-over depth made a usual one (see the top of the file): when the z column is a constant
// (the near distance), it becomes the w column x far / (far - near), less near x far / (far - near). The view
// model's draws (the player's own weapon and arms) come with a near distance of 0.1 where the scene's is 4, and the
// game draws them in a depth range of their own, in front of everything: here their depth is pressed into the
// nearest sixty-fourth.
// [waw-decomp/waw2] 2026-11-24 round 10: what UsualDepth did, for waw_debug_native_depth_skips. (An exclusive range
// for the world behind the view model's band was dropped, coordinator 03:07Z: near 4, far 65536, the band [0, 1/64]
// reaches only about 0.06 units past the near plane, closer than player collision lets a wall come.)
enum class DepthKind { kScene, kViewModel, kNotInfinite, kNearOutOfRange };
DepthKind UsualDepth(float view_projection[16]) {
  const float near_distance = view_projection[14];
  if (view_projection[2] != 0.0f || view_projection[6] != 0.0f || view_projection[10] != 0.0f)
    return DepthKind::kNotInfinite;
  if (!(near_distance > 0.0f) || near_distance >= kFarDistance) return DepthKind::kNearOutOfRange;
  float scale = kFarDistance / (kFarDistance - near_distance);
  float offset = -near_distance * scale;
  const bool view_model = near_distance < 1.0f;
  if (view_model) {
    scale /= 64.0f;
    offset /= 64.0f;
  }
  for (int i = 0; i < 4; ++i) view_projection[4 * i + 2] = view_projection[4 * i + 3] * scale;
  view_projection[14] += offset;
  return view_model ? DepthKind::kViewModel : DepthKind::kScene;
}

// waw_debug_native_depth_skips: draws left with the game's own depth, counted on the game's thread (KeepMesh, under
// g_side_mutex) and logged every 600 frames (SideFrameEnd); each material / technique pair named once
struct DepthSkips {
  uint64_t this_frame = 0, total = 0, frames_with = 0, most_in_a_frame = 0, not_infinite = 0, near_out = 0;
  std::set<std::string> named;
};
DepthSkips g_depth_skips;

void CountDepthSkip(const uint8_t* base, uint32_t material, uint32_t technique, DepthKind kind, float near_distance) {
  DepthSkips& d = g_depth_skips;
  ++d.this_frame;
  ++(kind == DepthKind::kNotInfinite ? d.not_infinite : d.near_out);
  std::string name = NameOf(base, material) + " / " + NameOf(base, technique);
  if (d.named.size() < 200 && d.named.insert(name).second)
    REXLOG_INFO("waw: native side: depth left as the game's ({}): material / technique {}, near {:.3f}",
                kind == DepthKind::kNotInfinite ? "the z column isn't constant" : "the near distance is out of range",
                name, near_distance);
}

void EndDepthSkipFrame(uint64_t frame) {
  DepthSkips& d = g_depth_skips;
  d.total += d.this_frame;
  if (d.this_frame) ++d.frames_with;
  d.most_in_a_frame = std::max(d.most_in_a_frame, d.this_frame);
  d.this_frame = 0;
  if (frame % kKeepEvery != 0) return;
  REXLOG_INFO("waw: native side: frame {}: depth left as the game's in {} draws over the last {} frames ({} frames "
              "had any, at most {} in one; {} z column not constant, {} near out of range)", frame, d.total,
              kKeepEvery, d.frames_with, d.most_in_a_frame, d.not_infinite, d.near_out);
  d.total = d.frames_with = d.most_in_a_frame = d.not_infinite = d.near_out = 0;
}

bool SaneMatrix(const float m[16]) {
  for (int i = 0; i < 16; ++i)
    if (!std::isfinite(m[i]) || std::fabs(m[i]) > 1e7f) return false;
  return true;
}

// A placement as the game makes them: three rows of a turn times a scale (0.01 to 100), then a move.
bool SanePlacement(const float m[16]) {
  for (int row = 0; row < 3; ++row) {
    const float length = std::sqrt(m[4 * row] * m[4 * row] + m[4 * row + 1] * m[4 * row + 1] +
                                   m[4 * row + 2] * m[4 * row + 2]);
    if (!(length > 0.01f && length < 100.0f) || m[4 * row + 3] != 0.0f) return false;
  }
  return m[15] == 1.0f;
}

// The world's surfaces' first vertex by their first index (WorldCheck), made once for each world record. The array's
// length is not read yet: the walk stops at kMaxWorldSurfaces or unreadable memory, and the first surface with an
// index wins (what lies past the array's end comes later).
uint32_t g_surface_map_world = 0;
std::unordered_map<uint32_t, uint32_t> g_surface_first_vertex;

void MapWorldSurfaces(const uint8_t* base, uint32_t world) {
  if (world == g_surface_map_world) return;
  g_surface_map_world = world;
  g_surface_first_vertex.clear();
  const uint32_t surfaces = Load32(base, world + kWorldSurfaces);
  if (!Readable(surfaces)) return;
  for (uint32_t i = 0; i < kMaxWorldSurfaces; ++i) {
    const uint32_t s = surfaces + kWorldSurfaceBytes * i;
    if (!Readable(s + kWorldSurfaceBytes)) break;
    g_surface_first_vertex.emplace(Load32(base, s + 0x0Cu), Load32(base, s + 0x04u));
  }
}

// [waw-decomp-waw] 2026-11-11 11:00: the check of one lit draw of the world's vertices (surface types 0 and 2), record
// only: which index buffer it uses and whether its address is 4-byte aligned, its declaration type and streams
// (0x82441B78 sets stream 0 alone through 0x82433038, or with the layers' second stream and a third one through
// 0x82441AA0 / 0x82433118), whether the stream's offset is the batch's first surface's first vertex x 44 (found by the
// draw's first index), and how many of its triangles have two corners alike when read as before 11:05 and now.
void WorldCheck(const uint8_t* base, uint32_t prim, uint32_t index_buffer, uint32_t offset, uint32_t first_index,
                uint32_t triangles, uint32_t surface_type, Frame& f) {
  WorldCheckCounts& c = f.world_check;
  const uint32_t address_word = Load32(base, index_buffer + kIndexBufferAddress);
  ++(surface_type == kWorldSurfaceType ? c.draws : c.brush_draws);
  c.triangles += triangles;
  c.unaligned += (address_word & 3u) != 0;
  const uint32_t world = Load32(base, kWorldPointer);
  if (Readable(world) && index_buffer == world + kWorldIndexBuffer) {
    ++c.own_buffer;
  } else if (c.other_buffer++ == 0) {
    c.first_other_buffer = index_buffer;
  }
  ++c.declaration_types[Load32(base, prim + kPrimDeclType)];
  const uint32_t stream1 = prim + kPrimStreams + kPrimStreamBytes;
  c.stream1 += Load32(base, stream1 + 4u) != 0;
  c.stream2 += Load32(base, stream1 + kPrimStreamBytes + 4u) != 0;
  if (surface_type == kWorldSurfaceType && Readable(world)) {
    MapWorldSurfaces(base, world);
    if (auto found = g_surface_first_vertex.find(first_index); found != g_surface_first_vertex.end()) {
      ++(offset == found->second * kWorldStride ? c.offset_same : c.offset_differs);
    } else {
      ++c.surface_not_found;
    }
  }
  if ((Load32(base, index_buffer) >> 31) != 0) {  // 32-bit indices: none seen in the world's draws
    ++c.wide;
    return;
  }
  const uint32_t before = (address_word & 0x1FFFFFFCu) + 2u * first_index;
  const uint32_t now = FirstIndexAddress(address_word, false, first_index);
  auto degenerate = [&](uint32_t at) {
    const uint32_t a = GpuU16(base, at), b = GpuU16(base, at + 2u), d = GpuU16(base, at + 4u);
    return a == b || b == d || a == d;
  };
  for (uint32_t t = 0; t < triangles; ++t) {
    c.degenerate_before += degenerate(before + 6u * t);
    c.degenerate_now += degenerate(now + 6u * t);
  }
}

// [waw-decomp-waw] 2026-11-11 round 3: the Xenos 3D tiling (tiles of 32 x 32 x 4 texels): texel (x, y, z)'s byte offset
// from the texture's start, pitch and height in texels (rounded up to 32 here), log2_bytes the texel's size (2: 4
// bytes). Call of Duty 2's TiledOffset3D (recomp_cod2/src/game/native_side.cpp, after the SDK's
// texture_util::GetTiledOffset3D), the same steps.
int32_t TiledOffset3D(int32_t x, int32_t y, int32_t z, uint32_t pitch, uint32_t height, uint32_t log2_bytes) {
  pitch = (pitch + 31u) & ~31u;
  height = (height + 31u) & ~31u;
  const int32_t macro_outer =
      ((y >> 4) + (z >> 2) * static_cast<int32_t>(height >> 4)) * static_cast<int32_t>(pitch >> 5);
  const int32_t macro = ((((x >> 5) + macro_outer) << (log2_bytes + 6)) & 0xFFFFFFF) << 1;
  const int32_t micro = (((x & 7) + ((y & 6) << 2)) << (log2_bytes + 6)) >> 6;
  const int32_t offset_outer = ((y >> 3) + (z >> 2)) & 1;
  const int32_t offset1 = offset_outer + ((((x >> 3) + (offset_outer << 1)) & 3) << 1);
  const int32_t offset2 =
      ((macro + (micro & ~15)) << 1) + (micro & 15) + ((z & 3) << (log2_bytes + 6)) + ((y & 1) << 4);
  int32_t address = (offset1 & 1) << 3;
  address += (offset2 >> 6) & 7;
  address <<= 3;
  address += offset1 & ~1;
  address <<= 2;
  address += offset2 & ~511;
  address <<= 3;
  address += offset2 & 63;
  return address;
}

// [waw-decomp-waw] 2026-11-11 round 3: a model's light, as the game's lit model pixel shaders take it. Read in the mod
// tools' compiled PC shaders (raw/shader_bin, d3d9dis.py on the PC): "lp_sun"-kind ps_3_0_022bfc47 (s4
// modelLightingSampler, c5 lightingLookupScale, c17 sunPosition, c18 sunDiffuse) does
//     n = normalize(normal); L = tex3D(s4, v3 + n / max(|n.x|, |n.y|, |n.z|) x lightingLookupScale)
//     light = 2 x L.rgb + L.a x saturate(dot(sunPosition, n)) x sunDiffuse; pixel = color map x corner color x light
// with v3 the model's place in the texture (vertex c8, baseLightingCoords; code constant 0x3B); the "lprobe" kind
// without a normal (ps_3_0_00d0a0a3) reads it at the place alone. As Call of Duty 2's static models' light volume
// (its VolumeLightAt), each model is taken to own a 2 x 2 x 2 block whose middle is its place, the lookup reaching
// the eight texels' centers along the eight diagonals: the light from eight directions, red, green and blue, and in
// alpha the share of the sun that reaches the model from there. The texture is "$model_lighting" (code texture 3, a
// 3D 8_8_8_8 one the game fills on the CPU: R_AllocModelLightingGlobal 0x82434018 makes its tiled layout's table).
// Its place: for the five callers that write the placement into the command stream (kPlacedModelDrawReturns), one
// packet before it (kStreamLightingCoordsBefore), else Direct3D's copy of the vertex register; a place outside 0..1
// is not taken. False (and counted) when the block can't be read: the flat stand-in then.
bool ModelLightAt(const uint8_t* base, uint32_t device, uint32_t pass, uint32_t stream_registers, MeshDraw& m,
                  ModelLightCounts& counts) {
  // a code sampler argument holds its number in the low half of its second word (run waw-decomp-waw-r3d1's log of an
  // "lp_amb_sun" pass: 4/4/00000003, the model lighting texture in slot 4; code constants hold theirs in the high
  // half: 3/8/003B0001, the place in c8)
  int slot = -1;
  ForEachArgument(base, pass, [&](uint32_t arg_type, uint32_t destination, uint32_t word1) {
    if (slot < 0 && arg_type == kArgCodeSampler && (word1 & 0xFFFFu) == kCodeTextureModelLighting && destination < 16)
      slot = static_cast<int>(destination);
  });
  int place_register = RegisterOf(base, pass, kArgCodeVertexConst, kCodeBaseLightingCoords);
  // run waw-decomp-waw-r3c1 found neither (it read the sampler's number from the high half): the pass's arguments are
  // logged once when one is missing, and the texture is then taken from the first sampler argument whose texture is a
  // 3D one (the model lighting texture is the only 3D texture a lit model reads), the place from c8
  const bool by_number = slot >= 0 && place_register >= 0;
  static bool logged_arguments = false;
  if (!by_number && !logged_arguments) {
    logged_arguments = true;
    std::string list;
    ForEachArgument(base, pass, [&](uint32_t arg_type, uint32_t destination, uint32_t word1) {
      char text[32];
      std::snprintf(text, sizeof text, " %u/%u/%08X", arg_type, destination, word1);
      list += text;
    });
    REXLOG_INFO("waw: native side: a model pass's arguments (type/destination/second word), ps \"{}\":{}",
                NameOf(base, Load32(base, pass + kPassPixelShader)), list.empty() ? " none" : list);
  }
  if (slot < 0) {
    ForEachArgument(base, pass, [&](uint32_t arg_type, uint32_t destination, uint32_t) {
      std::array<uint32_t, 6> found{};
      if (slot < 0 && (arg_type == kArgCodeSampler || arg_type == kArgMaterialSampler) && destination < 16 &&
          DeviceTexture(base, device, destination, found) && ((found[5] >> 9) & 3u) == 2)
        slot = static_cast<int>(destination);
    });
  }
  if (std::array<uint32_t, 6> found{};  // and else slot 4, where the capture saw it
      slot < 0 && DeviceTexture(base, device, 4, found) && ((found[5] >> 9) & 3u) == 2)
    slot = 4;
  if (place_register < 0) place_register = 8;
  counts.found_by_search += !by_number;
  std::array<uint32_t, 6> fetch{};
  if (slot < 0 || slot >= 16) {
    ++counts.no_sampler;
    return false;
  }
  if (!DeviceTexture(base, device, uint32_t(slot), fetch)) {
    ++counts.no_texture;
    return false;
  }
  const int32_t size[3] = {static_cast<int32_t>(fetch[2] & 0x7FFu) + 1,
                           static_cast<int32_t>((fetch[2] >> 11) & 0x7FFu) + 1,
                           static_cast<int32_t>((fetch[2] >> 22) & 0x3FFu) + 1};
  // a 3D texture (dimension, word 5 bits 9-10: 2), 8_8_8_8 (format 6) read as 0xAARRGGBB (endian 2), as Call of
  // Duty 2's light volume
  const bool volume = ((fetch[5] >> 9) & 3u) == 2 && (fetch[1] & 0x3Fu) == 6 && ((fetch[1] >> 6) & 3u) == 2;
  static bool logged_texture = false;
  if (!logged_texture) {
    logged_texture = true;
    REXLOG_INFO("waw: native side: the model lighting texture (slot {}): fetch {:08X} {:08X} {:08X} {:08X} {:08X} "
                "{:08X}: {}x{}x{}, format {}, endian {}, {}, dimension {}; {}", slot, fetch[0], fetch[1], fetch[2],
                fetch[3], fetch[4], fetch[5], size[0], size[1], size[2], fetch[1] & 0x3Fu, (fetch[1] >> 6) & 3u,
                (fetch[0] >> 31) ? "tiled" : "linear", (fetch[5] >> 9) & 3u, volume ? "read" : "not read (not as "
                "expected)");
  }
  if (!volume) {
    ++counts.not_volume;
    return false;
  }
  auto inside = [](const float p[4]) {
    return p[0] > 0.0f && p[0] < 1.0f && p[1] > 0.0f && p[1] < 1.0f && p[2] > 0.0f && p[2] < 1.0f;
  };
  float stream_place[4] = {}, device_place[4] = {};
  const bool have_stream = Readable(stream_registers) && Readable(stream_registers - kStreamLightingCoordsBefore);
  for (uint32_t k = 0; k < 4; ++k) {
    if (have_stream)
      stream_place[k] = LoadF32(base, stream_registers - kStreamLightingCoordsBefore + 4u * k);
    device_place[k] = LoadF32(base, device + kDeviceVertexConstants + 16u * uint32_t(place_register) + 4u * k);
  }
  const bool by_stream = have_stream && inside(stream_place);
  // [waw-decomp] 2026-12-08 stale W-5: a placed caller (stream_registers set) writes c8 into the command stream and
  // leaves the device's copy to whichever model wrote it last (CoD4 does the same: unlit, cod4_native_side.cpp)
  if (!by_stream && stream_registers != 0 && REXCVAR_GET(waw_native_model_light_strict)) {
    ++counts.strict_unlit;
    return false;
  }
  const float* place = by_stream ? stream_place : device_place;
  if (!by_stream && !inside(device_place)) {
    ++counts.outside;
    return false;
  }
  ++(by_stream ? counts.from_stream : counts.from_device);
  // the eight texels whose centers are around the place (a block's middle lies on texel borders)
  const uint32_t pitch = std::max(((fetch[0] >> 22) & 0x1FFu) * 32u, static_cast<uint32_t>(size[0]));
  const uint32_t at = fetch[1] & 0x1FFFF000u;
  const bool tiled = (fetch[0] >> 31) != 0;
  int32_t low[3];
  float part[3];
  for (int k = 0; k < 3; ++k) {
    const float texel = place[k] * static_cast<float>(size[k]) - 0.5f;
    low[k] = static_cast<int32_t>(std::floor(texel));
    part[k] = texel - static_cast<float>(low[k]);
  }
  uint32_t words[8] = {};
  for (int corner = 0; corner < 8; ++corner) {
    int32_t xyz[3];
    for (int k = 0; k < 3; ++k) xyz[k] = std::clamp(low[k] + ((corner >> k) & 1), 0, size[k] - 1);
    const int32_t offset = tiled ? TiledOffset3D(xyz[0], xyz[1], xyz[2], pitch, uint32_t(size[1]), 2)
                                 : ((xyz[2] * size[1] + xyz[1]) * static_cast<int32_t>(pitch) + xyz[0]) * 4;
    words[corner] = GpuU32(base, at + static_cast<uint32_t>(offset));
    m.light_texels[corner][0] = static_cast<float>((words[corner] >> 16) & 0xFFu) / 255.0f;
    m.light_texels[corner][1] = static_cast<float>((words[corner] >> 8) & 0xFFu) / 255.0f;
    m.light_texels[corner][2] = static_cast<float>(words[corner] & 0xFFu) / 255.0f;
    m.light_texels[corner][3] = static_cast<float>(words[corner] >> 24) / 255.0f;
  }
  static int logged = 0;
  if (logged < 6) {  // the first few, to check the place and the block
    ++logged;
    REXLOG_INFO("waw: native side: a model's light: place {:.5f} {:.5f} {:.5f} {:.5f} from the {} (stream copy {:.5f} "
                "{:.5f} {:.5f}, device c{} {:.5f} {:.5f} {:.5f}); texel parts {:.2f} {:.2f} {:.2f}; texels {:08X} "
                "{:08X} {:08X} {:08X} {:08X} {:08X} {:08X} {:08X}", place[0], place[1], place[2], place[3],
                by_stream ? "command stream" : "device", stream_place[0], stream_place[1], stream_place[2],
                place_register, device_place[0], device_place[1], device_place[2], part[0], part[1], part[2],
                words[0], words[1], words[2], words[3], words[4], words[5], words[6], words[7]);
  }
  return true;
}

// [waw-decomp-waw] 2026-11-11 round 3: the world's layered materials (declaration types 3, 4 and 7: two color maps, the
// second's coordinates through stream 1, 12 bytes a vertex; 77 draws a frame in run r2c1). Record only, the first few
// over the run: the Direct3D declaration's elements (13 words of header, then 12 bytes an element: stream and
// offset, type, method and usage), stream 1, the first corner's words there and its color, and the material's
// samplers. The PC's "lm_b0c0b1c1" pixel shader (ps_3_0_050b38e1) mixes them: layer 0 = colorMap x colorTint where
// its alpha x v2.x >= 1/2 (else black), then lerp(layer 0, colorMapSampler1 at v2.zw x colorTint1, its alpha x
// v2.y), times the lightmaps' light and the sun as "lm_sun". What v2 is made of (the corners' weights and second
// coordinates) is what this log is for.
void LogLayer(const uint8_t* base, uint32_t state, const MeshDraw& m) {
  static int logged = 0;
  if (logged >= 3) return;
  ++logged;
  const uint32_t prim = state + kStatePrim;
  const uint32_t type = Load32(base, prim + kPrimDeclType);
  const uint32_t declarations = Load32(base, m.pass + kPassDeclaration);
  const uint32_t declaration = Readable(declarations) ? Load32(base, declarations + 4u + 4u * (type & 15u)) : 0;
  std::string elements;
  for (uint32_t i = 0; i < 12 && Readable(declaration); ++i) {
    const uint32_t e = declaration + 13u * 4u + 12u * i;
    const uint32_t word0 = Load32(base, e);
    if ((word0 >> 16) == 0xFFu || (word0 >> 16) > 15u) break;  // the list's end
    char text[48];
    std::snprintf(text, sizeof text, " s%u+%u:%06X/%08X", word0 >> 16, word0 & 0xFFFFu, Load32(base, e + 4u),
                  Load32(base, e + 8u));
    elements += text;
  }
  const uint32_t stream1 = prim + kPrimStreams + kPrimStreamBytes;
  const uint32_t stride1 = Load32(base, stream1), buffer1 = Load32(base, stream1 + 4u);
  const uint32_t offset1 = Load32(base, stream1 + 8u);
  std::string words;
  if (Readable(buffer1) && stride1 > 0 && stride1 <= 64 && !m.used.empty()) {
    const uint32_t at = (Load32(base, buffer1 + kVertexBufferFetch) & 0x1FFFFFFCu) + offset1 + m.used[0] * stride1;
    for (uint32_t k = 0; k < stride1 / 4; ++k) {
      char word[12];
      std::snprintf(word, sizeof word, " %08X", GpuU32(base, at + 4u * k));
      words += word;
    }
  }
  std::string samplers;
  const uint32_t count = Load8(base, m.material + kMaterialTextureCount);
  const uint32_t table = Load32(base, m.material + kMaterialTextures);
  ForEachArgument(base, m.pass, [&](uint32_t arg_type, uint32_t destination, uint32_t hash) {
    if (arg_type != kArgMaterialSampler) return;
    uint32_t semantic = 255;
    for (uint32_t i = 0; i < count && Readable(table); ++i)
      if (const uint32_t entry = table + kMaterialTextureBytes * i; Load32(base, entry) == hash)
        semantic = Load8(base, entry + 7);
    char text[40];
    std::snprintf(text, sizeof text, " slot %u %08X (semantic %u)", destination, hash, semantic);
    samplers += text;
  });
  REXLOG_INFO("waw: native side: a layered world draw: declaration type {}, material \"{}\", technique \"{}\", vs "
              "\"{}\" ps \"{}\"; elements:{}; stream 1 stride {} at {:08X} + {}, corner {}:{}; its color {:08X}; "
              "samplers:{}",
              type, NameOf(base, m.material), NameOf(base, Load32(base, state + kStateTechnique)),
              NameOf(base, Load32(base, m.pass + kPassVertexShaders + 4u * (type & 15u))),
              NameOf(base, Load32(base, m.pass + kPassPixelShader)), elements.empty() ? " none" : elements, stride1,
              buffer1, offset1, m.used.empty() ? 0u : m.used[0], words.empty() ? " none" : words,
              m.used.empty() ? 0u : GpuU32(base, m.vertices + m.used[0] * m.stride + 0x10u),
              samplers.empty() ? " none" : samplers);
}

// [waw-decomp-waw] 2026-11-11 round 4: a material constant's four numbers by its name, from the material's constant
// table (kMaterialConstants: 32 bytes an entry, the name's hash, the name's first 12 characters, four floats): the
// literal the game hands the pixel shader for a material constant argument (type 6). False, out untouched, when the
// material has none of that name or its numbers are not plausible (outside -64..64).
bool MaterialConstant(const uint8_t* base, uint32_t material, const char* name, float out[4]);

// [waw-decomp/waw2] 2026-11-24 round 10: a stand-in for still water ("water_l_sun"), whose own shader ngl_vk doesn't
// have yet: one color for a material, without the scene behind it and without ripples. The material's waterColor and
// waterSkyColor are mixed by its fresnel (envMapParms) for water seen at a low angle, |N . V| = 0.35. Material constant
// names are kept in 12 bytes (MaterialConstant), so "waterSkyColor" is looked up as "waterSkyColo". False (drawn as any
// other surface) when the constants aren't there.
bool WaterColorOf(const uint8_t* base, uint32_t material, uint32_t technique, float out[3]) {
  float body[4], sky[4], env[4];
  bool has_body = MaterialConstant(base, material, "waterColor", body);
  const bool has_sky = MaterialConstant(base, material, "waterSkyColo", sky);
  const bool has_env = MaterialConstant(base, material, "envMapParms", env);
  if (!has_body && !has_sky) return false;
  if (!has_body) std::memcpy(body, sky, sizeof body);
  if (!has_sky) std::memcpy(sky, body, sizeof sky);
  float fresnel = 0.5f;
  if (has_env) fresnel = std::clamp(std::exp(0.35f * env[2]) * env[1] + env[0], 0.0f, 1.0f);
  for (int k = 0; k < 3; ++k) out[k] = std::clamp(body[k] + (sky[k] - body[k]) * fresnel, 0.0f, 1.0f);
  static int logged = 0;
  if (logged < 8) {
    ++logged;
    REXLOG_INFO("waw: native side: still water \"{}\" ({}): waterColor {} {:.3f} {:.3f} {:.3f} {:.3f}, waterSkyColor {} "
                "{:.3f} {:.3f} {:.3f}, envMapParms {} {:.3f} {:.3f} {:.3f} {:.3f} -> fresnel {:.3f}, drawn as "
                "{:.3f} {:.3f} {:.3f}", NameOf(base, material), NameOf(base, technique),
                has_body ? "" : "(none)",
                body[0], body[1], body[2], body[3], has_sky ? "" : "(none)", sky[0], sky[1], sky[2],
                has_env ? "" : "(none)", env[0], env[1], env[2], env[3], fresnel, out[0], out[1], out[2]);
  }
  return true;
}

bool MaterialConstant(const uint8_t* base, uint32_t material, const char* name, float out[4]) {
  const uint32_t count = Load8(base, material + kMaterialConstantCount);
  const uint32_t table = Load32(base, material + kMaterialConstants);
  for (uint32_t i = 0; i < count && Readable(table) && Readable(table + 32u * i + 32u); ++i) {
    const uint32_t entry = table + 32u * i;
    char text[13] = {};
    std::memcpy(text, At(base, entry + 4u), 12);  // [waw-decomp/waw2] round 8: At
    if (std::strcmp(text, name) != 0) continue;
    float value[4];
    for (uint32_t k = 0; k < 4; ++k) {
      value[k] = LoadF32(base, entry + 0x10u + 4u * k);
      if (!std::isfinite(value[k]) || std::fabs(value[k]) > 64.0f) return false;
    }
    std::memcpy(out, value, sizeof value);
    return true;
  }
  return false;
}

// [waw-decomp-waw] 2026-11-11 round 3: a layered world draw's second layer, for drawing it again over the first
// (SetMeshes, LayerMeshFor). The PC's layered vertex shader (vs_3_0_1bf3bd57, one of the 1,758 that take COLOR0,
// TEXCOORD3 and TEXCOORD5) passes the pixel shader v2 = (the corner color's red and green, TEXCOORD3's two numbers):
// `mov o4.xy, v1` (COLOR0) and `mov o4.zw, v4.xy` (TEXCOORD3), o4 being TEXCOORD6, the pixel shader's v2. So the
// second layer is the material's other color map (a sampler argument whose texture has the color map's semantic, not
// named colorMap: B60D1850 in slot 4 in run r3c1) read at stream 1's TEXCOORD3, mixed in by the corner's green
// (times its own alpha, which ngl_vk's corner_alpha leaves out). Not drawn: the first layer's cut where its alpha x
// the corner's red is under 1/2 (black there before the mix). False when the draw has no such layer.
bool LayerOf(const uint8_t* base, uint32_t state, uint32_t device, MeshDraw& m) {
  const uint32_t prim = state + kStatePrim;
  const uint32_t type = Load32(base, prim + kPrimDeclType);
  const uint32_t declarations = Load32(base, m.pass + kPassDeclaration);
  const uint32_t declaration = Readable(declarations) ? Load32(base, declarations + 4u + 4u * (type & 15u)) : 0;
  int uv_offset = -1;  // TEXCOORD3 in stream 1: an element {stream << 16 | offset, type, method usage index ...}
  for (uint32_t i = 0; i < 12 && Readable(declaration) && uv_offset < 0; ++i) {
    const uint32_t e = declaration + 13u * 4u + 12u * i;
    const uint32_t word0 = Load32(base, e), word2 = Load32(base, e + 8u);
    if ((word0 >> 16) > 15u) break;  // the list's end
    if ((word0 >> 16) == 1u && ((word2 >> 16) & 0xFFu) == 5u && ((word2 >> 8) & 0xFFu) == 3u)
      uv_offset = static_cast<int>(word0 & 0xFFFFu);
  }
  const uint32_t stream1 = prim + kPrimStreams + kPrimStreamBytes;
  const uint32_t stride1 = Load32(base, stream1), buffer1 = Load32(base, stream1 + 4u);
  if (uv_offset < 0 || stride1 == 0 || stride1 > 64 || !Readable(buffer1)) return false;
  const uint32_t fetch1 = Load32(base, buffer1 + kVertexBufferFetch);
  if ((fetch1 & 3u) != 3u) return false;
  int slot = -1;
  const uint32_t count = Load8(base, m.material + kMaterialTextureCount);
  const uint32_t table = Load32(base, m.material + kMaterialTextures);
  ForEachArgument(base, m.pass, [&](uint32_t arg_type, uint32_t destination, uint32_t hash) {
    if (slot >= 0 || arg_type != kArgMaterialSampler || hash == kHashColorMap || destination >= 16) return;
    for (uint32_t i = 0; i < count && Readable(table); ++i)
      if (const uint32_t entry = table + kMaterialTextureBytes * i;
          Load32(base, entry) == hash && Load8(base, entry + 7) == kSemanticColorMap)
        slot = static_cast<int>(destination);
  });
  if (slot < 0 || !DeviceTexture(base, device, uint32_t(slot), m.layer_fetch)) return false;
  m.layer = true;
  m.layer_vertices = (fetch1 & 0x1FFFFFFCu) + Load32(base, stream1 + 8u);
  m.layer_stride = stride1;
  m.layer_uv_offset = static_cast<uint32_t>(uv_offset);
  // [waw-decomp-waw] 2026-11-11 round 4: the two tints (the PC's lm_b0c0b1c1, ps_3_0_050b38e1: c5 colorTint times the
  // first color map, c6 colorTint1 times the second) and the first layer's cut, which only the "b0c0" techniques make
  // (b: blended, cut where the first map's alpha x the tint's x the corner's red is under 1/2; r: replaced, uncut; run
  // r3c1's layered draws were all "lm_r0c0n0s0b1c1n1s1_nc_w_sm3_sco")
  MaterialConstant(base, m.material, "colorTint", m.tint);
  MaterialConstant(base, m.material, "colorTint1", m.layer_tint);
  m.layer_cut = NameOf(base, Load32(base, state + kStateTechnique)).find("b0c0") != std::string::npos;
  return true;
}

// A pass's arguments for the log: type/register/word of each.
std::string ArgumentsText(const uint8_t* base, uint32_t pass) {
  std::string arguments;
  ForEachArgument(base, pass, [&](uint32_t type, uint32_t destination, uint32_t word) {
    char text[32];
    std::snprintf(text, sizeof text, " %u/%u/%08X", type, destination, word);
    arguments += text;
  });
  return arguments;
}

// [waw-decomp-waw] 2026-11-11 round 4: record only, once: the sky pass's arguments (type/destination/its word), to
// see which matrices its vertex shader ("sky_noncubemap.hlsl*packed" in pel1a) takes.
void LogSkyArguments(const uint8_t* base, uint32_t pass) {
  // [waw-decomp/waw2] 2026-11-24 round 8 (draft): once for each of the first 6 sky passes, not only the first, so a
  // level's other skies (pby_fly's "transition": its skyTransition code constant, pixel c5 on the PC) show theirs
  static uint32_t seen[6] = {};
  static int count = 0;
  for (int i = 0; i < count; ++i)
    if (seen[i] == pass) return;
  if (count >= 6) return;
  seen[count++] = pass;
  REXLOG_INFO("waw: native side: the sky's pass arguments (type/register/word), ps \"{}\":{}",
              NameOf(base, Load32(base, pass + kPassPixelShader)), ArgumentsText(base, pass));
}

// Whether a pass reads one of the game's own pictures, by its number (kArgCodeSampler's, in the low half of its word).
bool SamplesPicture(const uint8_t* base, uint32_t pass, uint32_t code_texture) {
  bool found = false;
  ForEachArgument(base, pass, [&](uint32_t type, uint32_t, uint32_t word) {
    found = found || (type == kArgCodeSampler && (word & 0xFFFFu) == code_texture);
  });
  return found;
}

// The first few passes of a lamp's shadow casters that name no matrix this file knows: what they do name.
void LogCasterWithoutMatrices(const uint8_t* base, uint32_t pass) {
  static int logged = 0;
  if (logged++ < 3)
    REXLOG_INFO("waw: native side: a lamp's shadow caster without matrices; its pass's arguments (type/register/word):{}",
                ArgumentsText(base, pass));
}

// [waw-decomp-waw] 2026-11-11 round 6: the meshes' fingerprints (KeepMesh), a 32-bit word at a time: FNV-1a's step
// (xor, then multiply by its 64-bit prime) over words instead of bytes, and at the end SplitMix64's finish so that
// every bit of the words reaches every bit of the key.
constexpr uint64_t kFingerprintStart = 14695981039346656037ull;  // FNV-1a's offset basis

inline uint64_t MixWord(uint64_t key, uint32_t word) { return (key ^ word) * 1099511628211ull; }

inline uint64_t FinishKey(uint64_t key) {
  key = (key ^ (key >> 30)) * 0xBF58476D1CE4E5B9ull;
  key = (key ^ (key >> 27)) * 0x94D049BB133111EBull;
  return key ^ (key >> 31);
}

// The word `offset` bytes into a draw's vertex: from the draw's own copy when it has one (a skinned model's vertices
// change in the game's cache before the frame ends), else from the GPU's memory.
uint32_t VertexWord(const uint8_t* base, const MeshDraw& m, uint32_t vertex, uint32_t offset) {
  return m.skinned.Copied() ? m.skinned.Word(vertex, offset) : GpuU32(base, m.vertices + vertex * m.stride + offset);
}

// The same as a float.
float VertexFloat(const uint8_t* base, const MeshDraw& m, uint32_t vertex, uint32_t offset) {
  const uint32_t word = VertexWord(base, m, vertex, offset);
  float value;
  std::memcpy(&value, &word, sizeof value);
  return value;
}

// A skinned draw's fingerprint with its corners' positions: the game's skinning writes them into its cache each frame
// at the same place, so a mesh made from them is only good while they stay. For MeshFor (the check's pictures, and the
// window's when the frame has no more room for corners: SkinnedMeshFor).
uint64_t PositionsKey(const uint8_t* base, const MeshDraw& m) {
  uint64_t key = MixWord(MixWord(kFingerprintStart, m.vertices), m.stride);
  for (const uint32_t index : m.used) {
    key = MixWord(key, index);
    for (uint32_t k = 0; k < 3; ++k) key = MixWord(key, VertexWord(base, m, index, 4u * k));
  }
  return FinishKey(key);
}

// Whether the name a record starts with holds `part`, as NameOf(...).find(part) without making a copy (KeepMesh asks
// it of every draw's technique).
bool NameHolds(const uint8_t* base, uint32_t record, const char* part) {
  if (!Readable(record)) return false;
  const uint32_t address = Load32(base, record);
  if (!Readable(address) || !Readable(address + 128)) return false;
  const char* text = reinterpret_cast<const char*>(At(base, address));  // [waw-decomp/waw2] round 8
  const size_t length = strnlen(text, 128);
  if (length < 3 || length == 128) return false;
  for (size_t i = 0; i < length; ++i)
    if (text[i] < 0x20 || text[i] > 0x7E) return false;
  const size_t part_length = std::strlen(part);
  for (size_t i = 0; i + part_length <= length; ++i)
    if (std::memcmp(text + i, part, part_length) == 0) return true;
  return false;
}

// [waw-decomp/waw2] 2026-11-23 round 7: where World at War's Direct3D device keeps the alpha test it sends (the same
// shadow as Call of Duty 4's): RB_COLORCONTROL at device + 0x293C (bits 0-2 the function, bit 3 on), written by
// AlphaTestEnable 0x82356350 and AlphaFunc 0x82356810, and RB_ALPHA_REF at device + 0x2904, the reference byte x 1/255
// as a float, written by AlphaRef 0x823567B0. Only Direct3D's own functions store there (those three, and 0x82357900
// and 0x82357930 for RB_COLORCONTROL's other fields), and they write the device at once (the draw's flush only sends
// it), so at the game's draw the two words are that draw's.
constexpr uint32_t kDeviceColorControl = 0x293Cu;
constexpr uint32_t kDeviceAlphaRef = 0x2904u;

// Whether a pass's state adds its color to the picture: whole (ONE, ONE), or where no nearer layer has covered it yet
// (one less the picture's alpha, ONE). The mod tools' additive.sm gives the second to every added light pass; the
// console's files hold both. No material asks for the second by itself.
bool AddsToThePicture(uint32_t state_bits) {
  constexpr uint32_t kOne = 2, kInverseDestinationAlpha = 8, kAdd = 1;
  const uint32_t source = state_bits & 0xFu, destination = (state_bits >> 4) & 0xFu;
  return (source == kOne || source == kInverseDestinationAlpha) && destination == kOne &&
         ((state_bits >> 8) & 7u) == kAdd;
}

// The first few added light passes, whole.
void LogLightPass(const uint8_t* base, uint32_t state, const LightPass& pass) {
  static int logged[2] = {};
  int& so_far = logged[pass.kind() == LightPass::Kind::kSpot];
  if (so_far >= 3) return;
  ++so_far;
  REXLOG_INFO("waw: native side: an added light pass: technique type {} \"{}\", {} light at {:.1f} {:.1f} {:.1f} from "
              "the eye, reach {:.1f}, color {:.3f} {:.3f} {:.3f}", Load32(base, state + kStateTechniqueType),
              NameOf(base, Load32(base, state + kStateTechnique)),
              pass.kind() == LightPass::Kind::kSpot ? "a spot" : "an omni", pass.place()[0], pass.place()[1],
              pass.place()[2], pass.inverse_reach() > 0.0f ? 1.0f / pass.inverse_reach() : 0.0f, pass.color()[0],
              pass.color()[1], pass.color()[2]);
}

// Names the first few draws that leave nothing in the picture (KeepMesh).
void LogWritesNothing(const uint8_t* base, uint32_t state, uint32_t material) {
  static int so_far = 0;
  if (so_far >= 3) return;
  ++so_far;
  REXLOG_INFO("waw: native side: a draw that writes no color, alpha or depth isn't drawn: \"{}\", technique "
              "\"{}\", state {:08X} {:08X}", NameOf(base, material),
              NameOf(base, Load32(base, state + kStateTechnique)), Load32(base, state + kStateBits),
              Load32(base, state + kStateBits + 4u));
}

// Keeps one lit draw of a kept frame: the world's (44-byte vertices) or a model's (32-byte packed ones).
// direct_world: where the caller wrote the placement's four registers itself (static and rigid models), or 0.
// stream_registers: the same when it is in the command stream (kPlacedModelDrawReturns), for ModelLightAt, or 0.
// saved: a saved frame's draw (SavedFrame), whose record-only check (WorldCheck) is done. [waw-decomp-waw] round 5
// source: the source state, or 0. lamp_map: the lamp's shadow map the draw goes into, or LampShadowMaps::kNone for a
// draw of the picture; of a caster only its shape, its place and the holes in it are kept.
void KeepMesh(const uint8_t* base, uint32_t source, uint32_t state, uint32_t arguments, uint32_t surface_type,
              uint32_t technique_type, uint32_t direct_world, uint32_t stream_registers, bool saved, uint32_t lamp_map,
              Frame& f) {
  const bool caster = lamp_map != LampShadowMaps::kNone;
  if ((caster ? f.lamp_casters : f.meshes).size() >= kMaxMeshDraws) {
    ++f.dropped;
    return;
  }
  const uint32_t prim = state + kStatePrim;
  const uint32_t device = Load32(base, prim + kPrimDevice);
  const uint32_t index_buffer = Load32(base, prim + kPrimIndexBuffer);
  const uint32_t stride = Load32(base, prim + kPrimStreams);
  const uint32_t buffer = Load32(base, prim + kPrimStreams + 4u), offset = Load32(base, prim + kPrimStreams + 8u);
  const uint32_t material = Load32(base, state + kStateMaterial), pass = Load32(base, state + kStatePass);
  const uint32_t triangles = Load32(base, arguments + 4u), first_index = Load32(base, arguments + 8u);
  if (!Readable(device) || !Readable(index_buffer) || !Readable(buffer) || !Readable(material) || !Readable(pass) ||
      triangles == 0 || triangles > kMaxMeshTriangles) {
    ++f.dropped;
    return;
  }
  const bool writes_nothing =
      DrawWrites(Load32(base, state + kStateBits), Load32(base, state + kStateBits + 4u)).Nothing();
  const bool cuts_out = writes_nothing && REXCVAR_GET(waw_native_cut_outs) &&
                        StencilUse(Load32(base, state + kStateBits + 4u)).MarksInside();
  if (writes_nothing && !cuts_out) {
    LogWritesNothing(base, state, material);
    ++f.writes_nothing;
    return;
  }
  const uint32_t vertex_fetch = Load32(base, buffer + kVertexBufferFetch);
  if ((vertex_fetch & 3u) != 3u) {  // not a vertex buffer's fetch constant
    ++f.dropped;
    return;
  }
  // the world's draws checked (record only) [waw-decomp-waw] 2026-11-11 11:00; on the saved frames only (round 5: it
  // reads every triangle's indices twice)
  if (saved && !caster && stride == kWorldStride &&
      (surface_type == kWorldSurfaceType || surface_type == kBrushModelSurfaceType))
    WorldCheck(base, prim, index_buffer, offset, first_index, triangles, surface_type, f);
  const int view_register = RegisterOf(base, pass, kArgCodeVertexConst, kCodeViewProjection);
  const int world_register = RegisterOf(base, pass, kArgCodeVertexConst, kCodeWorldMatrix);
  // [waw-decomp-waw] 2026-11-11 round 4: the sky's model is kept without those registers (LogSkyArguments says which
  // its pass has): its placement from its caller or none, the view-projection from the world's draws
  const bool sky = NameHolds(base, Load32(base, state + kStateTechnique), "sky");  // round 6: without a copy
  if (sky) LogSkyArguments(base, pass);
  if (!sky && (view_register < 0 || world_register < 0)) {
    if (caster) LogCasterWithoutMatrices(base, pass);
    ++f.no_matrices;
    return;
  }
  MeshDraw m;
  m.surface_type = surface_type;
  m.technique_type = technique_type;
  m.vertices = (vertex_fetch & 0x1FFFFFFCu) + offset;
  m.stride = stride;
  m.material = material;
  m.pass = pass;
  m.state_bits = Load32(base, state + kStateBits);
  const auto register_of = [&](uint32_t code_constant) {
    return RegisterOf(base, pass, kArgCodePixelConst, code_constant);
  };
  const auto register_value = [&](int pixel_register, int part) {
    return LoadF32(base, device + kDevicePixelConstants + 16u * uint32_t(pixel_register) + 4u * uint32_t(part));
  };
  m.light_pass = LightPass::Read(AddsToThePicture(m.state_bits), register_of, register_value,
                                 NameHolds(base, Load32(base, state + kStateTechnique), "_r0"));
  if (!sky && !caster && m.light_pass.kind() != LightPass::Kind::kOmni && REXCVAR_GET(waw_native_lamps))
    m.lamp = LampLight::Read(base, source, SamplesPicture(base, pass, kCodeTextureSpotShadowMap), register_of,
                             register_value);
  if (m.light_pass.IsOne()) {
    LogLightPass(base, state, m.light_pass);
    const bool spot = m.light_pass.kind() == LightPass::Kind::kSpot;
    if (spot ? !m.lamp.Drawable() : !m.light_pass.Drawable()) {
      ++(spot ? f.light_passes.spot_left_out : f.light_passes.unreadable);
      return;
    }
    ++(spot ? f.light_passes.spot : f.light_passes.omni);
  }
  m.state_bits1 = Load32(base, state + kStateBits + 4u);  // [acct2-bro] 2026-11-28 iw3fix1128 b2 (D1): GFXS1
  for (uint32_t k = 0; k < 4; ++k)  // [acct2-bro] 2026-11-28 iw3fix1128 b2 (D2): the viewport (SplitView)
    m.viewport[k] = static_cast<int32_t>(Load32(base, state + kStateViewport + 4u * k));
  m.color_control = Load32(base, device + kDeviceColorControl);  // [waw-decomp/waw2] 2026-11-23 round 7
  m.alpha_ref = LoadF32(base, device + kDeviceAlphaRef);
  m.device_alpha = true;
  m.sky = sky;
  m.sky_view_missing = view_register < 0;
  if (!sky && NameHolds(base, Load32(base, state + kStateTechnique), "water")) {  // round 10
    m.water = WaterColorOf(base, material, Load32(base, state + kStateTechnique), m.water_rgb);
  }
  if (sky) {
    // [waw-decomp/waw2] 2026-11-24 round 8 (draft): the material's uvScroll and the pass's gameTime (code constant
    // 0x12: the sky pass's vertex c22 in run r4b1, where the PC's sky shaders keep gameTime); none when either is
    // missing or not finite
    constexpr uint32_t kCodeGameTime = 0x12;
    float scroll[4] = {};
    const int time_register = RegisterOf(base, pass, kArgCodeVertexConst, kCodeGameTime);
    if (time_register >= 0 && MaterialConstant(base, material, "uvScroll", scroll)) {
      const float time = LoadF32(base, device + kDeviceVertexConstants + 16u * uint32_t(time_register) + 12u);
      // [waw-decomp/waw2] 2026-11-24 round 9: the product and its fraction in double (ZOMBIES-FIXES-2026-11-24.md
      // section 2): after hours of play gameTime is a large float and a float product keeps few bits below the point;
      // the input is still the game's float gameTime, so the scroll steps no finer than the game's own clock
      for (int k = 0; k < 2; ++k) {
        const double moved = static_cast<double>(scroll[k]) * static_cast<double>(time);
        m.uv_scroll[k] = std::isfinite(moved) ? static_cast<float>(moved - std::floor(moved)) : 0.0f;
      }
      static int logged_scroll = 0;  // (the transition's share is read below, with or without a scroll)
      if (logged_scroll < 3) {
        ++logged_scroll;
        REXLOG_INFO("waw: native side: the sky's scroll: uvScroll {:.5f} {:.5f}, gameTime.w {:.3f} (vertex c{})",
                    scroll[0], scroll[1], time, time_register);
      }
    }
    // the transition's share and second map: code constant 0x32 (the PC's table of code constants in CoDWaW.exe gives
    // skyTransition 0x32; its other entries checked there equal this file's: gameTime 0x12, fogConsts 0x2A), and the
    // material sampler that isn't the color map
    constexpr uint32_t kCodeSkyTransition = 0x32;
    if (const int share = RegisterOf(base, pass, kArgCodePixelConst, kCodeSkyTransition); share >= 0) {
      const float x = LoadF32(base, device + kDevicePixelConstants + 16u * uint32_t(share));
      int second = -1;
      ForEachArgument(base, pass, [&](uint32_t arg_type, uint32_t destination, uint32_t hash) {
        if (second < 0 && arg_type == kArgMaterialSampler && hash != kHashColorMap && destination < 16)
          second = static_cast<int>(destination);
      });
      if (std::isfinite(x) && second >= 0 && DeviceTexture(base, device, uint32_t(second), m.sky_second_fetch))
        m.sky_transition = std::clamp(x, 0.0f, 1.0f);
      static int logged_transition = 0;
      if (logged_transition < 3) {
        ++logged_transition;
        REXLOG_INFO("waw: native side: a transition sky: skyTransition {:.3f} (pixel c{}), its second map in slot {}",
                    x, share, second);
      }
    }
  }
  if (view_register >= 0)
    MatrixFrom(base, device + kDeviceVertexConstants + 16u * uint32_t(view_register), m.view_projection);
  // the placement: where the caller itself wrote it for the GPU, else the device's copy of the register (the sky
  // without either: none, its model around the eye)
  const bool direct = Readable(direct_world) && Readable(direct_world + 64u);
  if (direct || world_register >= 0) {
    MatrixFrom(base, direct ? direct_world : device + kDeviceVertexConstants + 16u * uint32_t(world_register),
               m.world);
  } else {
    for (int k = 0; k < 16; ++k) m.world[k] = (k % 5 == 0) ? 1.0f : 0.0f;
  }
  if (!SaneMatrix(m.world) || (!m.sky_view_missing && !SaneMatrix(m.view_projection)) ||
      !SanePlacement(m.world)) {
    ++f.no_matrices;
    return;
  }
  // the indices now, before the game moves on. From the buffer's exact address (FirstIndexAddress) [waw-decomp-waw]
  // 2026-11-11 11:05.
  // [waw-decomp-waw] 2026-11-11 round 6: read through one pointer when the whole run lies in the GPU's memory
  // (GpuPointer; else one GpuU16 / GpuU32 an index as before), and fingerprinted a word at a time (MixWord): the
  // shape's fingerprint (shape_key) over the stride and the indices, the draw's (key) over that and the vertices'
  // address, and for a skinned model drawn for the check's pictures alone (MeshFor), whose cache holds other corners
  // each frame, their positions too (PositionsKey). With the window's picture its corners are given frame by frame
  // (SkinnedMeshFor) and the positions aren't read here. Before, FNV-1a a byte made eight multiplies of every index
  // (two fingerprints) and twelve more of a skinned corner's, for the ~2,000 draws of a pel1a frame, in game time.
  const bool wide = (Load32(base, index_buffer) >> 31) != 0;
  const uint32_t first =
      FirstIndexAddress(Load32(base, index_buffer + kIndexBufferAddress), wide, first_index);
  const uint32_t index_count = 3u * triangles;
  m.used.resize(index_count);
  const size_t index_bytes = size_t{index_count} * (wide ? 4u : 2u);
  if (PhysicalRoom(first) >= index_bytes) {
    const uint8_t* p = GpuPointer(base, first);
    for (uint32_t i = 0; i < index_count; ++i, p += wide ? 4 : 2)
      m.used[i] = wide ? uint32_t{p[0]} << 24 | uint32_t{p[1]} << 16 | uint32_t{p[2]} << 8 | p[3]
                       : uint32_t{p[0]} << 8 | p[1];
  } else {
    for (uint32_t i = 0; i < index_count; ++i)
      m.used[i] = wide ? GpuU32(base, first + 4u * i) : GpuU16(base, first + 2u * i);
  }
  uint64_t shape = MixWord(kFingerprintStart, stride);
  for (const uint32_t index : m.used) shape = MixWord(shape, index);
  m.shape_key = FinishKey(shape);
  m.key = FinishKey(MixWord(shape, m.vertices));
  if (surface_type == kSkinnedSurfaceType) {
    m.skinned.Copy(base, m.vertices, stride, m.used);
    if (!NativeVulkanOn()) m.key = PositionsKey(base, m);
  }
  if (sky) {  // [waw-decomp-waw] 2026-11-11 round 4: how far its corners reach (SetMeshes scales it out)
    for (const uint32_t vertex_index : m.used) {
      float d2 = 0.0f;
      for (uint32_t k = 0; k < 3; ++k) {
        const float c = GpuF32(base, m.vertices + vertex_index * stride + 4u * k);
        d2 += c * c;
      }
      m.sky_radius = std::max(m.sky_radius, std::sqrt(d2));
    }
  }
  const int color_slot = ColorMapSlot(base, material, pass);
  if (color_slot >= 0) DeviceTexture(base, device, uint32_t(color_slot), m.color_fetch);
  if (caster) {
    m.lamp_map = lamp_map;
    f.lamp_shadow_maps[lamp_map].NoteCaster(m.key, m.world);
    f.lamp_casters.push_back(std::move(m));
    return;
  }
  const uint32_t custom = Load8(base, pass + kPassCustomSamplers);
  const bool world = stride == kWorldStride;
  if (world && (custom & 2u)) DeviceTexture(base, device, 2, m.sun_map_fetch);
  if (world && (custom & 4u)) DeviceTexture(base, device, 3, m.lightmap_fetch);
  const int sun_direction = RegisterOf(base, pass, kArgCodePixelConst, kCodeSunPosition);
  const int sun_color = RegisterOf(base, pass, kArgCodePixelConst, kCodeSunDiffuse);
  if (sun_direction >= 0 && sun_color >= 0) {
    m.sunlit = true;
    for (uint32_t k = 0; k < 3; ++k) {
      m.sun_direction[k] = LoadF32(base, device + kDevicePixelConstants + 16u * uint32_t(sun_direction) + 4u * k);
      m.sun_color[k] = LoadF32(base, device + kDevicePixelConstants + 16u * uint32_t(sun_color) + 4u * k);
    }
  }
  const int fog_color = RegisterOf(base, pass, kArgCodePixelConst, kCodeFogColor);
  for (uint32_t k = 0; k < 3 && fog_color >= 0; ++k)
    m.fog_color[k] = LoadF32(base, device + kDevicePixelConstants + 16u * uint32_t(fog_color) + 4u * k);
  // [waw-decomp-waw] 2026-11-11 round 4: the fog's numbers for the vertex shader (FogOf)
  if (const int fog = RegisterOf(base, pass, kArgCodeVertexConst, kCodeFogConsts);
      fog >= 0 && (fog_color >= 0 || m.light_pass.IsOne())) {
    m.fogged = true;  // an added light pass fades to black in the fog (its fogColor is the literal 0 0 0 0)
    for (uint32_t k = 0; k < 4; ++k)
      m.fog_consts[k] = LoadF32(base, device + kDeviceVertexConstants + 16u * uint32_t(fog) + 4u * k);
    static int logged_fog = 0;
    if (logged_fog < 2) {
      ++logged_fog;
      REXLOG_INFO("waw: native side: the fog: vertex c{} {:.6f} {:.6f} {:.4f} {:.5f}, pixel c{} (its color) {:.3f} "
                  "{:.3f} {:.3f}; surface type {}", fog, m.fog_consts[0], m.fog_consts[1], m.fog_consts[2],
                  m.fog_consts[3], fog_color, m.fog_color[0], m.fog_color[1], m.fog_color[2], surface_type);
    }
  }
  // [waw-decomp-waw] 2026-11-11 round 3: a model's own light (read now: the game fills the texture for this frame), and
  // the world's layered draws counted and the first few logged
  if (!world && !m.light_pass.IsOne())
    m.model_light = ModelLightAt(base, device, pass, stream_registers, m, f.model_light);
  if (const uint32_t layer_type = Load32(base, prim + kPrimDeclType);
      world && (layer_type == 3 || layer_type == 4 || layer_type == 7)) {
    ++f.model_light.layered;
    LogLayer(base, state, m);
    if (LayerOf(base, state, device, m)) {  // [waw-decomp-waw] 2026-11-11 round 4: counted, the first few logged
      ++f.model_light.layers_found;
      const bool tinted = m.tint[0] != 1.0f || m.tint[1] != 1.0f || m.tint[2] != 1.0f || m.tint[3] != 1.0f ||
                          m.layer_tint[0] != 1.0f || m.layer_tint[1] != 1.0f || m.layer_tint[2] != 1.0f ||
                          m.layer_tint[3] != 1.0f;
      f.model_light.tinted += tinted;
      f.model_light.cut += m.layer_cut;
      static int logged_tints = 0;
      if (logged_tints < 6) {
        ++logged_tints;
        REXLOG_INFO("waw: native side: a layered draw's tints: material \"{}\", technique \"{}\" (first layer {}): "
                    "colorTint {:.3f} {:.3f} {:.3f} {:.3f}, colorTint1 {:.3f} {:.3f} {:.3f} {:.3f}",
                    NameOf(base, m.material), NameOf(base, Load32(base, state + kStateTechnique)),
                    m.layer_cut ? "cut" : "not cut", m.tint[0], m.tint[1], m.tint[2], m.tint[3], m.layer_tint[0],
                    m.layer_tint[1], m.layer_tint[2], m.layer_tint[3]);
      }
    }
  }
  if (surface_type < kSurfaceTypes && g_samples[surface_type] < kSamples) {  // the first few whole, as a check
    ++g_samples[surface_type];
    const uint32_t v = m.vertices + m.used[0] * stride;
    const uint32_t declaration_type = Load32(base, prim + kPrimDeclType);
    auto size_of = [](const std::array<uint32_t, 6>& fetch) {
      return fetch[0] == 0 ? std::string("none")
                           : "format " + std::to_string(fetch[1] & 0x3Fu) + " " +
                                 std::to_string((fetch[2] & 0x1FFFu) + 1) + "x" +
                                 std::to_string(((fetch[2] >> 13) & 0x1FFFu) + 1);
    };
    std::string words;
    for (uint32_t k = 0; k < stride / 4 && k < 11; ++k) {
      char word[12];
      std::snprintf(word, sizeof word, " %08X", GpuU32(base, v + 4u * k));
      words += word;
    }
    REXLOG_INFO("waw: native side: sample: surface type {}, technique type {} \"{}\", material \"{}\", vs \"{}\" ps "
                "\"{}\"; {} triangles from index {}, stride {}, vertices at {:08X}, first indices {} {} {}; vertex "
                "{}:{}; state bits {:08X}; custom samplers {}; color map in slot {} ({}), lightmap {}, sun map {}; "
                "placement {} (c{}): rows ({:.3f} {:.3f} {:.3f}) ({:.3f} {:.3f} {:.3f}) ({:.3f} {:.3f} {:.3f}) "
                "({:.1f} {:.1f} {:.1f}); near {:.2f}; sun {} toward {:.3f} {:.3f} {:.3f} color {:.3f} {:.3f} {:.3f}",
                surface_type, technique_type, NameOf(base, Load32(base, state + kStateTechnique)),
                NameOf(base, material),
                NameOf(base, Load32(base, pass + kPassVertexShaders + 4u * (declaration_type & 15u))),
                NameOf(base, Load32(base, pass + kPassPixelShader)), triangles, first_index, stride, m.vertices,
                m.used[0], m.used[1], m.used[2], m.used[0], words, m.state_bits, custom, color_slot,
                size_of(m.color_fetch), size_of(m.lightmap_fetch), size_of(m.sun_map_fetch),
                direct ? "written by the caller" : "from the device", world_register, m.world[0], m.world[1],
                m.world[2], m.world[4], m.world[5], m.world[6], m.world[8], m.world[9], m.world[10], m.world[12],
                m.world[13], m.world[14], m.view_projection[14], m.sunlit ? "yes" : "no", m.sun_direction[0],
                m.sun_direction[1], m.sun_direction[2], m.sun_color[0], m.sun_color[1], m.sun_color[2]);
  }
  if (!m.sky_view_missing) {
    const float near_distance = m.view_projection[14];
    const DepthKind depth = UsualDepth(m.view_projection);
    // [acct2-bro] 2026-11-28 iw3fix1128 b2 (D1): ngl_vk's z = scale x (1 - the console's), so one of the console's
    // depth steps is `scale` of ngl_vk's (GameDepthState)
    if (depth == DepthKind::kScene || depth == DepthKind::kViewModel)
      m.depth_scale = kFarDistance / (kFarDistance - near_distance) / (depth == DepthKind::kViewModel ? 64.0f : 1.0f);
    if ((depth == DepthKind::kNotInfinite || depth == DepthKind::kNearOutOfRange) &&
        REXCVAR_GET(waw_debug_native_depth_skips))
      CountDepthSkip(base, material, Load32(base, state + kStateTechnique), depth, near_distance);
  }
  (cuts_out ? f.cut_out_draws : f.meshes).push_back(std::move(m));
}

// ---------------------------------------------------------------------------------------------------------------
// The helper thread: saves the native picture, then the game's own, and logs both names.

struct Job {
  uint64_t frame = 0;
  std::vector<uint8_t> rgba;  // the native picture, 4 bytes a pixel (red first)
  uint32_t width = 0, height = 0;
  std::string summary;  // what was drawn (without the word "to": the compare tool looks for " to <picture>")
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

// The picture's red, green and blue as a PNG (the compare tool takes the game's picture as a .png; lossless), its
// data in stored (uncompressed) deflate blocks, so it needs nothing beyond standard C++. Written to <file>.part, then
// renamed, so a half-written file never has the real name. (As Call of Duty 2's native_side.cpp writes it.)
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

// The game's own picture (the frame the GPU emulation last sent out), as waw_debug_screenshots reads it.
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
    REXLOG_WARN("waw: native side: frame {}: the native picture couldn't be saved ({})", job.frame, native.string());
    return;
  }
  std::string game = "not taken";
  rex::ui::RawImage image;
  if (CaptureGame(image)) {
    const std::string name = stem + "-game.png";
    if (WritePng(g_folder / name, image)) game = name;
  }
  REXLOG_INFO("waw: native side: frame {}: {} to {}; the game's own: {}", job.frame, job.summary, native.string(),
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
      REXLOG_WARN("waw: native side: frame {}: no helper to save it (started with the check off?)", job.frame);
      return;
    }
    g_jobs.push_back(std::move(job));
  }
  g_jobs_cv.notify_one();
}

#if defined(WAW_NGL_VK)
// ---------------------------------------------------------------------------------------------------------------
// ngl_vk

int g_state = 0;  // 0 not started, 1 ready, -1 failed (no more tries)

struct CachedTexture {
  std::array<uint32_t, 6> fetch{};
  uint32_t id = 0;  // ngl_vk's, 0 when it couldn't be decoded
};
std::unordered_map<uint32_t, CachedTexture> g_textures;  // by the texture's address (its fetch constant's)
std::map<std::string, int> g_failed;                     // why textures weren't decoded, and how many
constexpr size_t kMaxTextures = 1500;                    // ngl_vk has room for 2048
std::unordered_map<uint64_t, uint32_t> g_meshes;         // the meshes made so far, by MeshDraw::key
// the world's lightmaps as ngl_vk takes them, by the addresses of the two textures they are made from
// [acct2-bro] 2026-11-28 iw3fix1128 (A3): with both fetch constants, so other texels at the same addresses (another
// level's lightmaps) are made again (SameTexture), not drawn with the old ones
struct CachedLightmap {
  std::array<uint32_t, 6> fetch{}, sun_fetch{};
  uint32_t id = 0;
};
std::map<std::pair<uint32_t, uint32_t>, CachedLightmap> g_lightmaps;
// [waw-decomp-waw] 2026-11-11 round 4: the layers' color maps with their tint and cut (BakedTextureFor), by a
// fingerprint of the fetch constant, the tint and the cut
std::unordered_map<uint64_t, uint32_t> g_baked;
// [waw-decomp-waw] 2026-11-11 round 4: the sky boxes made so far (SkyBoxFor), by the sky cube's address: a mesh and a
// texture for each face
struct SkyBox {
  std::array<uint32_t, 6> meshes{}, faces{};
  bool made = false;
  std::array<uint32_t, 6> fetch{};  // [acct2-bro] 2026-11-28 iw3fix1128 (A3): the cube's, to know it again
};
std::unordered_map<uint32_t, SkyBox> g_sky_boxes;
// [waw-decomp-waw] 2026-11-11 round 5: the skinned models' triangles kept by their shape (SkinnedMeshFor), by
// MeshDraw::shape_key: its mesh (0 for a shape with too many corners) and in order the vertex each of its corners is
// made from, so a frame's corners are read without sorting the indices again
struct Shape {
  uint32_t mesh = 0;
  std::vector<uint32_t> order;
};
std::unordered_map<uint64_t, Shape> g_shapes;
uint64_t g_layer_corners = 0, g_layer_corners_dim = 0;  // the layers' corners made, and those with red under 0xFF
bool g_forget = false;  // ngl_vk ran out of room: forget everything before the next frame
uint32_t g_white = 0;   // a 1 x 1 white texture (WhiteTexture)
std::map<uint32_t, uint32_t> g_solid;  // [waw-decomp/waw2] round 10: one-color textures by color (SolidTexture)
bool g_logged_lightmap = false;

// [acct2-bro] 2026-11-28 iw3fix1128 (A1, A3): why everything is forgotten, and what the 600-frame "iw3fix" line
// reports: ngl_vk's textures in use and the most seen, textures made again under the same address (each leaks its
// old ngl_vk texture until the next forget: ngl_vk has no per-texture free), the forgets by cause, and the frames
// whose 2D was left out in part (the cap) or whole (refused).
struct IwFixCount {
  uint64_t frames = 0, remade = 0, forget_world = 0, forget_textures = 0, forget_other = 0;
  uint64_t frames_2d_capped = 0, frames_2d_dropped = 0;
  uint32_t textures_most = 0;
};
IwFixCount g_iwfix;
uint32_t g_2d_failures = 0;  // frames whose 2D failed to draw (the first 8 logged)
// [acct2-bro] 2026-11-28 iw3fix1128 (C8): the blended draws by how they went on (BlendFor), and the "less than"
// alpha tests drawn over a turned copy (AlphaTestOf), since the last 600-frame line
struct IwFixDraws {
  uint64_t alpha = 0, add = 0, one_one = 0, multiply = 0, premultiplied = 0, subtract = 0, turned = 0;
};
IwFixDraws g_iwfix_draws;
constexpr float kNoTint[4] = {1.0f, 1.0f, 1.0f, 1.0f};

// [acct2-bro] 2026-11-28 iw3fix1128 b2 (D1): the pass's depth state, GFXS1 (state + kStateBits + 4), as R_SetState
// (0x82432E68) hands it to the device: bit 0 depth write (0x82356A58), bit 1 no depth test (0x82356A18 takes its
// complement), bits 2-3 the depth function (by the table at 0x820AD1B4, the device's compare numbers: 0x82356A88),
// bits 4-5 the polygon offset n (R_SetPolygonOffset 0x82432DC8), bit 6 the stencil (0x824326F0). For n 1 and 2 the
// console's depth bias is -n x r_polygonOffsetBias x 2^-16 (0x82431440: twice that and no slope part when the byte
// at 0x84A84E99 is 0; else that and a slope part of -n x r_polygonOffsetScale), toward the eye as its depth is turned
// over. ngl_vk's z is the console's turned over and scaled (UsualDepth: z' = depth_scale x (1 - z)), so its move is
// n x bias x 2^-16 x (1 or 2) x depth_scale (negative: toward the eye), placed in the z column (z += move x w: exact,
// as SkyAtFarDepth), and the slope part is the decal pipelines' (ngl_vk_set_decal_depth_bias: one for every draw on
// them, so n 2's is n 1's). n 3 is the shadow maps' (the sm_ dvars), not drawn here: counted. A draw with an offset
// that writes no depth goes on as a decal (NGL_VK_BLEND_DECAL: in the game's order after the opaque world, not
// writing depth; an alpha-blended one NGL_VK_BLEND_DECAL_ALPHA); one that writes depth stays opaque (its offset
// alone keeps it in front of its wall, in any order). No depth test (bit 1, or the function ALWAYS): a draw that
// writes no depth in ngl_vk gets z = 0, which passes ngl_vk's LESS_OR_EQUAL everywhere; an opaque one keeps its
// depth (counted: it would hide everything after it). LESS and EQUAL are drawn as LESS_OR_EQUAL (counted).
constexpr uint32_t kGfxs1DepthWrite = DrawWrites::kDepth, kGfxs1NoDepthTest = 0x2u, kGfxs1DepthFunction = 0xCu;
constexpr uint32_t kGfxs1PolygonOffset = 0x30u, kGfxs1Stencil = 0x40u;
constexpr uint32_t kPolygonOffsetBiasDvar = 0x84E4B078u, kPolygonOffsetScaleDvar = 0x84E4B050u;  // dvar_s pointers
constexpr uint32_t kDvarCurrent = 0xCu;                // dvar_s: name +0, current +0xC (t4sp_types_x360.h)
constexpr uint32_t kPolygonOffsetSlope = 0x84A84E99u;  // 0: the bias doubled and no slope part (0x82431440)
constexpr uint32_t kDepthFunctions = 0x820AD1B4u;      // GFXS1 bits 2-3 -> the device's compare function
// the device's compare numbers (Xenos ZFUNC); IW3's own order of bits 2-3 when the table can't be read
enum : uint32_t { kCmpNever = 0, kCmpLess, kCmpEqual, kCmpLessEqual, kCmpGreater, kCmpNotEqual, kCmpGreaterEqual,
                  kCmpAlways };
constexpr uint32_t kIw3DepthFunctions[4] = {kCmpAlways, kCmpLess, kCmpEqual, kCmpLessEqual};

struct GameOffset {
  bool known = false;  // both dvars found under their names
  float bias = 0.0f, scale = 0.0f;
  bool slope = false;
  uint32_t functions[4] = {};
};

GameOffset ReadGameOffset(const uint8_t* base) {
  GameOffset g;
  const uint32_t bias = Load32(base, kPolygonOffsetBiasDvar), scale = Load32(base, kPolygonOffsetScaleDvar);
  if (Readable(bias) && Readable(scale) && GuestText(base, Load32(base, bias)) == "r_polygonOffsetBias" &&
      GuestText(base, Load32(base, scale)) == "r_polygonOffsetScale") {
    g.bias = LoadF32(base, bias + kDvarCurrent);
    g.scale = LoadF32(base, scale + kDvarCurrent);
    g.known = std::isfinite(g.bias) && std::isfinite(g.scale) && std::fabs(g.bias) <= 64.0f &&
              std::fabs(g.scale) <= 64.0f;
  }
  g.slope = Load8(base, kPolygonOffsetSlope) != 0;
  for (uint32_t k = 0; k < 4; ++k) {
    g.functions[k] = Load32(base, kDepthFunctions + 4u * k);
    if (g.functions[k] > kCmpAlways) g.functions[k] = kIw3DepthFunctions[k];
  }
  static std::string logged;  // once, and again when any of it changes
  char text[200];
  std::snprintf(text, sizeof text, "%s, r_polygonOffsetBias %.3f, r_polygonOffsetScale %.3f, the slope byte %u, depth "
                "functions %u %u %u %u", g.known ? "found" : "not found", g.bias, g.scale, g.slope ? 1u : 0u,
                g.functions[0], g.functions[1], g.functions[2], g.functions[3]);
  if (logged != text) {
    logged = text;
    REXLOG_INFO("waw: native side: iw3fix: the polygon offset's dvars {}", text);
  }
  return g;
}

// [acct2-bro] 2026-11-28 iw3fix1128 b2 (D2): split screen's 3D, Call of Duty 4's SplitView (cod4_native_side.cpp,
// [cod4-r19]) on World at War's viewport. The viewport is at state + 0x116C (x, y, width, height): 0x82430000.c's
// R_SetViewport-like function compares the four words there with the ones asked (lines 1727-1728) and stores them
// (1731-1734); the state's setup sets 0, 0 and the target's size there (860-863), and the device's SetViewport
// (0x82431170) is handed state + 0x116C (line 1390): the same place as Call of Duty 4's state + 0xA5C by the same
// layout. split_screen::ViewPlaces moves each draw
// into its view's place and cuts it to that. Not here yet: Call of Duty
// 4's SplitJoin / SplitKeep (its 360 draws one player a frame; whether World at War does is logged by SplitCensus).
extern uint32_t g_target_width, g_target_height;               // ngl_vk's target (below)

// The places of the frame's views, which are the viewports of its world draws. [split-detail] 2026-12-22: from the size
// the game draws its scene at now, 1280 x 720 or the console's 1024 x 600 (game_draw_size).
split_screen::ViewPlaces PlacesOfViews(const std::vector<MeshDraw>& meshes) {
  const f2::DrawSizes game = f2::DrawSizesNow();
  split_screen::ViewPlaces places({game.scene_width, game.scene_height},
                                  {static_cast<int32_t>(g_target_width), static_cast<int32_t>(g_target_height)});
  for (const MeshDraw& m : meshes)
    if (m.stride == kWorldStride) places.Add(m.viewport);
  return places;
}

// The frame's viewports (logged when the set changes) and how many draws were placed since the last 600-frame
// line
struct SplitCensus {
  std::string last;
  uint64_t frames_split = 0, placed = 0;
};
SplitCensus g_split;

// the draws by their depth state since the last 600-frame line
struct DecalCensus {
  uint64_t by_offset[4] = {}, moved = 0, to_decal = 0, to_decal_alpha = 0, kept_opaque = 0, kept_blend = 0;
  uint64_t unplaced = 0;         // n 1 or 2 with the game's own depth (no depth_scale) or the dvars not found
  uint64_t opaque_no_write = 0;  // opaque, no offset, writing no depth on the console: drawn as decals (b2 run 2)
  uint64_t no_test = 0, no_test_honored = 0, always = 0, always_honored = 0, less = 0, equal = 0, never = 0;
  uint64_t stencil = 0;
  float most_move = 0.0f;
};
DecalCensus g_decals;

// d's depth as the game's pass has it (above); the move given (0: none)
float GameDepthState(const MeshDraw& m, const GameOffset& g, ngl_vk_mesh_draw& d) {
  DecalCensus& c = g_decals;
  const uint32_t s1 = m.state_bits1;
  const uint32_t n = (s1 & kGfxs1PolygonOffset) >> 4;
  const bool writes = (s1 & kGfxs1DepthWrite) != 0, opaque = d.alpha != NGL_VK_ALPHA_BLEND;
  const uint32_t function = g.functions[(s1 & kGfxs1DepthFunction) >> 2];
  const bool untested = (s1 & kGfxs1NoDepthTest) != 0;
  ++c.by_offset[n];
  c.stencil += (s1 & kGfxs1Stencil) != 0;
  if (untested) ++c.no_test;
  else if (function == kCmpAlways) ++c.always;
  else if (function == kCmpEqual) ++c.equal;
  else if (function == kCmpLess || function == kCmpGreater) ++c.less;
  else if (function == kCmpNever) ++c.never;
  float move = 0.0f;
  if (n == 1 || n == 2) {
    if (!g.known || !(m.depth_scale > 0.0f)) {
      ++c.unplaced;
    } else {
      move = float(n) * g.bias * (1.0f / 65536.0f) * (g.slope ? 1.0f : 2.0f) * m.depth_scale;
      for (int i = 0; i < 4; ++i) d.view_projection[4 * i + 2] += move * d.view_projection[4 * i + 3];
      ++c.moved;
      c.most_move = std::max(c.most_move, std::fabs(move));
      if (opaque && !writes) {
        d.decal_alpha = d.alpha;  // opaque or alpha-tested (its cut kept: MESH_ALPHA_TEST)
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
    // [acct2-bro] 2026-11-28 iw3fix1128 b2 (D1, run 2): runs w-chain and k-chain found no draw with an offset in
    // World at War (pel1a, see1, ber1) or Call of Duty 4 (killhouse, bog_a), and about 13 opaque draws a frame in
    // World at War that write no depth (none in Call of Duty 4): drawn as the game draws them, not writing depth,
    // after the opaque world in the game's order (NGL_VK_BLEND_DECAL), not over it in any order writing depth
    ++c.opaque_no_write;
    d.decal_alpha = d.alpha;
    d.alpha = NGL_VK_ALPHA_BLEND;
    d.blend = NGL_VK_BLEND_DECAL;
  }
  if ((untested || function == kCmpAlways) && d.alpha == NGL_VK_ALPHA_BLEND) {
    for (int i = 0; i < 4; ++i) d.view_projection[4 * i + 2] = 0.0f;
    ++(untested ? c.no_test_honored : c.always_honored);
  }
  return move;
}

// waw_debug_native_decal_order: the wrong-order counter. The opaque world triangles that write depth and have no
// offset (the walls) are kept by their plane (in the world draws' eye-relative space, through their world matrix);
// each offset world triangle (a decal, at most 4096) whose middle lies on a wall triangle of the same plane (normals
// within 0.26 degrees, 0.02 units off it at most, inside its edges) is compared there: clip z over w in float, as the
// GPU takes it, for the decal (its view-projection without and with the move) and for the wall (at the point of its
// plane under the decal's middle). Behind: the decal's z over the wall's, which LESS_OR_EQUAL drops; tied: equal (a
// pixel the order decides). A model of the GPU's sums, not its interpolation: it shows the rounding the move clears.
struct OrderDraw {
  const MeshDraw* m = nullptr;
  float world[16] = {}, before[16] = {}, after[16] = {};
  bool wall = false;
  float move = 0.0f;
};

void DecalOrder(const uint8_t* base, const std::vector<OrderDraw>& draws, uint64_t frame) {
  struct Triangle {
    float e[3][3];
    double n[3], d;
    const OrderDraw* o;
  };
  auto corner = [&](const OrderDraw& o, uint32_t index, float out[3]) {
    const uint32_t v = o.m->vertices + index * o.m->stride;
    const float p[3] = {GpuF32(base, v), GpuF32(base, v + 4u), GpuF32(base, v + 8u)};
    for (int k = 0; k < 3; ++k)
      out[k] = p[0] * o.world[k] + p[1] * o.world[4 + k] + p[2] * o.world[8 + k] + o.world[12 + k];
  };
  auto make = [&](const OrderDraw& o, size_t t, Triangle& tri) {
    for (int k = 0; k < 3; ++k) corner(o, o.m->used[3 * t + k], tri.e[k]);
    double a[3], b[3];
    for (int k = 0; k < 3; ++k) a[k] = double(tri.e[1][k]) - tri.e[0][k], b[k] = double(tri.e[2][k]) - tri.e[0][k];
    tri.n[0] = a[1] * b[2] - a[2] * b[1], tri.n[1] = a[2] * b[0] - a[0] * b[2], tri.n[2] = a[0] * b[1] - a[1] * b[0];
    const double length = std::sqrt(tri.n[0] * tri.n[0] + tri.n[1] * tri.n[1] + tri.n[2] * tri.n[2]);
    if (!(length > 1e-6) || !std::isfinite(length)) return false;
    int big = 0;  // the plane turned so that its largest part is positive (a decal and its wall may wind apart)
    for (int k = 1; k < 3; ++k) big = std::fabs(tri.n[k]) > std::fabs(tri.n[big]) ? k : big;
    const double sign = tri.n[big] < 0.0 ? -1.0 : 1.0;
    for (int k = 0; k < 3; ++k) tri.n[k] *= sign / length;
    tri.d = tri.n[0] * tri.e[0][0] + tri.n[1] * tri.e[0][1] + tri.n[2] * tri.e[0][2];
    tri.o = &o;
    return true;
  };
  auto key = [](const Triangle& t, int64_t step) {
    uint64_t k = static_cast<uint64_t>(std::llround(t.d / 2.0) + step) & 0xFFFFFu;
    for (int i = 0; i < 3; ++i) k = k << 12 | (static_cast<uint64_t>(std::llround(t.n[i] * 64.0) + 2048) & 0xFFFu);
    return k;
  };
  auto zw = [](const float vp[16], const float p[3]) {
    const float z = p[0] * vp[2] + p[1] * vp[6] + p[2] * vp[10] + vp[14];
    const float w = p[0] * vp[3] + p[1] * vp[7] + p[2] * vp[11] + vp[15];
    return z / w;
  };
  std::unordered_map<uint64_t, std::vector<Triangle>> walls;
  size_t wall_count = 0, decal_count = 0, on_wall = 0, behind_before = 0, tied_before = 0, behind_after = 0;
  size_t tied_after = 0;
  double least_margin = 1e30;  // the smallest (wall - decal) with the move, in moves
  for (const OrderDraw& o : draws) {
    if (!o.wall) continue;
    for (size_t t = 0; 3 * t + 2 < o.m->used.size() && wall_count < 300000; ++t) {
      Triangle tri;
      if (make(o, t, tri)) walls[key(tri, 0)].push_back(tri), ++wall_count;
    }
  }
  for (const OrderDraw& o : draws) {
    if (o.wall) continue;  // run 2: also the no-depth-write draws drawn as decals (no move)
    for (size_t t = 0; 3 * t + 2 < o.m->used.size() && decal_count < 4096; ++t) {
      Triangle tri;
      if (!make(o, t, tri)) continue;
      ++decal_count;
      float middle[3];
      for (int k = 0; k < 3; ++k) middle[k] = (tri.e[0][k] + tri.e[1][k] + tri.e[2][k]) / 3.0f;
      const Triangle* found = nullptr;
      for (int64_t step = -1; step <= 1 && found == nullptr; ++step) {
        const auto bucket = walls.find(key(tri, step));
        if (bucket == walls.end()) continue;
        for (const Triangle& w : bucket->second) {
          const double along = w.n[0] * tri.n[0] + w.n[1] * tri.n[1] + w.n[2] * tri.n[2];
          const double off = w.n[0] * middle[0] + w.n[1] * middle[1] + w.n[2] * middle[2] - w.d;
          if (along < 0.99999 || std::fabs(off) > 0.02) continue;
          bool inside = true;  // the middle inside the wall triangle's three edges (in its plane)
          for (int k = 0; k < 3 && inside; ++k) {
            const float* p = w.e[k];
            const float* q = w.e[(k + 1) % 3];
            const double e[3] = {double(q[0]) - p[0], double(q[1]) - p[1], double(q[2]) - p[2]};
            const double r[3] = {middle[0] - double(p[0]), middle[1] - double(p[1]), middle[2] - double(p[2])};
            const double c[3] = {e[1] * r[2] - e[2] * r[1], e[2] * r[0] - e[0] * r[2], e[0] * r[1] - e[1] * r[0]};
            inside = c[0] * w.n[0] + c[1] * w.n[1] + c[2] * w.n[2] >= 0.0;
          }
          if (!inside) {  // the other winding
            inside = true;
            for (int k = 0; k < 3 && inside; ++k) {
              const float* p = w.e[k];
              const float* q = w.e[(k + 1) % 3];
              const double e[3] = {double(q[0]) - p[0], double(q[1]) - p[1], double(q[2]) - p[2]};
              const double r[3] = {middle[0] - double(p[0]), middle[1] - double(p[1]), middle[2] - double(p[2])};
              const double c[3] = {e[1] * r[2] - e[2] * r[1], e[2] * r[0] - e[0] * r[2], e[0] * r[1] - e[1] * r[0]};
              inside = c[0] * w.n[0] + c[1] * w.n[1] + c[2] * w.n[2] <= 0.0;
            }
          }
          if (inside) {
            found = &w;
            break;
          }
        }
      }
      if (found == nullptr) continue;
      ++on_wall;
      const double off = found->n[0] * middle[0] + found->n[1] * middle[1] + found->n[2] * middle[2] - found->d;
      float under[3];
      for (int k = 0; k < 3; ++k) under[k] = static_cast<float>(middle[k] - off * found->n[k]);
      const float wall_z = zw(found->o->after, under);
      const float before = zw(o.before, middle), after = zw(o.after, middle);
      behind_before += before > wall_z;
      tied_before += before == wall_z;
      behind_after += after > wall_z;
      tied_after += after == wall_z;
      if (o.move != 0.0f) least_margin = std::min(least_margin, (double(wall_z) - after) / std::fabs(double(o.move)));
    }
  }
  REXLOG_INFO("waw: native side: frame {}: iw3fix decal order: {} wall triangles, {} decal triangles (offset or no "
              "depth write), {} of them on a coplanar wall triangle; behind their wall without the offset {} (tied "
              "{}), with it {} (tied {}); the smallest margin {:.3f} of the move", frame, wall_count, decal_count,
              on_wall, behind_before, tied_before, behind_after, tied_after, on_wall ? least_margin : 0.0);
}

// [acct2-bro] 2026-11-28 iw3fix1128 (A3): the world the game has loaded, as SideFrameEnd sees it at every swap (any
// thread). R_LoadWorld (0x82419D48) sets 0x84A84C20 = DB_FindXAssetHeader(GfxWorld, name) and 0x823F9370 sets it to
// 0 when the world is let go; a GfxWorld asset starts with its name ("maps/pel1a.d3dbsp"). A world seen with
// another name, at another address, or again after a swap that saw none is a new world: everything ngl_vk holds is
// forgotten before the next drawn frame, because every cache here is keyed by guest addresses, which the next
// level's assets reuse (the lightmaps by address alone until this round).
struct WorldSeen {
  bool known = false;   // a world was seen since the start
  bool absent = false;  // a swap saw none since then
  bool changed = false; // forget before the next drawn frame
  uint32_t address = 0;
  std::string name, was;
  uint64_t changes = 0;
};
WorldSeen g_world;

// The two fetch constants name the same texels as the decoders read them (DecodeFetch, DecodeLevelsFetch read word 0
// bits 0-1 and 22-31, word 1 bits 0-7 and 12-28, word 2, word 3 bits 1-12, word 4 bits 6-9, word 5 bits 11-28, all
// inside these masks), so one ngl_vk texture serves both: what differs is how it is sampled (clamps, filters, LOD
// bias, anisotropy, border), which ngl_vk's one sampler doesn't honor, and the address's top three bits (0x00000000
// and 0xA0000000 mirror the same physical memory). Call of Duty 4's SameTexture (its rounds 14 and 16: one texture
// bound with two sampler states, made again at each change, filled ngl_vk's 2048), the masks unchanged.
bool SameTexture(const std::array<uint32_t, 6>& a, const std::array<uint32_t, 6>& b) {
  constexpr uint32_t kWord0 = 0xFFC003FFu;  // tiled, pitch, signs, type (not the clamps 10-18 or rf mode 19-21)
  constexpr uint32_t kWord1 = 0x1FFFFFFFu;  // format, endian, request size, stacked, clamp policy, base address
  constexpr uint32_t kWord3 = 0x00001FFEu;  // the swizzle (not the filters or exp adjust)
  constexpr uint32_t kWord4 = 0x000003FCu;  // the first and last level (not the LOD bias or anisotropy)
  constexpr uint32_t kWord5 = 0x1FFFFE00u;  // the mip address, packed mips, dimension (not the border or aniso bias)
  return (a[0] & kWord0) == (b[0] & kWord0) && (a[1] & kWord1) == (b[1] & kWord1) && a[2] == b[2] &&
         (a[3] & kWord3) == (b[3] & kWord3) && (a[4] & kWord4) == (b[4] & kWord4) && (a[5] & kWord5) == (b[5] & kWord5);
}

// [waw-decomp] 2026-12-14 movies: the movie's picture. The "cinematic" pass samples the Bink decoder's planes as
// code textures (its sampler arguments of type 4, the code texture's number in the low half of the second word): Y,
// Cr, Cb and A, numbered in that order (as the engine's code textures are), so sorted by number they are the planes.
// Checked: three or four found, Cr and Cb the same size and none larger than Y. The pass's arguments
// and the planes' formats and sizes are logged once.
bool MoviePlanes(const uint8_t* base, uint32_t device, uint32_t pass, std::array<std::array<uint32_t, 6>, 4>& planes) {
  if (!Readable(device)) return false;
  std::vector<std::pair<uint32_t, uint32_t>> samplers;  // (code texture number, slot)
  ForEachArgument(base, pass, [&](uint32_t arg_type, uint32_t destination, uint32_t word1) {
    if (arg_type == kArgCodeSampler && destination < 16) samplers.emplace_back(word1 & 0xFFFFu, destination);
  });
  std::sort(samplers.begin(), samplers.end());
  planes = {};
  uint32_t found = 0;
  for (const auto& s : samplers) {
    if (found < 4 && DeviceTexture(base, device, s.second, planes[found])) ++found;
  }
  auto width = [](const std::array<uint32_t, 6>& f) { return (f[2] & 0x1FFFu) + 1u; };
  auto height = [](const std::array<uint32_t, 6>& f) { return ((f[2] >> 13) & 0x1FFFu) + 1u; };
  const bool ok = found >= 3 && width(planes[1]) == width(planes[2]) && height(planes[1]) == height(planes[2]) &&
                  width(planes[1]) <= width(planes[0]) && height(planes[1]) <= height(planes[0]);
  static bool logged = false;
  if (!logged) {
    logged = true;
    std::string list, sizes;
    ForEachArgument(base, pass, [&](uint32_t arg_type, uint32_t destination, uint32_t word1) {
      char text[32];
      std::snprintf(text, sizeof text, " %u/%u/%08X", arg_type, destination, word1);
      list += text;
    });
    for (uint32_t i = 0; i < found; ++i) {
      char text[64];
      std::snprintf(text, sizeof text, " [format %u, %ux%u, swizzle %03X]", planes[i][1] & 0x3Fu, width(planes[i]),
                    height(planes[i]), (planes[i][3] >> 1) & 0xFFFu);
      sizes += text;
    }
    REXLOG_INFO("waw: native side: movie: the cinematic pass's arguments (type/destination/second word):{}; planes "
                "found {}:{}; {}", list.empty() ? " none" : list, found, sizes.empty() ? " none" : sizes,
                ok ? "drawn" : "not drawn (not Y, Cr, Cb)");
  }
  if (!ok) planes = {};
  return ok;
}

// The decoded channel a one-byte plane's value lands in: the fetch constant's swizzle picks the source channel 0
// (the byte) for some of x, y, z, w; DecodeFetch writes them as blue, green, red, alpha.
int PlaneChannel(const std::array<uint32_t, 6>& fetch) {
  const uint32_t swizzle = (fetch[3] >> 1) & 0xFFFu;
  static constexpr int kOut[4] = {2, 1, 0, 3};
  for (int k = 0; k < 4; ++k)
    if (((swizzle >> (3 * k)) & 7u) == 0) return kOut[k];
  return 2;
}

struct Movie {
  uint32_t id = 0, width = 0, height = 0;
  std::array<uint32_t, 6> y{};
  uint64_t pictures = ~uint64_t{0};
  uint64_t converted = 0, failed = 0;
  double ms = 0.0, upload_ms = 0.0;
  std::vector<uint8_t> planes[4], bgra;  // kept, so a picture allocates nothing
};
Movie g_movie;

// ngl_vk's texture of the movie's picture: the planes made one BGRA picture (ITU-R BT.601, video range: Bink's), made
// again only when the decoder has made a new picture or the planes moved; one texture, rewritten (ngl_vk_texture_rewrite).
uint32_t MovieTexture(const uint8_t* base, const std::array<std::array<uint32_t, 6>, 4>& planes) {
  const uint64_t pictures = waw::BinkPicturesSoFar();
  if (g_movie.id && g_movie.y == planes[0] && g_movie.pictures == pictures) return g_movie.id;
  const auto start = std::chrono::steady_clock::now();
  std::vector<uint8_t>(&pix)[4] = g_movie.planes;
  uint32_t w[4] = {}, h[4] = {}, stride[4] = {};
  std::string why;
  for (int i = 0; i < 4; ++i) {
    if (planes[i][0] == 0) continue;
    if (ReadBytePlane(base, planes[i], pix[i], w[i], h[i], stride[i])) continue;
    std::vector<uint8_t> bgra;  // not a plain one-byte plane: the general way, then its one channel
    w[i] = h[i] = 0;
    if (!DecodeFetch(base, planes[i], bgra, w[i], h[i], why)) {
      w[i] = h[i] = 0;
      if (i == 3) continue;  // no alpha: opaque
      if (g_movie.failed++ == 0) REXLOG_INFO("waw: native side: movie: plane {} not read ({})", i, why);
      return g_movie.id;  // the last picture, or none
    }
    stride[i] = w[i];
    pix[i].resize(size_t(w[i]) * h[i]);
    const int channel = PlaneChannel(planes[i]);
    for (size_t k = 0; k < pix[i].size(); ++k) pix[i][k] = bgra[4 * k + channel];
  }
  const uint32_t width = w[0], height = h[0];
  if (width == 0 || height == 0 || w[1] == 0 || h[1] == 0) return g_movie.id;
  const bool alpha = w[3] == width && h[3] == height;
  std::vector<uint8_t>& bgra = g_movie.bgra;
  bgra.resize(size_t(width) * height * 4u);
  std::vector<int> row_cr(width), row_cb(width);  // the chroma of a row, each value for the columns it covers
  uint32_t have = ~0u;
  for (uint32_t y = 0; y < height; ++y) {
    const uint32_t yc = uint32_t(uint64_t(y) * h[1] / height);
    if (yc != have) {
      have = yc;
      const uint8_t *cr = &pix[1][size_t(yc) * stride[1]], *cb = &pix[2][size_t(yc) * stride[2]];
      for (uint32_t x = 0; x < width; ++x) {
        const uint32_t xc = uint32_t(uint64_t(x) * w[1] / width);
        row_cr[x] = int(cr[xc]) - 128;
        row_cb[x] = int(cb[xc]) - 128;
      }
    }
    const uint8_t* luma = &pix[0][size_t(y) * stride[0]];
    const uint8_t* a = alpha ? &pix[3][size_t(y) * stride[3]] : nullptr;
    uint8_t* out = &bgra[size_t(y) * width * 4u];
    const int *cr = row_cr.data(), *cb = row_cb.data();
    for (uint32_t x = 0; x < width; ++x) {
      const int c = 298 * (int(luma[x]) - 16) + 128;
      const int blue = (c + 516 * cb[x]) >> 8, green = (c - 100 * cb[x] - 208 * cr[x]) >> 8,
                red = (c + 409 * cr[x]) >> 8;
      out[4 * x + 0] = static_cast<uint8_t>(std::min(std::max(blue, 0), 255));
      out[4 * x + 1] = static_cast<uint8_t>(std::min(std::max(green, 0), 255));
      out[4 * x + 2] = static_cast<uint8_t>(std::min(std::max(red, 0), 255));
      out[4 * x + 3] = 255;
    }
    if (a)
      for (uint32_t x = 0; x < width; ++x) out[4 * x + 3] = a[x];
  }
  const double made_ms = MillisecondsSince(start);
  if (g_movie.id && g_movie.width == width && g_movie.height == height &&
      ngl_vk_texture_rewrite(g_movie.id, bgra.data(), width, height) == 0) {
  } else {
    if (g_movie.id) ngl_vk_texture_free(g_movie.id);
    g_movie.id = ngl_vk_texture(bgra.data(), width, height);
    g_movie.width = width, g_movie.height = height;
    if (g_movie.id == 0 && NativeVulkanOn()) g_forget = true;  // no room: everything forgotten before the next frame
  }
  g_movie.y = planes[0];
  g_movie.pictures = pictures;
  g_movie.ms += made_ms;
  g_movie.upload_ms += MillisecondsSince(start) - made_ms;
  if (g_movie.converted > 0 && g_movie.converted % 300 == 0) {
    REXLOG_INFO("waw: native side: movie: {} pictures so far, {:.2f} ms each over the last 300 to make, {:.2f} ms to "
                "hand to ngl_vk", g_movie.converted, g_movie.ms / 300.0, g_movie.upload_ms / 300.0);
    g_movie.ms = g_movie.upload_ms = 0.0;
  }
  if (g_movie.converted++ == 0)
    REXLOG_INFO("waw: native side: movie: the first picture, {}x{} (Cr/Cb {}x{}, alpha {}), texture {}", width,
                height, w[1], h[1], alpha ? "yes" : "no", g_movie.id);
  return g_movie.id;
}

void ForgetAll() {
  ngl_vk_forget();
  g_textures.clear();
  g_meshes.clear();
  g_lightmaps.clear();
  g_baked.clear();
  g_sky_boxes.clear();
  g_shapes.clear();  // [waw-decomp-waw] 2026-11-11 round 5
  g_white = 0;
  g_solid.clear();  // round 10
  g_frame.sea.ForgetMeshes();
  g_movie.id = 0;  // [waw-decomp] 2026-12-14 movies
  g_forget = false;
}

// [waw-decomp-waw] 2026-11-11 round 5: the textures decoded, and those found decoded already under another sampler's
// words (SamePicture), since the last cost line (WindowCost); record only.
struct TextureCount {
  uint64_t decoded = 0, reused = 0;
};
TextureCount g_texture_count;

// [waw-decomp-waw] 2026-11-11 round 5: two fetch constants of the same picture: the same address, format and byte
// order (word 1), size (word 2) and smaller levels and dimension (word 5), and the same type, pitch and tiling in
// word 0 (bits 0-1 and 22-31). What may differ is how it is sampled: word 0's clamp and sign bits, words 3 and 4
// (filters, level bias). With the window's picture every frame is drawn, and run r5c1 ran out of texture room every
// ~200 frames in the level (3 forgets in 600); the likely cause, a texture sampled two ways made again at each change
// of the constant, is what this takes away (counted in the cost line).
// [acct2-bro] 2026-11-28 iw3fix1128 (A1): SamePicture is now SameTexture (above), Call of Duty 4's masks.

// ngl_vk's texture for a fetch constant, decoded once (again when the constant changes); 0 when it can't be.
uint32_t TextureFor(const uint8_t* base, const std::array<uint32_t, 6>& fetch) {
  if (fetch[0] == 0) return 0;
  const uint32_t address = fetch[1] & 0x1FFFF000u;
  auto found = g_textures.find(address);
  if (found != g_textures.end() && found->second.fetch == fetch) return found->second.id;
  // round 5: with the window's picture, the same picture sampled another way is the texture made already
  // [acct2-bro] 2026-11-28 iw3fix1128 (A1): by SameTexture, in the check pictures too (SamePicture compared word 1
  // whole, so a texture bound through the 0xA0000000 mirror was made again each time, and it didn't compare the
  // swizzle or the levels, which the decoders read)
  if (found != g_textures.end() && SameTexture(found->second.fetch, fetch)) {
    ++g_texture_count.reused;
    return found->second.id;
  }
  if (found != g_textures.end()) ++g_iwfix.remade;  // its old ngl_vk texture stays until the next forget
  ++g_texture_count.decoded;
  if (g_textures.size() >= kMaxTextures) g_forget = true;  // forgotten before the next frame (meshes would go too)
  CachedTexture& cached = g_textures[address];
  cached.fetch = fetch;
  cached.id = 0;
  std::vector<uint8_t> bgra;
  uint32_t width = 0, height = 0;
  std::string why;
  if (DecodeFetch(base, fetch, bgra, width, height, why)) {
    std::vector<std::vector<uint8_t>> levels;  // with the game's own smaller levels when they can be read
    DecodeLevelsFetch(base, fetch, levels);
    std::vector<const void*> pictures{bgra.data()};
    for (const auto& level : levels) pictures.push_back(level.data());
    cached.id = ngl_vk_texture_levels(pictures.data(), static_cast<uint32_t>(pictures.size()), width, height);
    if (cached.id == 0) why = "ngl_vk has no room";
    // [waw-decomp-waw] 2026-11-11 round 5: with the window's picture nothing else forgets (SkinnedMeshFor), so the
    // textures of the menus and the loading screen stayed until ngl_vk's room for textures was full (run r5b1: the
    // flamethrower and the HUD's icons drawn without theirs): everything is forgotten before the next frame
    if (cached.id == 0 && NativeVulkanOn()) g_forget = true;
  }
  if (cached.id == 0 && g_failed[why]++ == 0)
    REXLOG_INFO("waw: native side: the texture at {:08X} not drawn ({}); its color alone is (further ones not "
                "logged)", address, why);
  return cached.id;
}

// [waw-decomp-waw] 2026-11-11 round 4: a layered draw's color map with its tint, and for a cut first layer ("b0c0")
// the cut. ngl_vk multiplies a texture by no color of the draw's, and its lightmapped draws can't make a pixel black
// where the alpha is low (its alpha test lets what is behind show), so both are made into a copy of the texture, each
// level: red, green and blue x the tint's, alpha x the tint's; cut: black and opaque where that alpha is under 1/2
// (the shader compares the filtered alpha x the corner's red: here each texel before filtering, the red taken as 1:
// every layered corner logged in r3c1 had red 0xFF, and LayerMeshFor counts those that don't). The plain texture
// (TextureFor) when the tint is 1 1 1 1 and nothing is cut. Made once for each texture, tint and cut.
// [acct2-bro] 2026-11-28 iw3fix1128 (C8): two more copies: `opaque`, every texel's alpha 1 (a ONE + ONE blend, which
// adds the color whatever its alpha, drawn with ngl_vk's add, behind + color x alpha; Call of Duty 2's 4z9), and
// `turned`, every texel's alpha 1 - alpha (a "less than" alpha test drawn as ngl_vk's "at or above": AlphaTestOf).
uint32_t BakedTextureFor(const uint8_t* base, const std::array<uint32_t, 6>& fetch, const float tint[4], bool cut,
                         bool opaque = false, bool turned = false) {
  if (!cut && !opaque && !turned && tint[0] == 1.0f && tint[1] == 1.0f && tint[2] == 1.0f && tint[3] == 1.0f)
    return TextureFor(base, fetch);
  if (fetch[0] == 0) return 0;
  uint64_t key = 14695981039346656037ull;  // FNV-1a over the fetch constant, the tint and the cut
  auto mix = [&key](uint32_t word) {
    for (int b = 0; b < 4; ++b) key = (key ^ ((word >> (8 * b)) & 0xFFu)) * 1099511628211ull;
  };
  for (const uint32_t word : fetch) mix(word);
  for (int k = 0; k < 4; ++k) {
    uint32_t bits;
    std::memcpy(&bits, &tint[k], 4);
    mix(bits);
  }
  mix(cut ? 1u : 0u);
  mix((opaque ? 2u : 0u) | (turned ? 4u : 0u));  // [acct2-bro] 2026-11-28 iw3fix1128 (C8)
  if (auto found = g_baked.find(key); found != g_baked.end()) return found->second;
  uint32_t& id = g_baked[key];
  id = 0;
  std::vector<uint8_t> bgra;
  uint32_t width = 0, height = 0;
  std::string why;
  if (!DecodeFetch(base, fetch, bgra, width, height, why)) return 0;
  std::vector<std::vector<uint8_t>> levels;
  DecodeLevelsFetch(base, fetch, levels);
  uint64_t texels = 0, cut_texels = 0;
  auto bake = [&](std::vector<uint8_t>& pixels, bool count) {
    for (size_t i = 0; i + 3 < pixels.size(); i += 4) {
      const float alpha = pixels[i + 3] / 255.0f * tint[3];
      for (int k = 0; k < 3; ++k)  // blue, green, red (DecodeFetch's order): the tint's third, second, first
        pixels[i + k] = static_cast<uint8_t>(std::clamp(pixels[i + k] * tint[2 - k] + 0.5f, 0.0f, 255.0f));
      const bool hidden = cut && alpha < 0.5f;
      if (hidden) {
        pixels[i] = 0;
        pixels[i + 1] = 0;
        pixels[i + 2] = 0;
      }
      pixels[i + 3] = cut || opaque ? 255 : static_cast<uint8_t>(std::clamp(alpha * 255.0f + 0.5f, 0.0f, 255.0f));
      if (turned) pixels[i + 3] = static_cast<uint8_t>(255 - pixels[i + 3]);  // [acct2-bro] 2026-11-28 iw3fix1128
      texels += count;
      cut_texels += count && hidden;
    }
  };
  bake(bgra, true);
  for (auto& level : levels) bake(level, false);
  std::vector<const void*> pictures{bgra.data()};
  for (const auto& level : levels) pictures.push_back(level.data());
  id = ngl_vk_texture_levels(pictures.data(), static_cast<uint32_t>(pictures.size()), width, height);
  if (id == 0) g_forget = true;
  static int logged = 0;
  if (logged < 6 && !opaque && !turned) {
    ++logged;
    REXLOG_INFO("waw: native side: a layer's color map made with its tint {:.3f} {:.3f} {:.3f} {:.3f}{}: {}x{}, {} "
                "of {} texels cut", tint[0], tint[1], tint[2], tint[3], cut ? " and cut" : "", width, height,
                cut_texels, texels);
  }
  return id;
}

// [waw-decomp-waw] 2026-11-11 round 4: how much of a texture's alpha is under one, for the second layers (their own
// alpha is part of their share in the game's shader; ngl_vk's corner_alpha leaves it out): the average alpha of the
// top level, 0 to 255, or -1 when it can't be read. Record only (SetMeshes logs the first few second layers').
double AverageAlpha(const uint8_t* base, const std::array<uint32_t, 6>& fetch) {
  std::vector<uint8_t> bgra;
  uint32_t width = 0, height = 0;
  std::string why;
  if (fetch[0] == 0 || !DecodeFetch(base, fetch, bgra, width, height, why) || bgra.empty()) return -1.0;
  double sum = 0.0;
  for (size_t i = 3; i < bgra.size(); i += 4) sum += bgra[i];
  return sum / double(bgra.size() / 4);
}

// [waw-decomp-waw] 2026-11-11 round 4: the fog, as ngl_vk can draw it. The world's layered vertex shader (PC
// vs_3_0_1bf3bd57, fogConsts in c21; read with d3d9dis.py, its instructions 29-47) makes the share of the color kept:
//     h = c21.x x (the corner's height above the eye) + 0.000001, F = (1 - 2^-h) / h (F = 1 when |height| <= 0.01
//     or c21.x <= 0), kept = min(2^(c21.w - c21.y x c21.z x F x the corner's distance from the eye), 1),
// and the pixel shaders mix toward the fog's color (pixel c0) by 1 - kept. Pel1a's c21 is 0.0005 0.00035881 1.0194
// 0.35881 (round 1): F is ln 2 = 0.693 at the eye's height (0.67 200 units above it, 0.72 200 below), so there is no
// fog to 1,415 units and half at 5,360. ngl_vk's fog is linear (by the view's depth) or exponential from the eye with
// no start (mesh.vert), so it is drawn linear here: from the start (kept 1) to where kept is 1/4, 3/4 fog there and
// held beyond; in between and beyond it is up to about 0.14 under the game's. F is taken as ln 2 everywhere (the
// height left out). WAW-NATIVE.md round 4 has the ngl_vk lines that would draw it exactly.
// [waw-decomp/waw2] 2026-11-23 round 7: with those lines in ngl_vk (NGL_VK_FOG_START: a start below 0 is exponential
// fog from the distance in fog[1] on), the curve is the game's: 1 - kept = 1 - 2^(c21.w - rate x distance)
// = 1 - 2^(-rate x (distance - c21.w / rate)), so fog[0] = -rate, fog[1] = c21.w / rate (below 0: some fog at the eye
// already) and fog[2] = 1 (all fog far away). waw_native_fog_start off, or an ngl_vk without those lines: the linear
// stand-in above.
// With NGL_VK_FOG_HEIGHT the height is the game's too: ngl_vk multiplies the distance by F corner by corner (c21.x
// its thinning, the eye at height 0 of the world matrix, which is placed from the eye), so fog[0] is the rate
// without ln 2. The 360's own shaders do the same (dumped from the running game). Its sky_noncubemap vertex shader
// takes every corner as 7,700 units (its literal c254.w) away in its direction, wherever the sky's model ends, and
// leaves the sky unfogged when c21.x is 0.
void FogOf(const MeshDraw& m, ngl_vk_mesh_draw& d) {
  // the rate in halvings a unit of distance
  const float rate = m.fog_consts[1] * m.fog_consts[2] * (m.fog_consts[0] > 0.0f ? 0.693147f : 1.0f);
  if (!m.fogged || !(rate > 0.0f) || !std::isfinite(rate) || !std::isfinite(m.fog_consts[3])) return;
  const float offset = m.fog_consts[3];
  auto byte = [](float v) { return static_cast<uint32_t>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
  const uint32_t color = byte(m.fog_color[0]) | byte(m.fog_color[1]) << 8 | byte(m.fog_color[2]) << 16;
#if defined(NGL_VK_FOG_START)
  if (REXCVAR_GET(waw_native_fog_start) && std::isfinite(offset / rate)) {  // [waw-decomp/waw2] round 7
#if defined(NGL_VK_FOG_HEIGHT)
    constexpr float kSkyFogDistance = 7700.0f;  // the sky's vertex shader (above)
    if (m.sky && m.fog_consts[0] == 0.0f) return;
    const float whole_rate = m.fog_consts[1] * m.fog_consts[2];  // F comes corner by corner
    d.fog_thinning = std::max(m.fog_consts[0], 0.0f);
    d.fog_eye_height = 0.0f;
    d.fog_distance = m.sky ? kSkyFogDistance : 0.0f;
    d.fog[0] = -whole_rate;
    d.fog[1] = offset / whole_rate;
#else
    d.fog[0] = -rate;
    d.fog[1] = offset / rate;
#endif
    d.fog[2] = 1.0f;
    d.fog_color = color;  // the amount before the start is the linear fog's alone
    return;
  }
#endif
  const float start = std::max(offset, 0.0f) / rate, end = (offset + 2.0f) / rate;
  if (!(end > start)) return;
  d.fog[0] = start;
  d.fog[1] = end;
  d.fog[2] = 0.75f;
  const float before = offset < 0.0f ? 1.0f - std::exp2(offset) : 0.0f;  // the fog at the eye
  d.fog_color = color | byte(before) << 24;
}

// [waw-decomp-waw] 2026-11-11 round 4: the sky, as Call of Duty 2's native side draws its own (SkyBoxFor and
// AddSkyBox there): the game's sky.hlsl (the mod tools' techniques/sky.tech: stateMap "color_only", the material's
// colorMap as skyMapSampler) colors the sky by its cube map looked up along the way from the eye. ngl_vk has no sky
// cube, so it is drawn as a box around the eye, one square a face with that face of the cube as a 2D texture: on a
// face's plane the cube's coordinates are linear, so the squares' texture coordinates are exact. A Xenos cube's faces
// lie one after another in memory (+X, -X, +Y, -Y, +Z, -Z), each its top level's size rounded up to 4 KB. Direct3D's
// faces: on face +X a texel at (s, t) = (2u - 1, 2v - 1) points along (1, -t, -s), and so on (kSkyFaces, Call of
// Duty 2's table).
constexpr int kSkyFaces[6][3][3] = {
    // x, y, z of the way, each as {s weight, t weight, constant}
    {{0, 0, 1}, {0, -1, 0}, {-1, 0, 0}},   // +X: (1, -t, -s)
    {{0, 0, -1}, {0, -1, 0}, {1, 0, 0}},   // -X: (-1, -t, s)
    {{1, 0, 0}, {0, 0, 1}, {0, 1, 0}},     // +Y: (s, 1, t)
    {{1, 0, 0}, {0, 0, -1}, {0, -1, 0}},   // -Y: (s, -1, -t)
    {{1, 0, 0}, {0, -1, 0}, {0, 0, 1}},    // +Z: (s, -t, 1)
    {{-1, 0, 0}, {0, -1, 0}, {0, 0, -1}},  // -Z: (-s, -t, -1)
};

// A Xenos texture format's block (texels on a side) and its bytes, for the formats a sky cube is likely in (the
// face's size in memory); false for the others (then no sky box).
bool BlockOf(uint32_t format, uint32_t& block, uint32_t& bytes) {
  switch (format) {
    case 2: block = 1; bytes = 1; return true;            // 8
    case 4: case 10: block = 1; bytes = 2; return true;   // 5_6_5, 8_8
    case 6: block = 1; bytes = 4; return true;            // 8_8_8_8
    case 18: block = 4; bytes = 8; return true;           // DXT1
    case 19: case 20: case 49: block = 4; bytes = 16; return true;  // DXT2_3, DXT4_5, DXN
    default: return false;
  }
}

// The sky box for a cube's fetch constant, made once; null when its faces can't be read.
const SkyBox* SkyBoxFor(const uint8_t* base, const std::array<uint32_t, 6>& fetch) {
  const uint32_t physical = fetch[1] & 0x1FFFF000u;
  // [acct2-bro] 2026-11-28 iw3fix1128 (A3): the same cube by its fetch constant too (SameTexture); another one at the
  // address is made again (the old box's textures and meshes stay until the next forget)
  if (auto found = g_sky_boxes.find(physical);
      found != g_sky_boxes.end() && SameTexture(found->second.fetch, fetch))
    return found->second.made ? &found->second : nullptr;
  if (g_sky_boxes.count(physical) != 0) ++g_iwfix.remade;
  SkyBox& made = g_sky_boxes[physical];
  made = SkyBox{};
  made.fetch = fetch;
  uint32_t block = 0, bytes = 0;
  if (((fetch[5] >> 9) & 3u) != 3u || !BlockOf(fetch[1] & 0x3Fu, block, bytes)) {
    REXLOG_INFO("waw: native side: the sky's cube (format {}) can't be read: no sky box", fetch[1] & 0x3Fu);
    return nullptr;
  }
  const uint32_t width = (fetch[2] & 0x1FFFu) + 1, height = ((fetch[2] >> 13) & 0x1FFFu) + 1;
  const bool tiled = (fetch[0] >> 31) != 0;
  const uint32_t blocks_x = (width + block - 1) / block, blocks_y = (height + block - 1) / block;
  uint32_t pitch_blocks = std::max(((fetch[0] >> 22) & 0x1FFu) * 32u / block, blocks_x);
  if (tiled) pitch_blocks = (pitch_blocks + 31u) & ~31u;
  const uint32_t rows = tiled ? (blocks_y + 31u) & ~31u : blocks_y;
  const uint32_t face_bytes = (pitch_blocks * rows * bytes + 4095u) & ~4095u;
  static constexpr float kUv[4][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
  static constexpr uint16_t kSquare[6] = {0, 1, 2, 0, 2, 3};
  const uint32_t white = 0xFFFFFFFFu;
  float white_bits;
  std::memcpy(&white_bits, &white, 4);
  for (uint32_t face = 0; face < 6; ++face) {
    std::array<uint32_t, 6> face_fetch = fetch;
    face_fetch[1] = (fetch[1] & ~0x1FFFF000u) | ((physical + face * face_bytes) & 0x1FFFF000u);
    std::vector<uint8_t> bgra;
    uint32_t w = 0, h = 0;
    std::string why;
    if (!DecodeFetch(base, face_fetch, bgra, w, h, why)) {
      REXLOG_INFO("waw: native side: the sky's cube face {} can't be read ({}): no sky box", face, why);
      return nullptr;
    }
    made.faces[face] = ngl_vk_texture(bgra.data(), w, h);
    float corners[4 * NGL_VK_CORNER_FLOATS] = {};
    for (int c = 0; c < 4; ++c) {
      float* corner = &corners[c * NGL_VK_CORNER_FLOATS];
      const float st[2] = {2.0f * kUv[c][0] - 1.0f, 2.0f * kUv[c][1] - 1.0f};
      for (int k = 0; k < 3; ++k)
        corner[k] = st[0] * kSkyFaces[face][k][0] + st[1] * kSkyFaces[face][k][1] + kSkyFaces[face][k][2];
      corner[3] = kUv[c][0];
      corner[4] = kUv[c][1];
      corner[7] = white_bits;  // the lightmap's coordinates stay 0, and no normal
    }
    made.meshes[face] = ngl_vk_mesh(corners, 4, kSquare, 6);
    if (made.faces[face] == 0 || made.meshes[face] == 0) {
      g_forget = true;
      return nullptr;
    }
  }
  made.made = true;
  REXLOG_INFO("waw: native side: the sky box: a {}x{} cube of format {}, faces {} bytes apart", width, height,
              fetch[1] & 0x3Fu, face_bytes);
  return &made;
}

// The sky box's six draws, first, opaque and unlit (not fogged: ngl_vk leaves unlit draws so, and sky.hlsl has no
// fog): the box (corners at -1 to 1) scaled to kSkyRadius around the eye (the world's draws' view-projection is
// relative to the eye, so the box is not moved), inside the far plane UsualDepth gives ngl_vk.
constexpr float kSkyRadius = 16384.0f;  // its corners 28,378 from the eye, inside kFarDistance

// [acct2-bro] 2026-11-28 iw3fix1128 (C8): the sky at the far depth. At kSkyRadius and written into the depth buffer,
// the sky hid everything farther than 16,384 units in its direction; the game draws its sky at infinity (no depth
// write, its projection infinite). Here its z column is its w column x kSkyDepth, so every sky pixel's depth is
// z / w = kSkyDepth (a few ulps of rounding at most), past every scene depth UsualDepth gives (s (1 - 4 / w) reaches
// kSkyDepth only at w = 65,281, the far plane being 65,536), short of the cleared 1 (LESS_OR_EQUAL passes) and inside
// Vulkan's clip volume (z <= w). Its place and size stay (the fog and texture coordinates are unchanged).
constexpr float kSkyDepth = 1.0f - 1.0f / 4194304.0f;  // 1 - 2^-22: 4 ulps of D32F below 1
// The game's sky is layers drawn over each other without writing depth: a dome, then the moon, the clouds and the
// moon's glow blended over it. Here the dome writes kSkyDepth. A layer tested at that same depth ties with it, and
// the few ulps of rounding decided pixel by pixel (stripes through Makin's clouds, a notch under its moon), so the
// blended layers, which write no depth, are tested a little nearer.
constexpr float kSkyLayerDepth = 1.0f - 1.0f / 524288.0f;  // 1 - 2^-19: 28 ulps nearer than the dome
void SkyAtFarDepth(float view_projection[16], float depth = kSkyDepth) {
  for (int i = 0; i < 4; ++i) view_projection[4 * i + 2] = view_projection[4 * i + 3] * depth;
}

void AddSkyBox(const SkyBox& box, const float view_projection[16], std::vector<ngl_vk_mesh_draw>& out) {
  for (uint32_t face = 0; face < 6; ++face) {
    ngl_vk_mesh_draw d{};
    d.mesh = box.meshes[face];
    d.texture = box.faces[face];
    d.tint = 0x7F7F7Fu;  // no flag bit of ngl_vk's in it (SetMeshes)
    d.shading = NGL_VK_SHADE_UNLIT;
    d.alpha = NGL_VK_ALPHA_OPAQUE;
    const float r = kSkyRadius;
    const float world[16] = {r, 0, 0, 0, 0, r, 0, 0, 0, 0, r, 0, 0, 0, 0, 1};
    std::memcpy(d.world, world, sizeof d.world);
    std::memcpy(d.view_projection, view_projection, sizeof d.view_projection);
    SkyAtFarDepth(d.view_projection);  // [acct2-bro] 2026-11-28 iw3fix1128 (C8)
    out.push_back(d);
  }
}

// A 1 x 1 white texture, for the lightmaps alone (waw_debug_native_light_test 3).
// [waw-decomp/waw2] 2026-11-24 round 10: a one-pixel texture of one color (the water's, WaterColorOf), made once per
// color until ForgetAll (g_solid)
uint32_t SolidTexture(const float rgb[3]) {
  uint8_t pixel[4];  // ngl_vk_texture takes blue, green, red, alpha (run water 20:20: red came out blue)
  for (int k = 0; k < 3; ++k)
    pixel[2 - k] = static_cast<uint8_t>(std::lround(std::clamp(rgb[k], 0.0f, 1.0f) * 255.0f));
  pixel[3] = 255;
  const uint32_t key = uint32_t(pixel[0]) | uint32_t(pixel[1]) << 8 | uint32_t(pixel[2]) << 16;
  auto found = g_solid.find(key);
  if (found != g_solid.end()) return found->second;
  const uint32_t id = ngl_vk_texture(pixel, 1, 1);
  if (id) g_solid[key] = id;
  return id;
}

uint32_t WhiteTexture() {
  if (g_white == 0) {
    const uint8_t pixel[4] = {255, 255, 255, 255};
    g_white = ngl_vk_texture(pixel, 1, 1);
  }
  return g_white;
}

// The world's lightmap as ngl_vk's lightmap_scale shading takes it, made the way the game's lit world pixel shaders
// make the light. [waw-decomp-waw] 2026-11-11 09:40: read in the mod tools' compiled PC shaders of those techniques
// (raw/shader_bin, disassembled on the PC by waw-decomp-tools/waw/d3d9dis.py: "lm_sun_r0c0_sm3" ps_3_0_cbfe86c6,
// "lm_r0c0" ps_3_0_c3686a4f) and checked against the 360's own lm_sun kind (shader E927DE2FA9E16370 of an earlier
// run's dump, waw-decomp-gfx/shaders1/waw-off-shaders: the same fetches, the same steps):
//   - the secondary lightmap (slot 3, 8-8-8-8, 512 x 2048) is two maps stacked, as Call of Duty 4's is: P at
//     (u, v / 2), its top half, and S at (u, v / 2 + 1/2), its bottom half;
//   - light = P.rgb + S.rgb x saturate(0.6 x 2^-(a^2 + b^2) + 0.4), a = 4.08 P.a - 2.08, b = 4.06452 S.a - 2.06452
//     (the PC shader's literals; the 360's are 4.015748 / -2.015748 for both alphas: waw_lighting.h, which now
//     gives the numbers for the copy waw_lighting names);
//   - the "lm_sun" passes add the sun: sunDiffuse (pixel c18) x saturate(N . sunPosition (c17)) x the primary
//     lightmap's x (slot 2, 8-bit, 1024 x 2048: twice a half's size each way), read at (u, v), the share of the sun
//     that reaches the place. The "lm" passes (no sun) don't read the primary lightmap;
//   - nothing doubled: the color map x that light, then the fog.
// ngl_vk's shading (ngl_vk.h lightmap_scale) is lightmap_scale x (the texture's color + the sun's color x its alpha x
// the normal against the sun), so the texture made here holds the light / kLightmapScale in its color and the sun's
// share in its alpha: at the primary's size when the pass has one (the halves' light read there bilinearly), else at
// a half's size with alpha 0. Not drawn: the 360 shader's projected lookup that also scales the share (tf4, likely
// the sun's shadow) and its color map x the corners' color. Made once for each pair of textures.
uint32_t LightmapFor(const uint8_t* base, const MeshDraw& m) {
  if (m.lightmap_fetch[0] == 0) return 0;
  // [waw-lighting-1215] 2026-12-15 the decode as the chosen copy's shaders do it (waw_lighting.h); a change of the
  // setting makes every lightmap again
  const waw::lighting::LightingProfile& profile = waw::lighting::LightingProfile::Current();
  static waw::lighting::Mode made_for = profile.mode();
  if (profile.mode() != made_for) {
    made_for = profile.mode();
    for (auto& [made_key, made] : g_lightmaps)
      if (made.id != 0) ngl_vk_texture_free(made.id);
    g_lightmaps.clear();
  }
  const std::pair<uint32_t, uint32_t> key{m.lightmap_fetch[1] & 0x1FFFF000u, m.sun_map_fetch[1] & 0x1FFFF000u};
  // [acct2-bro] 2026-11-28 iw3fix1128 (A3): the same two textures by their fetch constants too (SameTexture)
  auto found = g_lightmaps.find(key);
  if (found != g_lightmaps.end() && SameTexture(found->second.fetch, m.lightmap_fetch) &&
      SameTexture(found->second.sun_fetch, m.sun_map_fetch))
    return found->second.id;
  if (found != g_lightmaps.end()) ++g_iwfix.remade;
  CachedLightmap& cached = g_lightmaps[key];
  cached.fetch = m.lightmap_fetch;
  cached.sun_fetch = m.sun_map_fetch;
  uint32_t& id = cached.id;
  id = 0;
  std::vector<uint8_t> stacked, share;
  uint32_t width = 0, height = 0, share_width = 0, share_height = 0;
  std::string why;
  if (!DecodeFetch(base, m.lightmap_fetch, stacked, width, height, why) || height < 2) return 0;
  const bool with_share = m.sun_map_fetch[0] != 0 &&
                          DecodeFetch(base, m.sun_map_fetch, share, share_width, share_height, why);
  // the two maps' light at a half's size: blue, green, red (DecodeFetch's order), 1 = the full 8 bits
  const uint32_t half = height / 2;
  std::vector<float> light(size_t(width) * half * 3);
  for (uint32_t y = 0; y < half; ++y) {
    for (uint32_t x = 0; x < width; ++x) {
      const uint8_t* p = &stacked[(size_t(y) * width + x) * 4];
      const uint8_t* s = &stacked[(size_t(y + half) * width + x) * 4];
      const float facing = profile.Facing(p[3], s[3]);  // [waw-lighting-1215] 2026-12-15 (was the PC's literals)
      float* out = &light[(size_t(y) * width + x) * 3];
      for (int k = 0; k < 3; ++k) out[k] = waw::lighting::LightingProfile::Light(p[k], s[k], facing);
    }
  }
  // the texture, the light read bilinearly at each of its texels' middles (clamped at the edges)
  const uint32_t out_width = with_share ? share_width : width, out_height = with_share ? share_height : half;
  std::vector<uint8_t> texels(size_t(out_width) * out_height * 4);
  double sums[4] = {};
  for (uint32_t y = 0; y < out_height; ++y) {
    const float fy = std::clamp((y + 0.5f) * half / out_height - 0.5f, 0.0f, float(half - 1));
    const uint32_t y0 = uint32_t(fy), y1 = std::min(y0 + 1, half - 1);
    const float wy = fy - float(y0);
    for (uint32_t x = 0; x < out_width; ++x) {
      const float fx = std::clamp((x + 0.5f) * width / out_width - 0.5f, 0.0f, float(width - 1));
      const uint32_t x0 = uint32_t(fx), x1 = std::min(x0 + 1, width - 1);
      const float wx = fx - float(x0);
      uint8_t* texel = &texels[(size_t(y) * out_width + x) * 4];
      for (int k = 0; k < 3; ++k) {
        auto at = [&](uint32_t lx, uint32_t ly) { return light[(size_t(ly) * width + lx) * 3 + k]; };
        const float value = (at(x0, y0) * (1.0f - wx) + at(x1, y0) * wx) * (1.0f - wy) +
                            (at(x0, y1) * (1.0f - wx) + at(x1, y1) * wx) * wy;
        texel[k] = uint8_t(std::clamp(value / kLightmapScale * 255.0f + 0.5f, 0.0f, 255.0f));
      }
      // the sun's share: the primary lightmap's x (the fetch's first channel: red in DecodeFetch's order)
      texel[3] = with_share ? share[(size_t(y) * share_width + x) * 4 + 2] : 0;
      for (int k = 0; k < 4; ++k) sums[k] += texel[k];
    }
  }
  id = ngl_vk_texture(texels.data(), out_width, out_height);
  if (id == 0) g_forget = true;
  if (!g_logged_lightmap && with_share) {  // once: what the texture holds, to check how the two maps are read
    g_logged_lightmap = true;
    const double count = double(out_width) * out_height;
    REXLOG_INFO("waw: native side: a lightmap: secondary format {} {}x{} (two halves), primary format {} {}x{}; "
                "made {}x{}, averages blue {:.1f} green {:.1f} red {:.1f} (the light / {}), alpha {:.1f} (the sun's "
                "share)", m.lightmap_fetch[1] & 0x3Fu, width, height, m.sun_map_fetch[1] & 0x3Fu, share_width,
                share_height, out_width, out_height, sums[0] / count, sums[1] / count, sums[2] / count,
                kLightmapScale, sums[3] / count);
  }
  return id;
}

// A 16-bit float (the models' texture coordinates) as a float.
float HalfToFloat(uint32_t half) {
  const uint32_t exponent = (half >> 10) & 0x1Fu, mantissa = half & 0x3FFu;
  float value;
  // [waw-decomp-waw] 2026-11-11 round 6: the same values as std::ldexp gave, made from the bits (the skinned models'
  // corners are read every frame with the window's picture)
  if (exponent == 0) {
    value = static_cast<float>(mantissa) * (1.0f / 16777216.0f);  // mantissa x 2^-24, exact
  } else if (exponent == 31) {
    value = 65504.0f;  // infinities and not-a-numbers: the largest half, so nothing downstream breaks
  } else {
    const uint32_t bits = (exponent + 112u) << 23 | mantissa << 13;  // the exponent from 15's bias to 127's
    std::memcpy(&value, &bits, sizeof value);
  }
  return (half & 0x8000u) ? -value : value;
}

// The ngl_vk mesh of a draw, made once. The world's 44-byte vertex (IW3's GfxWorldVertex; the Direct3D declaration
// of type 2 in run waw-decomp-waw-side1b: four floats at +0x00, a color at +0x10, four floats at +0x14, a packed
// vector at +0x24): position +0x00, the binormal's sign +0x0C, color +0x10, texture coordinate +0x14, lightmap
// coordinate +0x1C, packed normal +0x24, packed tangent +0x28. The models' 32-byte packed vertex (declaration type
// 1): position +0x00, the binormal's sign +0x0C, color +0x10, the texture coordinate as two 16-bit floats +0x14,
// packed normal +0x18, packed tangent +0x1C.
// One corner of a kept draw as ngl_vk_mesh takes it (NGL_VK_CORNER_FLOATS floats), from its vertex vertex_index.
// [waw-decomp-waw] 2026-11-11 round 5: taken out of MeshFor unchanged, for SkinnedMeshFor too.
void CornerAt(const uint8_t* base, const MeshDraw& m, uint32_t vertex_index, float out[NGL_VK_CORNER_FLOATS]) {
  const bool world = m.stride == kWorldStride;
  const uint32_t color = 0xFFFFFFFFu;  // the corners' own colors are not used yet
  float color_bits;
  std::memcpy(&color_bits, &color, 4);
  float normal[3], u, v_coordinate, lightmap_u = 0.0f, lightmap_v = 0.0f;
  if (world) {
    u = VertexFloat(base, m, vertex_index, 0x14u);
    v_coordinate = VertexFloat(base, m, vertex_index, 0x18u);
    lightmap_u = VertexFloat(base, m, vertex_index, 0x1Cu);
    lightmap_v = VertexFloat(base, m, vertex_index, 0x20u);
    UnpackNormal(VertexWord(base, m, vertex_index, 0x24u), normal);
  } else {
    const uint32_t packed = VertexWord(base, m, vertex_index, 0x14u);
    u = HalfToFloat(packed >> 16);
    v_coordinate = HalfToFloat(packed & 0xFFFFu);
    UnpackNormal(VertexWord(base, m, vertex_index, 0x18u), normal);
  }
  const float corner[NGL_VK_CORNER_FLOATS] = {VertexFloat(base, m, vertex_index, 0u),
                                              VertexFloat(base, m, vertex_index, 4u),
                                              VertexFloat(base, m, vertex_index, 8u),
                                              u, v_coordinate, lightmap_u, lightmap_v, color_bits,
                                              normal[0], normal[1], normal[2]};
  std::memcpy(out, corner, sizeof(corner));
}

// The corners and the 16-bit corner numbers of a kept draw as ngl_vk_mesh takes them, and in order the vertex each
// corner is made from; false when it has more than 65535 corners. [waw-decomp-waw] 2026-11-11 round 5: taken out of
// MeshFor unchanged (order added), for SkinnedMeshFor too.
bool MeshCorners(const uint8_t* base, const MeshDraw& m, std::vector<float>& corners, std::vector<uint16_t>& indices,
                 std::vector<uint32_t>* order = nullptr) {
  std::unordered_map<uint32_t, uint16_t> local;
  corners.clear();
  indices.clear();
  indices.reserve(m.used.size());
  for (const uint32_t vertex_index : m.used) {
    auto [it, inserted] = local.emplace(vertex_index, static_cast<uint16_t>(corners.size() / NGL_VK_CORNER_FLOATS));
    if (inserted) {
      if (corners.size() / NGL_VK_CORNER_FLOATS >= 65535) return false;
      float corner[NGL_VK_CORNER_FLOATS];
      CornerAt(base, m, vertex_index, corner);
      corners.insert(corners.end(), corner, corner + NGL_VK_CORNER_FLOATS);
      if (order) order->push_back(vertex_index);
    }
    indices.push_back(it->second);
  }
  return true;
}

// [waw-decomp-waw] 2026-11-11 round 6: by the key given (SkinnedMeshFor's, with the positions), else the draw's own.
uint32_t MeshFor(const uint8_t* base, const MeshDraw& m, uint32_t& built, uint64_t key = 0) {
  if (key == 0) key = m.key;
  if (auto found = g_meshes.find(key); found != g_meshes.end()) return found->second;
  uint32_t& id = g_meshes[key];
  id = 0;
  std::vector<float> corners;
  std::vector<uint16_t> indices;
  if (!MeshCorners(base, m, corners, indices)) return 0;
  id = ngl_vk_mesh(corners.data(), static_cast<uint32_t>(corners.size() / NGL_VK_CORNER_FLOATS), indices.data(),
                   static_cast<uint32_t>(indices.size()));
  if (id == 0) g_forget = true;
  ++built;
  return id;
}

// [waw-decomp-waw] 2026-11-11 round 5: a skinned model's draw for the window's picture (waw_native_vulkan). Its corners
// are new each frame (the game's skinning moves them), so MeshFor (by a key that holds their positions) made a mesh of
// its own each frame, and in run r5a1 that filled ngl_vk's room about every 75 frames: everything was forgotten and
// made again, textures too (8 times in 600 frames; the 3D's setup 36.8 ms a frame on average, 20.6 frames a second).
// Here its triangles are made once by their shape (MeshDraw::shape_key: the stride and the indices) and its corners
// are given for this frame only (ngl_vk_frame_corners, into frame_corners: the draw's corners field); a shape's first
// frame draws with its own corners. MeshFor when the frame's room for corners is used up. Not used for the check's
// pictures (waw_debug_native_side alone), which stay as they were.
uint32_t SkinnedMeshFor(const uint8_t* base, const MeshDraw& m, uint32_t& built, uint32_t& frame_corners) {
  frame_corners = 0;
  const auto found = g_shapes.find(m.shape_key);
  if (found == g_shapes.end()) {  // the shape's first frame: its mesh, with this frame's corners
    Shape& shape = g_shapes[m.shape_key];
    std::vector<float> corners;
    std::vector<uint16_t> indices;
    if (!MeshCorners(base, m, corners, indices, &shape.order)) return 0;  // too many corners: mesh 0, kept so
    shape.mesh = ngl_vk_mesh(corners.data(), static_cast<uint32_t>(corners.size() / NGL_VK_CORNER_FLOATS),
                             indices.data(), static_cast<uint32_t>(indices.size()));
    if (shape.mesh == 0) {
      g_forget = true;
      g_shapes.erase(m.shape_key);
      return 0;
    }
    ++built;
    return shape.mesh;
  }
  const Shape& shape = found->second;
  if (shape.mesh == 0) return 0;
  std::vector<float> corners(shape.order.size() * NGL_VK_CORNER_FLOATS);
  for (size_t i = 0; i < shape.order.size(); ++i) CornerAt(base, m, shape.order[i], &corners[i * NGL_VK_CORNER_FLOATS]);
  frame_corners = ngl_vk_frame_corners(corners.data(), static_cast<uint32_t>(shape.order.size()));
  // round 6: KeepMesh no longer puts the positions in the key with the window's picture; a mesh of this frame's own
  // corners has them in its key here
  return frame_corners != 0 ? shape.mesh : MeshFor(base, m, built, PositionsKey(base, m));
}

// [waw-decomp/waw2] 2026-11-24 round 8 (draft): a sky draw whose clouds scroll: its triangles made once by their shape
// (as SkinnedMeshFor's), and each frame its corners again with uv moved by uv_scroll (ngl_vk has no per-draw uv
// move; the sky is 3 draws of 80-128 triangles, so this is cheap). MeshFor when the frame's room for corners is used.
uint32_t SkyScrollMeshFor(const uint8_t* base, const MeshDraw& m, uint32_t& built, uint32_t& frame_corners) {
  frame_corners = 0;
  if (g_shapes.find(m.shape_key) == g_shapes.end()) return SkinnedMeshFor(base, m, built, frame_corners);
  const Shape& shape = g_shapes[m.shape_key];  // made by SkinnedMeshFor on the shape's first frame
  if (shape.mesh == 0) return 0;
  std::vector<float> corners(shape.order.size() * NGL_VK_CORNER_FLOATS);
  for (size_t i = 0; i < shape.order.size(); ++i) {
    float* corner = &corners[i * NGL_VK_CORNER_FLOATS];
    CornerAt(base, m, shape.order[i], corner);
    corner[3] += m.uv_scroll[0];  // the base texture's u and v (CornerAt's order)
    corner[4] += m.uv_scroll[1];
  }
  frame_corners = ngl_vk_frame_corners(corners.data(), static_cast<uint32_t>(shape.order.size()));
  return frame_corners != 0 ? shape.mesh : MeshFor(base, m, built, PositionsKey(base, m));
}

// [waw-decomp/waw2] 2026-11-24 round 8 (draft): a transition sky's second map over the first (the PC's shader mixes
// them by skyTransition): the same triangles, this frame's corners with their alpha byte the share (moved by the
// scroll too), drawn blended by the corners' alpha (corner_alpha 1). Its draw, or false when there is nothing to add.
bool SkyTransitionDraw(const uint8_t* base, const MeshDraw& m, const ngl_vk_mesh_draw& first, ngl_vk_mesh_draw& out) {
  if (m.sky_transition <= 0.0f) return false;  // none, or all of map 1
  const auto found = g_shapes.find(m.shape_key);
  const uint32_t texture = TextureFor(base, m.sky_second_fetch);
  if (found == g_shapes.end() || found->second.mesh == 0 || texture == 0) return false;
  const Shape& shape = found->second;
  const uint32_t alpha = static_cast<uint32_t>(std::lround(m.sky_transition * 255.0f));
  const uint32_t color = alpha << 24 | 0x00FFFFFFu;  // a D3DCOLOR: alpha in the top byte
  float color_bits;
  std::memcpy(&color_bits, &color, 4);
  std::vector<float> corners(shape.order.size() * NGL_VK_CORNER_FLOATS);
  for (size_t i = 0; i < shape.order.size(); ++i) {
    float* corner = &corners[i * NGL_VK_CORNER_FLOATS];
    CornerAt(base, m, shape.order[i], corner);
    corner[3] += m.uv_scroll[0];
    corner[4] += m.uv_scroll[1];
    corner[7] = color_bits;
  }
  const uint32_t frame_corners = ngl_vk_frame_corners(corners.data(), static_cast<uint32_t>(shape.order.size()));
  if (frame_corners == 0) return false;
  out = first;
  out.mesh = shape.mesh;
  out.corners = frame_corners;
  out.texture = texture;
  out.alpha = NGL_VK_ALPHA_BLEND;
  out.blend = NGL_VK_BLEND_ALPHA;
  out.corner_alpha = 1;
  SkyAtFarDepth(out.view_projection, kSkyLayerDepth);  // over the first map, as a layer
  return true;
}

// [waw-decomp-waw] 2026-11-11 round 3: the ngl_vk mesh of a layered world draw's second layer (LayerOf), made once: the
// same corners, with the second layer's coordinates (stream 1) in the base texture's place and the corner color's
// green (the second layer's share, the pixel shader's v2.y) as the corner's alpha, for ngl_vk's corner_alpha.
uint32_t LayerMeshFor(const uint8_t* base, const MeshDraw& m, uint32_t& built) {
  const uint64_t key = (m.key ^ 0x4C61796572ull) * 1099511628211ull ^ m.layer_vertices;  // "Layer"
  if (auto found = g_meshes.find(key); found != g_meshes.end()) return found->second;
  uint32_t& id = g_meshes[key];
  id = 0;
  std::unordered_map<uint32_t, uint16_t> local;
  std::vector<float> corners;
  std::vector<uint16_t> indices;
  indices.reserve(m.used.size());
  for (const uint32_t vertex_index : m.used) {
    auto [it, inserted] = local.emplace(vertex_index, static_cast<uint16_t>(corners.size() / NGL_VK_CORNER_FLOATS));
    if (inserted) {
      if (corners.size() / NGL_VK_CORNER_FLOATS >= 65535) return 0;
      const uint32_t v = m.vertices + vertex_index * m.stride;
      const uint32_t l = m.layer_vertices + vertex_index * m.layer_stride + m.layer_uv_offset;
      const uint32_t share = (GpuU32(base, v + 0x10u) >> 8) & 0xFFu;  // the corner color's green (0xAARRGGBB)
      ++g_layer_corners;  // [waw-decomp-waw] 2026-11-11 round 4: the first layer's cut takes red as 1 (BakedTextureFor)
      g_layer_corners_dim += ((GpuU32(base, v + 0x10u) >> 16) & 0xFFu) != 0xFFu;
      const uint32_t color = (share << 24) | 0x00FFFFFFu;
      float color_bits, normal[3];
      std::memcpy(&color_bits, &color, 4);
      UnpackNormal(GpuU32(base, v + 0x24u), normal);
      const float corner[NGL_VK_CORNER_FLOATS] = {GpuF32(base, v), GpuF32(base, v + 4u), GpuF32(base, v + 8u),
                                                  GpuF32(base, l), GpuF32(base, l + 4u),
                                                  GpuF32(base, v + 0x1Cu), GpuF32(base, v + 0x20u), color_bits,
                                                  normal[0], normal[1], normal[2]};
      corners.insert(corners.end(), corner, corner + NGL_VK_CORNER_FLOATS);
    }
    indices.push_back(it->second);
  }
  id = ngl_vk_mesh(corners.data(), static_cast<uint32_t>(corners.size() / NGL_VK_CORNER_FLOATS), indices.data(),
                   static_cast<uint32_t>(indices.size()));
  if (id == 0) g_forget = true;
  ++built;
  return id;
}

// How a pass's pixels use alpha, from its first state word (IW3's GFXS0, as Call of Duty 2's native_side.cpp reads
// it): source blend in bits 0-3 and destination blend in bits 4-7 (0, or ONE and ZERO: not blended), bit 11 set turns
// the alpha test off.
// ---------------------------------------------------------------------------------------------------------------
// [waw-decomp-waw] 2026-11-11 round 5: the 2D for the window's picture (waw_native_vulkan): the HUD, its icons, the
// reticle, text and the menus, drawn by the game from the tess buffers (surface type 16, technique type 4: every one of
// the 42 tess draws of frame 4200 in run r4b1). The tess draw 0x824322B8 hands Direct3D (0x82352E60) the vertex count
// (arguments + 0), the triangle count (arguments + 4), the 16-bit indices at *(state + 0x114C) and the vertices at
// *(state + 0x1150), 32 bytes each: +0x00 x, y, z (the screen's pixels for 2D), +0x10 the color (a D3DCOLOR), +0x14
// the texture coordinates (two floats: round 6, below). Each kept draw's corners are copied
// at the draw, with its color map's fetch constant from the device (the slot its pass's "colorMap" names). Left out:
// what reads the game's own GPU pictures (ReadsTheGamesPictures: the glow, the film, the particles drawn small and laid
// over the scene, the loading movie), the additive draws ngl_vk's quads can't blend (destination blend one:
// "$additive*", "light_corona"), and those that write no color. "feedbackblend" and "feedbackfilmblend" (the world
// blurred behind a menu) become ngl_vk's blur blanket by their corners' alpha, as Call of Duty 2's 4z60
// (IsBlurredScreen). The screen's size is the largest whole-screen quad's (any 2D draw from 0, 0, kept or not), else
// 1280 x 720 (run r5b1: 1280 x 720, the loading screen's movie quad).
// [waw-decomp-waw] 2026-11-11 round 6: the tess vertex is not the models' packed one. The 2D's quads are written so
// (read in the generated code, gen.py: 0x82420800, one of the quad functions at 0x82417C78 ... 0x82424DE0, its first
// corner at 0x82420988 ... 0x824209A4): x, y, z, w as four floats at +0x00, the color at +0x10 (stw), the texture
// coordinates as two FLOATS at +0x14 and +0x18 (stfs), a packed normal at +0x1C (stw). Read as two 16-bit floats at
// +0x14 (round 5), u was the top half of the float u and v its low half, so the reticle was drawn as grey blocks and
// the flamethrower's icon from one corner of its texture (crop waw-decomp-waw-r5c1-auto4-hud.png).
constexpr uint32_t kTechniqueType2D = 4;
constexpr uint32_t kTessStride = 32;
// [acct2-bro] 2026-11-28 iw3fix1128 (A2): a frame's, at most what one ngl_vk_draw_quads takes (MAX_VERTICES, 8192
// quads of 6 corners: ngl_vk.c refuses the whole call above it, before drawing anything). Was 98,304, so one frame of
// more than 8,192 2D quads (a text-heavy menu, the console, the credits) was refused and DrawFrame stopped the native
// picture for the rest of the session. Call of Duty 4's cap (its round 8b, cod4_native_side.cpp kMax2DCorners).
constexpr size_t kMax2DCorners = 8192u * 6u;
constexpr uint32_t kBlendOne = 2;                // GFXS0's blend factor "one"

uint32_t Load16(const uint8_t* base, uint32_t address) {
  uint16_t value;
  std::memcpy(&value, At(base, address), sizeof(value));  // [waw-decomp/waw2] round 8: At
  return __builtin_bswap16(value);
}

// [waw-decomp] 2026-12-08 stale W-1: the film pass's numbers at its own draw. postfx_color takes colorBias,
// colorTintBase and colorTintDelta as code pixel constants (LogFilm's comment); which code constants those are is
// learned once, by value, from the first draw whose constants equal the front end's current view's film (FilmOf's
// numbers), and logged. Until then (or with no ngl_vk per-view post effects) nothing is kept and the swap's film
// stands.
struct FilmCodes {
  int bias = -1, base = -1, delta = -1;  // code constant numbers
  bool logged = false;
};
FilmCodes g_film_codes;
// [waw-decomp] 2026-12-08 stale W-1: frames whose film came from the film pass's draw (whole picture) and views given
// their own (split screen), for the A/B
struct FilmAtDrawCounts {
  uint64_t whole = 0, views = 0;
  uint64_t misfit = 0;  // views whose film rect misses every world viewport by over 1% (thread2's review)
  int logged = 0;
};
FilmAtDrawCounts g_film_at_draw;
bool FilmFromFrontEnd(const uint8_t* base, float bias[4], float tint_base[3], float tint_delta[3]);

void KeepDrawnFilm(const uint8_t* base, uint32_t state, uint32_t pass, float left, float top, float right,
                   float bottom, Frame& f) {
  const uint32_t device = Load32(base, state + kStatePrim + kPrimDevice);
  if (!Readable(device) || !Readable(pass)) return;
  struct Code {
    uint32_t code;
    float v[4];
  };
  std::vector<Code> codes;
  ForEachArgument(base, pass, [&](uint32_t arg_type, uint32_t destination, uint32_t word1) {
    if (arg_type != kArgCodePixelConst || destination >= 252) return;
    Code c{word1 >> 16, {}};
    for (uint32_t k = 0; k < 4; ++k)
      c.v[k] = LoadF32(base, device + kDevicePixelConstants + 16u * destination + 4u * k);
    codes.push_back(c);
  });
  if (g_film_codes.bias < 0) {
    float bias[4], tint_base[3], tint_delta[3];
    if (!FilmFromFrontEnd(base, bias, tint_base, tint_delta)) return;
    auto same = [](const float* a, const float* b, int n) {
      for (int k = 0; k < n; ++k)
        if (!(std::fabs(a[k] - b[k]) <= 1e-6f * std::max(1.0f, std::fabs(b[k])))) return false;
      return true;
    };
    FilmCodes found;
    for (const Code& c : codes) {
      if (found.bias < 0 && same(c.v, bias, 4)) found.bias = int(c.code);
      else if (found.base < 0 && same(c.v, tint_base, 3)) found.base = int(c.code);
      else if (found.delta < 0 && same(c.v, tint_delta, 3)) found.delta = int(c.code);
    }
    if (found.bias < 0 || found.base < 0 || found.delta < 0) return;
    g_film_codes = found;
    REXLOG_INFO("waw: native side: the film pass's code constants learned: colorBias {:#x}, colorTintBase {:#x}, "
                "colorTintDelta {:#x} ({} code pixel constants in the pass)", found.bias, found.base, found.delta,
                codes.size());
  }
  DrawnFilm film;
  int got = 0;
  for (const Code& c : codes) {
    if (int(c.code) == g_film_codes.bias) std::copy(c.v, c.v + 4, film.color_bias), got |= 1;
    if (int(c.code) == g_film_codes.base) std::copy(c.v, c.v + 3, film.tint_base), got |= 2;
    if (int(c.code) == g_film_codes.delta) std::copy(c.v, c.v + 3, film.tint_delta), got |= 4;
  }
  if (got != 7) return;
  film.rect[0] = left, film.rect[1] = top, film.rect[2] = right, film.rect[3] = bottom;
  f.films.push_back(film);
}

// [split-detail] 2026-12-23: in split screen the game draws each view's 2D (HUD, fades) in the view's own pixels, with
// the device's viewport at that view (state + kStateViewport). Direct3D moves it there and cuts it off at the view's
// edges. None: the 2D is for the whole screen.
std::optional<split_screen::ViewClip> ViewOf2D(const uint8_t* base, uint32_t state) {
  const f2::DrawSizes game = f2::DrawSizesNow();
  std::array<int32_t, 4> viewport{};
  for (uint32_t k = 0; k < 4; ++k) viewport[k] = static_cast<int32_t>(Load32(base, state + kStateViewport + 4u * k));
  return split_screen::ViewClip::OfViewport(viewport, game.screen_width, game.screen_height);
}

// Moves the corners from `start` on into their view and cuts them to it.
void PutInView(const split_screen::ViewClip& view, size_t start, std::vector<Corner2D>& corners) {
  const std::vector<Corner2D> drawn(corners.begin() + static_cast<std::ptrdiff_t>(start), corners.end());
  corners.resize(start);
  for (size_t i = 0; i + 2 < drawn.size(); i += 3) view.Add(drawn[i], drawn[i + 1], drawn[i + 2], corners);
  static std::set<std::array<float, 4>> logged;   // each view once
  if (logged.size() < 8 && logged.insert({view.Left(), view.Top(), view.Width(), view.Height()}).second)
    REXLOG_INFO("waw: native side: 2D of a view at {:.0f} {:.0f}, {:.0f}x{:.0f}: moved there and cut to it",
                view.Left(), view.Top(), view.Width(), view.Height());
}

void Keep2D(const uint8_t* base, uint32_t state, uint32_t arguments, Frame& f) {
  if (Load32(base, state + kStateTechniqueType) != kTechniqueType2D) return;
  const uint32_t material = Load32(base, state + kStateMaterial), pass = Load32(base, state + kStatePass);
  const uint32_t indices = Load32(base, state + kStateTessIndices);
  const uint32_t vertices = Load32(base, state + kStateTessVertices);
  const uint32_t vertex_count = Readable(arguments) ? Load32(base, arguments) : 0;
  const uint32_t triangles = Readable(arguments) ? Load32(base, arguments + 4u) : 0;
  if (!Readable(material) || !Readable(pass) || !Readable(indices) || !Readable(vertices) || triangles == 0 ||
      vertex_count == 0 || vertex_count > 0x10000u) {
    ++f.left_unread;
    return;
  }
  // [acct2-bro] 2026-11-28 iw3fix1128 (A2): a draw that would take the frame's 2D past what ngl_vk draws in one call
  // is left out whole (counted), the draws before it kept: the frame's corners never pass kMax2DCorners
  if (f.corners_2d.size() + 3u * triangles > kMax2DCorners) {
    ++f.left_over_cap;
    return;
  }
  // the corners first: a whole-screen quad says how large the screen is, kept or not
  const size_t start = f.corners_2d.size();
  float left = 1e30f, top = 1e30f, right = -1e30f, bottom = -1e30f;
  for (uint32_t i = 0; i < 3u * triangles; ++i) {
    const uint32_t index = Load16(base, indices + 2u * i);
    if (index >= vertex_count) {
      f.corners_2d.resize(start);
      ++f.left_unread;
      return;
    }
    const uint32_t v = vertices + kTessStride * index;
    Corner2D c;
    c.x = LoadF32(base, v);
    c.y = LoadF32(base, v + 4u);
    c.color = Load32(base, v + 0x10u);
    c.u = LoadF32(base, v + 0x14u);  // [waw-decomp-waw] 2026-11-11 round 6: two floats (see Keep2D's comment)
    c.v = LoadF32(base, v + 0x18u);
    left = std::min(left, c.x), right = std::max(right, c.x), top = std::min(top, c.y), bottom = std::max(bottom, c.y);
    f.corners_2d.push_back(c);
  }
  // [split-detail] 2026-12-23: a view's 2D goes to its view
  if (const std::optional<split_screen::ViewClip> view = ViewOf2D(base, state)) {
    PutInView(*view, start, f.corners_2d);
    if (f.corners_2d.size() > kMax2DCorners) {   // cutting can make more triangles
      f.corners_2d.resize(start);
      ++f.left_over_cap;
    }
    if (f.corners_2d.size() == start) return;
    left = 1e30f, top = 1e30f, right = -1e30f, bottom = -1e30f;
    for (size_t i = start; i < f.corners_2d.size(); ++i) {
      const Corner2D& c = f.corners_2d[i];
      left = std::min(left, c.x), right = std::max(right, c.x);
      top = std::min(top, c.y), bottom = std::max(bottom, c.y);
    }
  } else if (left <= 1.0f && top <= 1.0f && right * bottom > f.screen_width * f.screen_height && right < 8192.0f &&
             bottom < 8192.0f) {
    f.screen_width = right;
    f.screen_height = bottom;
  }
  const std::string name = NameOf(base, material);
  const uint32_t bits = Load32(base, state + kStateBits);
  if (name == "feedbackblend" || name == "feedbackfilmblend")
    f.blur = std::max(f.blur, static_cast<float>(f.corners_2d[start].color >> 24) / 255.0f);
  // "cinematic": the loading screen's movie, a new picture each frame in the video's own planes (run r5b1 decoded them
  // as textures until ngl_vk's room was full); left out, as what the game's GPU made
  if (name.rfind("postfx_color", 0) == 0 && REXCVAR_GET(waw_native_film_at_draw))  // stale W-1
    KeepDrawnFilm(base, state, pass, left, top, right, bottom, f);
  // [waw-decomp] 2026-12-14 movies: "cinematic" kept when its planes are found (MoviePlanes)
  std::array<std::array<uint32_t, 6>, 4> planes{};
  const bool movie = name == "cinematic" && REXCVAR_GET(waw_native_movies) &&
                     MoviePlanes(base, Load32(base, state + kStatePrim + kPrimDevice), pass, planes);
  const bool gpu_made = !movie && ReadsTheGamesPictures(base, pass);
  const bool additive = ((bits >> 4) & 0xFu) == kBlendOne;
  if (gpu_made || additive || (bits & DrawWrites::kColor) == 0) {
    f.corners_2d.resize(start);
    ++(gpu_made ? f.left_gpu_made : additive ? f.left_additive : f.left_no_color);
    return;
  }
  Draw2D& d = f.draws_2d.emplace_back();
  d.first_corner = static_cast<uint32_t>(start);
  d.corner_count = static_cast<uint32_t>(f.corners_2d.size() - start);
  d.material = material;
  d.opaque = (bits & 0xFu) == 0;
  const uint32_t device = Load32(base, state + kStatePrim + kPrimDevice);
  if (movie) {  // [waw-decomp] 2026-12-14 movies
    d.movie = true;
    d.planes = planes;
    // the movie covers the screen exactly; the title's overlays drift past its right edge (1342 to 2302 wide, runs
    // waw-l60mv / w60mv), and the largest quad's size then pressed the whole 2D to the left
    if (left <= 1.0f && top <= 1.0f && right >= 320.0f && bottom >= 200.0f) {
      f.movie_width = right;
      f.movie_height = bottom;
    }
    return;
  }
  const int slot = ColorMapSlot(base, material, pass);
  if (slot >= 0 && Readable(device)) DeviceTexture(base, device, uint32_t(slot), d.fetch);  // else its color alone
}

// [split-detail] 2026-12-23: black where no view shows, as on the consoles. The 3D picture starts from the level's fog
// color (ngl_vk_set_clear_color) and split screen's views don't cover it all. Put before the 2D, which goes on top.
void PaintBars(const split_screen::ViewPlaces& places, float screen_width, float screen_height,
               std::vector<ngl_vk_vertex>& quads) {
  std::vector<ngl_vk_vertex> bars;
  for (const std::array<float, 4>& part : places.BarFractions()) {
    const float left = part[0] * screen_width, top = part[1] * screen_height;
    const float right = part[2] * screen_width, bottom = part[3] * screen_height;
    const std::array<std::pair<float, float>, 6> corners{{{left, top}, {right, top}, {left, bottom},
                                                          {left, bottom}, {right, top}, {right, bottom}}};
    for (const auto& [x, y] : corners) {
      ngl_vk_vertex v{};
      v.x = x;
      v.y = y;
      v.color = 0xFF000000u;
      bars.push_back(v);
    }
  }
  if (quads.size() + bars.size() <= kMax2DCorners) quads.insert(quads.begin(), bars.begin(), bars.end());
}

// The kept 2D as ngl_vk's quads (Keep2D), and on a saved frame one line of what they are.
void Quads2D(const uint8_t* base, uint64_t frame, bool saved, const Frame& kept, std::vector<ngl_vk_vertex>& out) {
  std::string names;
  for (size_t k = 0; k < kept.draws_2d.size(); ++k) {
    const Draw2D& d = kept.draws_2d[k];
    const uint32_t texture = d.movie ? MovieTexture(base, d.planes) : TextureFor(base, d.fetch);  // 12-14 movies
    for (uint32_t i = 0; i < d.corner_count; ++i) {
      const Corner2D& c = kept.corners_2d[d.first_corner + i];
      ngl_vk_vertex v{};
      v.x = c.x;
      v.y = c.y;
      v.u = c.u;
      v.v = c.v;
      v.color = c.color;
      v.textured = texture == 0 ? 0.0f : d.opaque ? 1.0f : 2.0f;  // the color alone, the picture opaque, with alpha
      v.texture = texture;
      out.push_back(v);
    }
    if (saved && k < 10) {  // round 5 (r5d): with the coordinates' range and the texture's format and size
      const Corner2D& c = kept.corners_2d[d.first_corner];
      float u0 = 1e30f, u1 = -1e30f, v0 = 1e30f, v1 = -1e30f;
      for (uint32_t i = 0; i < d.corner_count; ++i) {
        const Corner2D& e = kept.corners_2d[d.first_corner + i];
        u0 = std::min(u0, e.u), u1 = std::max(u1, e.u), v0 = std::min(v0, e.v), v1 = std::max(v1, e.v);
      }
      char text[240];
      std::snprintf(text, sizeof text,
                    "%s\"%s\" (%u corners, the first at %.0f %.0f, color %08X, u %.3f to %.3f, v %.3f to %.3f, "
                    "texture %s: format %u, %ux%u)",
                    names.empty() ? "" : ", ", NameOf(base, d.material).c_str(), d.corner_count, c.x, c.y, c.color,
                    u0, u1, v0, v1, texture ? "yes" : "no", d.fetch[1] & 0x3Fu, (d.fetch[2] & 0x1FFFu) + 1u,
                    ((d.fetch[2] >> 13) & 0x1FFFu) + 1u);
      names += text;
    }
  }
  if (saved) {
    REXLOG_INFO("waw: native Vulkan: frame {}: 2D: {} draws kept ({} corners); left out: {} reading the game's GPU "
                "pictures, {} additive, {} writing no color, {} unread, {} past the cap; the screen {:.0f}x{:.0f} from "
                "its whole-screen quads (0: none, 1280x720 taken); blur {:.2f}; the first: {}", frame,
                kept.draws_2d.size(), out.size(), kept.left_gpu_made, kept.left_additive, kept.left_no_color,
                kept.left_unread, kept.left_over_cap, kept.screen_width,
                kept.screen_height, kept.blur, names.empty() ? std::string("none") : names);
  }
}

// [waw-decomp/waw2] 2026-11-24 round 8 (draft): how a blended draw goes onto what's behind it, from the same state
// word: destination ONE (2) is added (the PC zones' "mc_sky_noncubemap_add" skies, Makin's and Nacht der Untoten's
// moon glow, read in the Steam copy's zone names: every campaign level's sky is a skybox model, none a cube), else by
// its alpha. ngl_vk's add is behind + color x alpha: source ONE draws with an opaque alpha come out the same.
// [acct2-bro] 2026-11-28 iw3fix1128 (C8): BlendOf is now BlendFor, for every blended 3D draw (it was the sky's alone:
// the world's and the models' blended draws were all drawn by alpha). GFXS0's factors (bits 0-3 source, 4-7
// destination: 1 zero, 2 one, 3 source color, 5 source alpha, 6 one less source alpha, 8 one less destination alpha,
// 9 destination color) and its operation (bits 8-10: 1 add, 2 subtract, 3 reverse subtract, 4 min, 5 max), as the mod
// tools' statemaps write them (KisakCOD's r_state.h has the same fields):
//   - multiply.sm (zero, source color) and (destination color, zero): behind x color, NGL_VK_BLEND_MULTIPLY (behind x
//     color + behind x (1 - alpha)) over a copy of the map with alpha 1 (Call of Duty 2's 1,3 / 9,1);
//   - premulalpha.sm (one, one less source alpha): color + behind x (1 - alpha), NGL_VK_BLEND_PREMULTIPLIED;
//   - one, one: behind + color, NGL_VK_BLEND_ADD (behind + color x alpha) over a copy with alpha 1 (CoD2's 4z9);
//   - any other destination one (source alpha, one less destination alpha): NGL_VK_BLEND_ADD, as the sky's before;
//   - reverse subtract onto destination one: behind - color x alpha, NGL_VK_BLEND_SUBTRACT;
//   - the rest (source alpha, one less source alpha; and subtract, min, max, which ngl_vk has no pipeline for): by
//     alpha, as before.
struct BlendKind {
  uint32_t blend = NGL_VK_BLEND_ALPHA;
  bool opaque_map = false;  // drawn over the map's copy with alpha 1 (BakedTextureFor's opaque)
};
BlendKind BlendFor(uint32_t state_bits) {
  const uint32_t source = state_bits & 0xFu, destination = (state_bits >> 4) & 0xFu;
  const uint32_t operation = (state_bits >> 8) & 7u;
  constexpr uint32_t kZero = 1, kOne = 2, kSourceColor = 3, kSourceAlpha = 5, kInverseSourceAlpha = 6;
  constexpr uint32_t kDestinationColor = 9, kReverseSubtract = 3;
  if (operation > kReverseSubtract || operation == 2) return {};
  if (operation == kReverseSubtract)
    return destination == kOne && source == kSourceAlpha ? BlendKind{NGL_VK_BLEND_SUBTRACT, false} : BlendKind{};
  if ((source == kZero && destination == kSourceColor) || (source == kDestinationColor && destination == kZero))
    return {NGL_VK_BLEND_MULTIPLY, true};
  if (source == kOne && destination == kInverseSourceAlpha) return {NGL_VK_BLEND_PREMULTIPLIED, false};
  if (destination == kOne) return {NGL_VK_BLEND_ADD, source == kOne};
  return {};
}

uint32_t AlphaOf(uint32_t state_bits) {
  const uint32_t source = state_bits & 0xFu, destination = (state_bits >> 4) & 0xFu;
  if (source != 0 && !(source == 2 && destination == 1)) return NGL_VK_ALPHA_BLEND;
  return (state_bits & 0x800u) == 0 ? NGL_VK_ALPHA_TEST : NGL_VK_ALPHA_OPAQUE;
}

// [waw-decomp/waw2] 2026-11-23 round 7: an unblended draw's alpha test as the device had it at the draw (KeepMesh's
// color_control and alpha_ref), given to ngl_vk as the draw's own cut (alpha_cut, as Call of Duty 3's native side
// gives its leaves theirs). Off, or "always": opaque; "greater or equal": cut at the reference; "greater": one step
// (1/255) above it. ngl_vk's cut can't draw the other functions (never, less, equal, less or equal, not equal), so
// those draws keep the state word's test (AlphaOf). Returns whether the device's test was taken.
constexpr uint32_t kAlphaGreater = 4, kAlphaGreaterOrEqual = 6, kAlphaAlways = 7;  // RB_COLORCONTROL bits 0-2
constexpr uint32_t kAlphaLess = 1, kAlphaLessOrEqual = 3;  // [acct2-bro] 2026-11-28 iw3fix1128 (C8)

// [acct2-bro] 2026-11-28 iw3fix1128 (C8): "less" and "less or equal" (IW3's GFXS0_ATEST_LT_128) were left to the
// state word's test, at or above one half: exactly the texels the game drops. They are drawn now with `turned` set:
// the caller gives the draw its map's copy with alpha 1 - alpha (BakedTextureFor), and alpha < r is 1 - alpha >
// 1 - r, so the cut is 1 - r one step up (less), or 1 - r (less or equal). The filtered alpha turns the same way
// (1 - x is linear), and an alpha-tested opaque draw uses its alpha for nothing else.
bool AlphaTestOf(const MeshDraw& m, ngl_vk_mesh_draw& d, bool& turned) {
  turned = false;
  if (!m.device_alpha || d.alpha == NGL_VK_ALPHA_BLEND || !REXCVAR_GET(waw_native_device_alpha)) return false;
  const uint32_t function = m.color_control & 7u;
  const bool on = (m.color_control & 8u) != 0;
  const float reference = std::isfinite(m.alpha_ref) ? std::clamp(m.alpha_ref, 0.0f, 1.0f) : 0.5f;
  if (!on || function == kAlphaAlways || (function == kAlphaGreaterOrEqual && reference <= 0.0f)) {
    d.alpha = NGL_VK_ALPHA_OPAQUE;
    return true;
  }
  if (function == kAlphaLessOrEqual && reference >= 1.0f) {  // every texel kept
    d.alpha = NGL_VK_ALPHA_OPAQUE;
    return true;
  }
  if ((function == kAlphaLess || function == kAlphaLessOrEqual) && !m.layer) {
    turned = true;
    d.alpha = NGL_VK_ALPHA_TEST;
    const float cut = 1.0f - reference + (function == kAlphaLess ? 1.0f / 255.0f : 0.0f);
    d.alpha_cut = std::clamp(cut, 1.0f / 255.0f, 1.0f);
    return true;
  }
  if (function != kAlphaGreater && function != kAlphaGreaterOrEqual) return false;
  d.alpha = NGL_VK_ALPHA_TEST;
  d.alpha_cut = function == kAlphaGreater ? std::min(reference + 1.0f / 255.0f, 1.0f) : reference;
  return true;
}

// [waw-decomp/waw2] 2026-11-23 round 7: the first few draws whose test from the device is not the state word's (a
// different kind, or a cut away from one half), for the record
void LogDeviceAlpha(const MeshDraw& m, uint32_t word_alpha, const ngl_vk_mesh_draw& d) {
  static int logged = 0;
  if (logged >= 8) return;
  ++logged;
  static const char* const kinds[] = {"opaque", "alpha-tested", "blended"};
  REXLOG_INFO("waw: native side: alpha test from the device: state word {:08X} ({}), RB_COLORCONTROL {:08X}, "
              "reference {:.3f}: drawn {}, cut {:.3f}; surface type {}", m.state_bits,
              word_alpha < 3 ? kinds[word_alpha] : "?", m.color_control, m.alpha_ref,
              d.alpha < 3 ? kinds[d.alpha] : "?", d.alpha_cut, m.surface_type);
}

// [waw-decomp-waw] 2026-11-11 round 3: a model's light from its block (ModelLightAt) as ngl_vk's irradiance rows and
// their third-degree term (ngl_vk.h irradiance_rows, irradiance_cubic; Call of Duty 2's light grid uses them so). The
// texture's lookup blends the eight texels by (1 +- t.x)(1 +- t.y)(1 +- t.z) / 8, t the normal divided by its
// largest part; taking t as the unit normal itself (equal along the axes, a little less one-sided between them), the
// light 2 x L.rgb is A + B . t + the three products of two parts + D t.x t.y t.z, A, B, C and D sums of the texels
// with the signs of their corners, all in the world's axes. The rows are in the mesh's own space, so they are turned
// by the placement's three rows made unit length (the mesh's axes in the world). The sun's share is the texels'
// alpha blended the shader's way toward the sun, and scales the sun's color.
void ModelLightRows(const MeshDraw& m, bool sun, ngl_vk_mesh_draw& d) {
  float axis[3][3];  // axis[j]: the mesh's axis j in the world, of unit length
  for (int j = 0; j < 3; ++j) {
    const float* row = &m.world[4 * j];
    const float length = std::sqrt(row[0] * row[0] + row[1] * row[1] + row[2] * row[2]);
    for (int k = 0; k < 3; ++k) axis[j][k] = length > 0.0f ? row[k] / length : (j == k ? 1.0f : 0.0f);
  }
  float a[3] = {}, b[3][3] = {}, pairs[3][3] = {}, d_term[3] = {};  // pairs: xy, yz, zx
  for (int corner = 0; corner < 8; ++corner) {
    float sign[3];
    for (int k = 0; k < 3; ++k) sign[k] = ((corner >> k) & 1) ? 1.0f : -1.0f;
    for (int c = 0; c < 3; ++c) {
      const float v = 2.0f * m.light_texels[corner][c] / 8.0f;  // the shader's 2 x L.rgb, the weights' 1/8
      a[c] += v;
      for (int k = 0; k < 3; ++k) b[k][c] += sign[k] * v;
      pairs[0][c] += sign[0] * sign[1] * v;
      pairs[1][c] += sign[1] * sign[2] * v;
      pairs[2][c] += sign[2] * sign[0] * v;
      d_term[c] += sign[0] * sign[1] * sign[2] * v;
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
    d.irradiance_cubic[c] = d_term[c];
    d.ambient[c] = a[c];
  }
  for (int k = 0; k < 3; ++k)
    for (int j = 0; j < 3; ++j) d.irradiance_cubic_axes[k][j] = axis[j][k];  // world axis k in the mesh's space
  // the sun's share toward the sun: the lookup at the sun's way divided by its largest part
  float toward[3] = {m.sun_direction[0], m.sun_direction[1], m.sun_direction[2]};
  const float largest = std::max({std::fabs(toward[0]), std::fabs(toward[1]), std::fabs(toward[2])});
  float share = 0.0f;
  for (int corner = 0; corner < 8; ++corner) {
    float weight = 1.0f;
    for (int k = 0; k < 3; ++k) {
      const float t = largest > 0.0f ? toward[k] / largest : 0.0f;
      weight *= 0.5f * (1.0f + (((corner >> k) & 1) ? t : -t));
    }
    share += weight * m.light_texels[corner][3];
  }
  for (int k = 0; k < 3; ++k) d.light_color[k] = sun ? d.light_color[k] * std::clamp(share, 0.0f, 1.0f) : 0.0f;
}

// The share of its lamp that the game worked out for a model beforehand: the alpha of its block of the model lighting
// texture, read by the normal as the block's colors are (ModelLightRows). The blend of the eight texels by
// (1 +- t.x)(1 +- t.y)(1 +- t.z) / 8 written out: 1, x, y, z, xy, yz, zx, xyz (ngl_vk.h lamp_baked). All 0 for a model
// whose block couldn't be read: the lamp then lights it only where its shadow map says so.
void LampShareOf(const MeshDraw& m, float baked[8]) {
  std::fill(baked, baked + 8, 0.0f);
  if (!m.model_light) return;
  for (int corner = 0; corner < 8; ++corner) {
    const float x = (corner & 1) ? 1.0f : -1.0f, y = (corner & 2) ? 1.0f : -1.0f, z = (corner & 4) ? 1.0f : -1.0f;
    const float signs[8] = {1.0f, x, y, z, x * y, y * z, z * x, x * y * z};
    for (int k = 0; k < 8; ++k) baked[k] += signs[k] * m.light_texels[corner][3] / 8.0f;
  }
}

// A draw into a lamp's shadow map: its shape, the holes its alpha test cuts, and the side the game drops (a lampshade
// is drawn from its outside only, so the lamp in it shines through its inside). False when it has no mesh.
bool LampCasterDraw(const uint8_t* base, const MeshDraw& m, uint32_t& built, ngl_vk_mesh_draw& d) {
  d = ngl_vk_mesh_draw{};
  // as SetMeshes: corners given frame by frame only with the window's picture; a saved frame's mesh has them itself
  d.mesh = NativeVulkanOn() && m.surface_type == kSkinnedSurfaceType ? SkinnedMeshFor(base, m, built, d.corners)
                                                                     : MeshFor(base, m, built);
  if (d.mesh == 0) return false;
  d.texture = TextureFor(base, m.color_fetch);
  const uint32_t word_alpha = AlphaOf(m.state_bits) == NGL_VK_ALPHA_TEST ? NGL_VK_ALPHA_TEST : NGL_VK_ALPHA_OPAQUE;
  d.alpha = word_alpha;
  bool turned = false;
  if (AlphaTestOf(m, d, turned) && turned) {  // as SetMeshes: a "less than" test over the map's turned copy
    const uint32_t map = d.texture != 0 ? BakedTextureFor(base, m.color_fetch, kNoTint, false, false, true) : 0;
    if (map != 0) {
      d.texture = map;
    } else {
      d.alpha = word_alpha;
      d.alpha_cut = 0.0f;
    }
  }
  DroppedSide::Give(base, m.state_bits, d);
  std::memcpy(d.world, m.world, sizeof d.world);
  std::memcpy(d.view_projection, m.view_projection, sizeof d.view_projection);
  TurnDepthOver(d.view_projection);
  return true;
}

// How far the game moves a shadow caster away from its light (82432DC8, state bits 0x30): sm_polygonOffsetScale and
// sm_polygonOffsetBias; the dvars' own defaults (2 and 0.5) when they aren't found. slope: GameOffset's (82431440).
struct ShadowOffset {
  float scale = 2.0f, bias = 0.5f;
};
ShadowOffset ReadShadowOffset(const uint8_t* base, bool slope) {
  constexpr uint32_t kBiasDvar = 0x84E4B33Cu, kScaleDvar = 0x84E4B038u;  // dvar_s pointers
  ShadowOffset offset;
  const uint32_t bias = Load32(base, kBiasDvar), scale = Load32(base, kScaleDvar);
  if (Readable(bias) && Readable(scale) && GuestText(base, Load32(base, bias)) == "sm_polygonOffsetBias" &&
      GuestText(base, Load32(base, scale)) == "sm_polygonOffsetScale") {
    const float read_bias = LoadF32(base, bias + kDvarCurrent), read_scale = LoadF32(base, scale + kDvarCurrent);
    if (std::isfinite(read_bias) && std::isfinite(read_scale)) offset = {read_scale, read_bias};
  }
  if (!slope) offset = {0.0f, 2.0f * offset.bias};
  return offset;
}

// Hands the kept frame's draws to ngl_vk; the summary says what was made.
std::string SetMeshes(const uint8_t* base, const Frame& kept) {
  std::vector<ngl_vk_mesh_draw> draws;
  draws.reserve(kept.meshes.size() + 8);
  LampFrame lamps(base, kept.lamp_shadow_maps);
  uint32_t lamp_lit = 0, lamp_not_drawn = 0;  // draws given their lamp, and those whose lamp can't be drawn
  uint32_t lamp_without_share = 0;  // world draws of a lamp without the lightmap that holds its share
  uint32_t lamp_other_offset = 0;   // casters whose pass asks for another offset than the shadow maps'
  const int test = REXCVAR_GET(waw_debug_native_light_test);
  // [waw-decomp-waw] 2026-11-11 round 4: the sky box first (KeepSky, SkyBoxFor), with the first world draw's
  // view-projection; not with the light test's 11
  uint32_t sky_faces = 0, sky_draws = 0, water_draws = 0;  // water_draws: round 10
  uint32_t sky_own_view = 0;  // [waw-decomp] 2026-12-08 stale W-2: sky models through their own viewport's view
  const float* world_view = nullptr;  // the first world draw's view-projection, for a sky pass without its own
  for (const MeshDraw& m : kept.meshes)
    if (m.stride == kWorldStride && !m.sky) {
      world_view = m.view_projection;
      break;
    }
  // [acct2-bro] 2026-11-28 iw3fix1128 b2 (D2): each view's place and its first world draw (its sky box)
  const split_screen::ViewPlaces places = PlacesOfViews(kept.meshes);  // [split-detail] 2026-12-22
  std::map<std::array<int32_t, 4>, const MeshDraw*> views;
  for (const MeshDraw& m : kept.meshes)
    if (m.stride == kWorldStride) views.emplace(m.viewport, &m);
  {
    const std::string seen = places.Text();
    if (seen != g_split.last) {
      g_split.last = seen;
      REXLOG_INFO("waw: native side: iw3fix: the world draws' viewports now: {}", seen);
    }
    g_split.frames_split += places.Split();
  }
  if (kept.sky && test != 11) {
    const auto world = std::find_if(kept.meshes.begin(), kept.meshes.end(),
                                    [](const MeshDraw& m) { return m.stride == kWorldStride; });
    if (const SkyBox* box = SkyBoxFor(base, kept.sky_fetch); box != nullptr && world != kept.meshes.end()) {
      if (places.Split()) {  // [acct2-bro] b2 (D2): one box for each view, through its own draws'
        for (const auto& [v, first] : views) {
          std::vector<ngl_vk_mesh_draw> faces;
          AddSkyBox(*box, first->view_projection, faces);
          for (ngl_vk_mesh_draw& face : faces) {
            places.MoveInto(v, face.view_projection);
            places.AddDraw(v, face, draws);
          }
          sky_faces += 6;
        }
      } else {
        AddSkyBox(*box, world->view_projection, draws);
        sky_faces = 6;
      }
    }
  }
  uint32_t built = 0, failed = 0, textured = 0, lightmapped = 0, blended = 0, models = 0, sunlit = 0;
  uint32_t model_lit = 0;  // models lit by their block of the model lighting texture [waw-decomp-waw] 2026-11-11
  uint32_t layers = 0;     // second layers drawn over layered world draws (LayerOf) [waw-decomp-waw] 2026-11-11
  uint32_t fogged = 0;     // draws given the fog (FogOf) [waw-decomp-waw] 2026-11-11 round 4
  // [waw-decomp/waw2] 2026-11-23 round 7 (AlphaTestOf): draws given the device's alpha test, those of them unlike
  // the state word's, and alpha-tested draws whose function ngl_vk can't draw
  uint32_t device_tests = 0, device_unlike = 0, device_undrawable = 0;
  const int only_surface = REXCVAR_GET(waw_debug_native_only_surface);
  // [acct2-bro] 2026-11-28 iw3fix1128 b2 (D1): the game's polygon offset this frame (GameDepthState); its slope part
  // on ngl_vk's decal pipelines (n 1's: -1 x r_polygonOffsetScale turned over, so r_polygonOffsetScale)
  const GameOffset game_offset = ReadGameOffset(base);
  ngl_vk_set_decal_depth_bias(0.0f, game_offset.known && game_offset.slope ? game_offset.scale : 0.0f);
  static uint64_t order_frame = 0;  // waw_debug_native_decal_order: every 600 frames (DecalOrder)
  const bool order = REXCVAR_GET(waw_debug_native_decal_order) && ++order_frame % 600u == 300u;
  std::vector<OrderDraw> order_draws;
  for (const MeshDraw& m : kept.meshes) {
    if (only_surface >= 0 && m.surface_type != static_cast<uint32_t>(only_surface)) continue;
    uint32_t frame_corners = 0;  // [waw-decomp-waw] 2026-11-11 round 5: SkinnedMeshFor, with the window's picture
    uint32_t mesh = 0;
    if (NativeVulkanOn() && m.surface_type == kSkinnedSurfaceType) {
      const auto skinned_start = std::chrono::steady_clock::now();  // round 6: its share (WindowCost)
      mesh = SkinnedMeshFor(base, m, built, frame_corners);
      g_parts.skinned_ms += MillisecondsSince(skinned_start);
    } else if (NativeVulkanOn() && m.sky &&
               (m.uv_scroll[0] != 0.0f || m.uv_scroll[1] != 0.0f || m.sky_transition >= 0.0f)) {
      mesh = SkyScrollMeshFor(base, m, built, frame_corners);  // [waw-decomp/waw2] 2026-11-24 round 8 (draft)
    } else {
      mesh = MeshFor(base, m, built);
    }
    if (mesh == 0) {
      ++failed;
      continue;
    }
    ngl_vk_mesh_draw d{};
    d.mesh = mesh;
    d.corners = frame_corners;
    d.tint = 0x7F7F7Fu;  // a draw without a texture: mid grey (not 0x808080: bit 23 is one of ngl_vk's flags)
    d.texture = test == 3 ? WhiteTexture() : TextureFor(base, m.color_fetch);
    d.alpha = AlphaOf(m.state_bits);
    if (REXCVAR_GET(waw_native_one_side)) DroppedSide::Give(base, m.state_bits, d);
    const uint32_t word_alpha = d.alpha;  // [waw-decomp/waw2] 2026-11-23 round 7: the device's test (AlphaTestOf)
    bool turned = false;                  // [acct2-bro] 2026-11-28 iw3fix1128 (C8): a "less than" test
    if (AlphaTestOf(m, d, turned)) {
      // [acct2-bro] 2026-11-28 iw3fix1128 (C8): over the map's copy with alpha 1 - alpha; without one (no map, the
      // light test's 3, or no room), the state word's test as before
      const uint32_t turned_map =
          turned && test != 3 && d.texture != 0 ? BakedTextureFor(base, m.color_fetch, kNoTint, false, false, true) : 0;
      if (turned && turned_map != 0) {
        d.texture = turned_map;
        ++g_iwfix_draws.turned;
      } else if (turned) {
        d.alpha = word_alpha;
        d.alpha_cut = 0.0f;
      }
      ++device_tests;
      const bool half = d.alpha != NGL_VK_ALPHA_TEST || std::fabs(d.alpha_cut - 0.5f) < 1.5f / 255.0f;
      if (d.alpha != word_alpha || !half) {
        ++device_unlike;
        LogDeviceAlpha(m, word_alpha, d);
      }
    } else if (m.device_alpha && d.alpha != NGL_VK_ALPHA_BLEND && (m.color_control & 8u) != 0) {
      ++device_undrawable;
    }
    std::memcpy(d.world, m.world, sizeof(d.world));
    std::memcpy(d.view_projection, m.view_projection, sizeof(d.view_projection));
    // the sun: the way its light travels, and its color (none for a pass without it, or with the test's 1)
    const bool sun = m.sunlit && test != 1;
    const float length = std::sqrt(m.sun_direction[0] * m.sun_direction[0] + m.sun_direction[1] * m.sun_direction[1] +
                                   m.sun_direction[2] * m.sun_direction[2]);
    for (int k = 0; k < 3; ++k) {
      d.light_direction[k] = sun && length > 0.0f ? -m.sun_direction[k] / length : 0.0f;
      d.light_color[k] = sun ? std::clamp(m.sun_color[k], 0.0f, 4.0f) : 0.0f;
    }
    if (m.sky) {
      // [waw-decomp-waw] 2026-11-11 round 4: the sky's model, its texture as it is (sky_noncubemap.hlsl's own
      // numbers, its pass's vertex c63 and code constant 0x12 in c22, not read yet) and fogged as the world is (its
      // pass takes the fog: code constants 0x2A in vertex c21 and 0x2B in pixel c0, run r4c1), scaled out around the
      // eye to kSkyRadius so the world stays in front of it (the game draws it without writing depth, which ngl_vk's
      // opaque draws can't); not with the light test's 11; a cube's sky is the box's (AddSkyBox). Shaded by its
      // corners' color once (white: its texture as it is), as ngl_vk fogs no unlit draw. Run r4c1 drew it unlit and
      // unfogged: a deeper blue than the game's hazy sky, diff 19.9 at 4800 against r4b1's 17.3 without it.
      if (test == 11 || ((m.color_fetch[5] >> 9) & 3u) == 3u || d.texture == 0) continue;
      d.shading = NGL_VK_SHADE_VERTEX_COLOR;
      d.light_once = 1;
      for (int k = 0; k < 3; ++k) d.light_color[k] = 0.0f;
      // [waw-decomp/waw2] round 8: add too; [acct2-bro] 2026-11-28 iw3fix1128 (C8): BlendFor, below, for every draw
      float reach = 0.0f;  // the placement's largest scale x the model's farthest corner
      for (int j = 0; j < 3; ++j)
        reach = std::max(reach, std::sqrt(m.world[4 * j] * m.world[4 * j] + m.world[4 * j + 1] * m.world[4 * j + 1] +
                                          m.world[4 * j + 2] * m.world[4 * j + 2]));
      reach *= m.sky_radius;
      const float scale = reach > 0.0f ? kSkyRadius / reach : 1.0f;
      for (int k = 0; k < 15; ++k)
        if (k % 4 != 3) d.world[k] *= scale;  // the three axes and the move from the eye: the same ways, farther
      if (m.sky_view_missing) {
        const float* sky_view = world_view;  // [waw-decomp] 2026-12-08 stale W-2: its own viewport's first world draw
        if (REXCVAR_GET(waw_native_sky_view_per_view))
          if (const auto own = views.find(m.viewport); own != views.end()) {
            sky_view = own->second->view_projection;
            ++sky_own_view;
          }
        if (sky_view == nullptr) continue;
        std::memcpy(d.view_projection, sky_view, sizeof(d.view_projection));
      }
      // [acct2-bro] 2026-11-28 iw3fix1128 (C8): behind everything, not at 16,384; a blended layer just before the dome
      SkyAtFarDepth(d.view_projection, d.alpha == NGL_VK_ALPHA_BLEND ? kSkyLayerDepth : kSkyDepth);
      ++sky_draws;
    } else if (m.water && m.stride == kWorldStride) {
      // [waw-decomp/waw2] 2026-11-24 round 10: still water in one color, unlit (WaterColorOf), not its color map
      if (const uint32_t solid = SolidTexture(m.water_rgb)) d.texture = solid;
      d.shading = NGL_VK_SHADE_UNLIT;
      ++water_draws;
    } else if (m.light_pass.IsOne()) {
      d.shading = NGL_VK_SHADE_LIGHT;
      m.light_pass.Light(d);
      if (m.light_pass.kind() == LightPass::Kind::kSpot && !lamps.Light(m.lamp, NGL_VK_LAMP_SHARE_CONE, d)) {
        ++lamp_not_drawn;
        continue;
      }
    } else if (m.stride == kWorldStride) {
      // the world: the lightmap's color plus the sun's by the share the lightmap's alpha gives it (LightmapFor)
      d.lightmap = test == 2 ? 0 : LightmapFor(base, m);
      d.shading = d.lightmap ? NGL_VK_SHADE_LIGHTMAP : NGL_VK_SHADE_UNLIT;
      if (d.lightmap) {
        d.lit = 1;
        d.lightmap_scale = test == 5 ? 1.0f : test == 6 ? 4.0f : kLightmapScale;
        for (int k = 0; k < 3; ++k) d.light_color[k] /= d.lightmap_scale;  // the sun itself is not scaled
        if (m.lamp.IsOne())
          ++(lamps.Light(m.lamp, NGL_VK_LAMP_SHARE_LIGHTMAP, d) ? lamp_lit : lamp_not_drawn);
        lamp_without_share += m.lamp.IsOne() && m.sun_map_fetch[0] == 0;
        ++lightmapped;
      }
    } else {
      // a model: the sun and its block of the model lighting texture (ModelLightRows, [waw-decomp-waw] 2026-11-11
      // round 3), or a flat stand-in for that light when the block couldn't be read (and with the light test's 7)
      d.shading = NGL_VK_SHADE_LIGHT;
      d.lit = 1;
      if (m.model_light && test != 7) {
        ModelLightRows(m, sun, d);
        ++model_lit;
      } else {
        for (int k = 0; k < 3; ++k) d.ambient[k] = kModelAmbient;
      }
      if (m.lamp.IsOne()) {
        LampShareOf(m, d.lamp_baked);
        ++(lamps.Light(m.lamp, NGL_VK_LAMP_SHARE_NORMAL, d) ? lamp_lit : lamp_not_drawn);
      }
      ++models;
    }
    // [waw-decomp-waw] 2026-11-11 round 4: the fog (FogOf; not with the light test's 9), and a layered world draw's
    // first color map with its tint and cut (BakedTextureFor; opaque when cut, black where the cut hides it; not with
    // the light tests 3, 8 and 10)
    if (test != 9) FogOf(m, d);
    fogged += d.fog[0] < 0.0f || d.fog[1] > d.fog[0];  // [waw-decomp/waw2] round 7: or exponential
    const bool layered = m.layer && d.lightmap != 0 && test != 3 && test != 8;
    if (layered && test != 10) {
      const uint32_t baked = BakedTextureFor(base, m.color_fetch, m.tint, m.layer_cut);
      if (baked != 0) d.texture = baked;
      if (baked != 0 && m.layer_cut) d.alpha = NGL_VK_ALPHA_OPAQUE;
    }
    // [acct2-bro] 2026-11-28 iw3fix1128 (C8): a blended draw goes on as its state word's factors say (BlendFor); a
    // ONE + ONE or multiply draw over its map's copy with alpha 1 (not water's one color, nor a layered draw's tinted
    // map, nor the light test's white)
    if (d.alpha == NGL_VK_ALPHA_BLEND) {
      const BlendKind kind = BlendFor(m.state_bits);
      d.blend = kind.blend;
      const bool opaque_map = m.light_pass.IsOne() ? m.light_pass.covers_its_surface() : kind.opaque_map;
      if (opaque_map && !m.water && !layered && test != 3 && d.texture != 0) {
        if (const uint32_t opaque = BakedTextureFor(base, m.color_fetch, kNoTint, false, true)) d.texture = opaque;
      }
      ++(d.blend == NGL_VK_BLEND_MULTIPLY        ? g_iwfix_draws.multiply
         : d.blend == NGL_VK_BLEND_PREMULTIPLIED ? g_iwfix_draws.premultiplied
         : d.blend == NGL_VK_BLEND_SUBTRACT      ? g_iwfix_draws.subtract
         : d.blend == NGL_VK_BLEND_ADD           ? (kind.opaque_map ? g_iwfix_draws.one_one : g_iwfix_draws.add)
                                                 : g_iwfix_draws.alpha);
    }
    if (!m.sky) {  // [acct2-bro] 2026-11-28 iw3fix1128 b2 (D1): its depth state (GameDepthState)
      OrderDraw o;
      if (order) std::memcpy(o.before, d.view_projection, sizeof o.before);
      o.move = GameDepthState(m, game_offset, d);
      if (order && m.stride == kWorldStride && order_draws.size() < 8192) {
        o.m = &m;
        std::memcpy(o.world, d.world, sizeof o.world);
        std::memcpy(o.after, d.view_projection, sizeof o.after);
        o.wall = d.alpha != NGL_VK_ALPHA_BLEND && (m.state_bits1 & (kGfxs1DepthWrite | kGfxs1PolygonOffset)) == 1u;
        if (o.wall || o.move != 0.0f || d.blend == NGL_VK_BLEND_DECAL) order_draws.push_back(o);
      }
    }
    places.MoveInto(m.viewport, d.view_projection);  // [acct2-bro] b2 (D2): its player's part
    g_split.placed += places.IsPart(m.viewport);
    sunlit += sun;
    textured += d.texture != 0;
    blended += d.alpha == NGL_VK_ALPHA_BLEND;
    places.AddDraw(m.viewport, d, draws);
    if (m.sky) {  // [waw-decomp/waw2] 2026-11-24 round 8 (draft): a transition sky's second map over its first
      ngl_vk_mesh_draw second_map;
      if (SkyTransitionDraw(base, m, d, second_map)) places.AddDraw(m.viewport, second_map, draws);
    }
    // [waw-decomp-waw] 2026-11-11 round 3: a layered world draw's second layer, drawn again over the first, lit the
    // same way, mixed in by its corners' share (LayerOf); not with the light tests 3 (no color maps) and 8
    if (layered) {
      const uint32_t layer_mesh = LayerMeshFor(base, m, built);
      const uint32_t layer_texture = BakedTextureFor(base, m.layer_fetch, test == 10 ? kNoTint : m.layer_tint, false);
      static int logged_alpha = 0;  // [waw-decomp-waw] 2026-11-11 round 4: how much the second map's alpha would take
      if (logged_alpha < 6 && layer_texture != 0) {
        ++logged_alpha;
        REXLOG_INFO("waw: native side: a second layer's color map at {:08X}: average alpha {:.1f} of 255 (its share in "
                    "the game's shader is the corner's green x this; ngl_vk's corner_alpha takes the green alone)",
                    m.layer_fetch[1] & 0x1FFFF000u, AverageAlpha(base, m.layer_fetch));
      }
      if (layer_mesh != 0 && layer_texture != 0) {
        ngl_vk_mesh_draw second = d;
        second.mesh = layer_mesh;
        second.texture = layer_texture;
        second.alpha = NGL_VK_ALPHA_BLEND;
        second.blend = NGL_VK_BLEND_ALPHA;
        second.corner_alpha = 1;
#ifdef NGL_VK_CORNER_TIMES_MAP
        // [waw-decomp/waw2] 2026-11-24 round 8 (draft): the share as the game's shader takes it, the corner's green
        // times the second map's own alpha (ngl_vk's corner_alpha 2, proposed; a map opaque everywhere: the same)
        second.corner_alpha = NGL_VK_CORNER_TIMES_MAP;
#endif
        places.AddDraw(m.viewport, second, draws);
        ++layers;
      }
    }
  }
  for (const uint32_t map : lamps.maps_in_use()) {
    lamps.BeginMap();
    for (const MeshDraw& m : kept.lamp_casters) {
      ngl_vk_mesh_draw caster;
      if (m.lamp_map != map || !LampCasterDraw(base, m, built, caster)) continue;
      lamps.AddCaster(caster);
      lamp_other_offset += (m.state_bits1 & kGfxs1PolygonOffset) != kGfxs1PolygonOffset;
    }
  }
  if (order) DecalOrder(base, order_draws, order_frame);  // [acct2-bro] 2026-11-28 iw3fix1128 b2 (D1)
  // the closed shapes that the sea stays out of, each in its own view's part of the picture
  std::vector<ngl_vk_mesh_draw> cut_outs;
  for (const MeshDraw& m : kept.cut_out_draws) {
    uint32_t frame_corners = 0;
    ngl_vk_mesh_draw d{};
    d.mesh = NativeVulkanOn() && m.surface_type == kSkinnedSurfaceType
                 ? SkinnedMeshFor(base, m, built, frame_corners)
                 : MeshFor(base, m, built);
    if (d.mesh == 0) {
      ++failed;
      continue;
    }
    d.corners = frame_corners;
    std::memcpy(d.world, m.world, sizeof(d.world));
    std::memcpy(d.view_projection, m.view_projection, sizeof(d.view_projection));
    places.MoveInto(m.viewport, d.view_projection);
    places.AddDraw(m.viewport, d, cut_outs);
  }
  g_frame.cut_outs.Show(cut_outs);  // (kept is g_frame)
  const auto set_start = std::chrono::steady_clock::now();  // [waw-decomp-waw] 2026-11-11 round 6 (WindowCost)
  const ShadowOffset lamp_offset = ReadShadowOffset(base, game_offset.slope);
  lamps.GiveToRenderer(lamp_offset.scale, lamp_offset.bias);
  ngl_vk_set_meshes(draws.data(), static_cast<uint32_t>(draws.size()));
  if (NativeVulkanOn()) g_parts.set_meshes_ms += MillisecondsSince(set_start);
  // the sea, over the opaque scene (it is kept beside the frame's meshes: kept is g_frame)
  // [split-detail] 2026-12-23: the whole 3D scene, as before. The sea isn't placed view by view yet.
  const f2::DrawSizes sea_sizes = f2::DrawSizesNow();
  const SeaWater::Lender lender{[base](const TextureFetch& fetch) { return TextureFor(base, fetch); },
                                [](float view_projection[16]) { UsualDepth(view_projection); },
                               float(sea_sizes.scene_width), float(sea_sizes.scene_height)};
  if (!g_frame.sea.Show(base, lender)) g_forget = true;
  std::string callers;  // the left-out draws' callers (return addresses) and how many each
  for (const auto& [caller, count] : kept.stale_callers) {
    char text[32];
    std::snprintf(text, sizeof(text), "%s%08X x%u", callers.empty() ? " from " : ", ", caller, count);
    callers += text;
  }
  return std::to_string(draws.size()) + " draws (" + std::to_string(sky_faces) + " sky faces, " +
         std::to_string(sky_draws) + " of the sky's model (" + std::to_string(sky_own_view) +
         " through its own view; film at the film pass's draw so far: " + std::to_string(g_film_at_draw.whole) +
         " whole, " + std::to_string(g_film_at_draw.views) + " views, " +
         std::to_string(g_film_at_draw.misfit) + " misfit), " +
         std::to_string(water_draws) + " of still water in one color, " + g_frame.sea.Summary() + ", " +
         std::to_string(models) + " of models, " +
         std::to_string(model_lit) + " of them by the model lighting texture, " + std::to_string(layers) +
         " second layers (their corners so far " + std::to_string(g_layer_corners) + ", " +
         std::to_string(g_layer_corners_dim) + " with red under 0xFF), " + std::to_string(fogged) + " fogged, " +
         std::to_string(device_tests) + " with the device's alpha test (" + std::to_string(device_unlike) +
         " unlike the state word's, " + std::to_string(device_undrawable) + " with a test ngl_vk can't draw), " +
         std::to_string(built) + " meshes made now, " + std::to_string(textured) + " with a color map, " +
         std::to_string(lightmapped) + " lightmapped, " + std::to_string(sunlit) + " in the sun, " +
         std::to_string(blended) + " blended, " + std::to_string(failed) + " not made, " +
         std::to_string(kept.dropped) + " dropped, " + std::to_string(kept.no_matrices) +
         " without matrices, " + std::to_string(kept.writes_nothing) + " that write nothing, " + std::to_string(cut_outs.size()) +
         " cut-outs that the sea stays out of; " +
         std::to_string(lamp_lit) + " lit by " + std::to_string(lamps.lamp_count()) +
         " lamps (" + std::to_string(lamp_not_drawn) + " whose lamp can't be drawn, " +
         std::to_string(lamp_without_share) + " without their share; shadow maps: " +
         std::to_string(lamps.maps_in_use().size()) + " of the game's " + std::to_string(kept.lamp_shadow_maps.count()) +
         " drawn with " + std::to_string(lamps.caster_count()) + " of its " + std::to_string(kept.lamp_casters.size()) +
         " casters (" + std::to_string(lamp_other_offset) + " with another offset), " +
         std::to_string(lamps.lamps_without_their_map()) + " not found); " +
         std::to_string(kept.light_passes.omni) + " added light passes and " + std::to_string(kept.light_passes.spot) +
         " of spot lights (left out: " + std::to_string(kept.light_passes.spot_left_out) + " of spot lights, " +
         std::to_string(kept.light_passes.unreadable) + " without a reach); " + std::to_string(kept.direct) +
         " models placed by their own function's registers, " +
         std::to_string(kept.stale) + " left out for an unknown placement" + callers + ") drawn";
}

// [waw-decomp-waw] 2026-11-11 round 5. The colors as the game's picture is shown: through the display's gamma ramp,
// which the game's own picture (the presenter's CaptureGuestOutput) is taken after and ngl_vk's picture is before.
// Read in the generated code (gen.py): 0x823F8E10 (called at 0x824255C8 when r_gamma, the dvar kept at 0x84E4AFE0,
// changed) builds the ramp (0x823F8D28: 256 entries from r_gamma) and hands it to 0x824227D8, which copies it to red,
// green and blue and calls Direct3D's SetGammaRamp 0x823588F0 with the device at *(0x84A84E00 + 8). SetGammaRamp makes
// the ramp's hardware form (0x82363A90), compares it with the 1536 bytes at device + 0x3A9C (at
// 0x82358918) and copies it there when they differ (0x82358998): three runs (red, green, blue) of 256 big-endian
// 16-bit values, of which the display takes the top 10 bits. Call of Duty 4 keeps it at device + 0x3A8C, Call of Duty 2
// at + 0x36DC (its ShownColors, step 4z36, which this is). The table: each channel's 8-bit value for each 8-bit value;
// false, and a plain ramp, when the device isn't there yet or what lies there isn't three runs that never fall.
constexpr uint32_t kGammaDevicePointer = 0x84A84E08u;
constexpr uint32_t kDeviceGammaRamp = 0x3A9Cu;

bool ShownColors(const uint8_t* base, uint8_t table[3][256]) {
  for (int channel = 0; channel < 3; ++channel)
    for (int i = 0; i < 256; ++i) table[channel][i] = static_cast<uint8_t>(i);
  const uint32_t device = Load32(base, kGammaDevicePointer);
  if (device < 0xA0000000u || device >= 0xFFF00000u) return false;
  const uint8_t* p = At(base, device + kDeviceGammaRamp);  // [waw-decomp/waw2] round 8: At
  uint8_t read[3][256];
  for (int channel = 0; channel < 3; ++channel) {
    uint32_t before = 0;
    for (int i = 0; i < 256; ++i) {
      const uint32_t value = uint32_t{p[512 * channel + 2 * i]} << 8 | p[512 * channel + 2 * i + 1];
      if (value < before) return false;
      before = value;
      read[channel][i] = static_cast<uint8_t>(std::lround((value >> 6) * 255.0 / 1023.0));
    }
    if (before < 0x8000u) return false;
  }
  std::memcpy(table, read, sizeof read);
  return true;
}

// Which table the window's pictures go through, logged when that changes (at most 4 times over the run).
void LogShownColors(uint64_t frame, bool from_device, const uint8_t shown[3][256]) {
  static int last = -1, logged = 0;
  if (last == (from_device ? 1 : 0) || logged >= 4) return;
  last = from_device ? 1 : 0;
  ++logged;
  auto at = [&shown](int channel, int value) { return static_cast<int>(shown[channel][value]); };
  REXLOG_INFO("waw: native Vulkan: frame {}: the pictures go through {}: red 8 / 40 / 104 / 152 / 216 / 248 -> {} / "
              "{} / {} / {} / {} / {}, green 104 -> {}, blue 104 -> {}", frame,
              from_device ? "the device's gamma ramp (device + 0x3A9C)" : "a plain ramp (no device or no ramp yet)",
              at(0, 8), at(0, 40), at(0, 104), at(0, 152), at(0, 216), at(0, 248), at(1, 104), at(2, 104));
}

// [waw-decomp-waw] 2026-11-11 round 5: what the frames drawn for the window cost (waw_native_vulkan), record only:
// over every 600 of them, how often everything made was forgotten (ForgetAll: ngl_vk out of room, or half of its
// corners used) and how long the 3D's setup (SetMeshes), the drawing and the hand-over to the window took on average.
struct WindowCost {
  uint64_t frames = 0, forgets = 0, meshes = 0;
  double setup_ms = 0.0, draw_ms = 0.0, show_ms = 0.0;
};
WindowCost g_window_cost;

// [waw-decomp/waw2] 2026-11-23 round 7: the film as the game draws it over the 3D (its post effect postfx_color, PC
// ps_3_0_2acda88e), from the view LogFilm reads (0x82402978 leaves colorBias, colorTintBase and colorTintDelta there),
// taken at each drawn frame's swap and handed to ngl_vk_set_film_tweak, whose formula is the shader's, the way Call of
// Duty 3's native side hands ngl_vk the game's own post effects each frame (its Tint and Brightness). On when the
// view's on byte is set and every number is finite, with colorBias.w (the share of the pixel's own color, 1 / the
// desaturation - 1) not below 0.
Film g_film;  // the drawn frame's (SideFrameEnd), under g_side_mutex

Film FilmOf(const uint8_t* base) {
  Film film;
  const uint32_t data = Load32(base, kFrontEndDataPointer);
  if (!Readable(data) || !Readable(data + kFrontEndViews + 4u)) return film;
  const uint32_t views = Load32(base, data + kFrontEndViews), index = Load32(base, data + kFrontEndViewIndex);
  if (index > 16 || !Readable(views)) return film;
  return Film::OfView(base, views + kViewBytes * index);  // [split-detail] 2026-12-23
}

// [waw-decomp] 2026-12-08 stale W-1: the front end's current view's film, for KeepDrawnFilm's one-time learning
bool FilmFromFrontEnd(const uint8_t* base, float bias[4], float tint_base[3], float tint_delta[3]) {
  const Film film = FilmOf(base);
  if (!film.on) return false;
  std::copy(film.color_bias, film.color_bias + 4, bias);
  std::copy(film.tint_base, film.tint_base + 3, tint_base);
  std::copy(film.tint_delta, film.tint_delta + 3, tint_delta);
  return true;
}

// The first few times the film comes on or goes off, for the record
void LogFilmChange(uint64_t frame, const Film& film) {
  static bool was_on = false;
  static int logged = 0;
  if (film.on == was_on || logged >= 6) return;
  was_on = film.on;
  ++logged;
  REXLOG_INFO("waw: native side: frame {}: the film {}: colorBias {:.4f} {:.4f} {:.4f} {:.4f}, colorTintBase {:.4f} "
              "{:.4f} {:.4f}, colorTintDelta {:.4f} {:.4f} {:.4f}", frame, film.on ? "drawn" : "off",
              film.color_bias[0], film.color_bias[1], film.color_bias[2], film.color_bias[3], film.tint_base[0],
              film.tint_base[1], film.tint_base[2], film.tint_delta[0], film.tint_delta[1], film.tint_delta[2]);
}

// [waw-decomp/waw2] 2026-11-24 round 9: the size ngl_vk draws the window's picture at: waw_native_size, else the
// window's size in pixels; fitted to 16:9 (the game's projection and 2D are 16:9: other windows get black bars) and
// kept within 640x360 .. 7680x4320 (Call of Duty 3's ChooseTargetSize in recomp/src/game/ngl_side.cpp, the model).
// Without the window's picture (check pictures only) the size stays 1280x720, the game's own frame's, for the compare.
bool ParseSize(const std::string& text, uint32_t& width, uint32_t& height) {
  if (text == "720p") { width = 1280; height = 720; return true; }
  if (text == "1080p") { width = 1920; height = 1080; return true; }
  if (text == "1440p") { width = 2560; height = 1440; return true; }
  if (text == "2160p" || text == "4k") { width = 3840; height = 2160; return true; }
  unsigned w = 0, h = 0;
  char tail = 0;
  if (std::sscanf(text.c_str(), "%ux%u%c", &w, &h, &tail) != 2 || !w || !h) return false;
  width = w;
  height = h;
  return true;
}

void FitTargetSize(uint32_t& width, uint32_t& height) {
  if (uint64_t{width} * 9 > uint64_t{height} * 16)  // wider than 16:9: as wide as the height allows
    width = height * 16 / 9;
  else
    height = width * 9 / 16;
  if (width > 7680 || height > 4320) {
    width = 7680;
    height = 4320;
  }
  if (width < 640 || height < 360) {
    width = 640;
    height = 360;
  }
}

// The size wanted now; from says where it came from (for the log)
void WantedTargetSize(uint32_t& width, uint32_t& height, const char*& from) {
  const std::string asked = REXCVAR_GET(waw_native_size);
  width = height = 0;
  if (!asked.empty() && asked != "0") {
    if (ParseSize(asked, width, height)) {
      from = "waw_native_size";
    } else {
      static bool warned = false;
      if (!warned) {
        warned = true;
        REXLOG_WARN("waw: native side: waw_native_size \"{}\" isn't a size (WxH, 720p, 1080p, 1440p or 2160p); the "
                    "window's size is used", asked);
      }
      width = height = 0;
    }
  }
  if (!width || !height) {
    if (WindowPixels(width, height)) {
      from = "the window";
    } else {
      width = kPictureWidth;
      height = kPictureHeight;
      from = "no window size yet";
    }
  }
  FitTargetSize(width, height);
}

uint32_t g_target_width = kPictureWidth, g_target_height = kPictureHeight;  // ngl_vk's target now

void LogTargetSize(const char* when, const char* from) {
  uint32_t window_width = 0, window_height = 0;
  WindowPixels(window_width, window_height);
  REXLOG_INFO("waw: native side: the target is {}x{} {} (window {}x{}, from {})", g_target_width, g_target_height,
              when, window_width, window_height, from);
}

// Between frames, on the drawing thread: when the wanted size has changed and stayed the same for 10 frames (a window
// being dragged larger isn't remade on every frame), ngl_vk's target is made that size (ngl_vk_set_target_size) and
// the window's picture follows it. A size ngl_vk refused isn't asked again until another is wanted. Without
// ngl_vk_set_target_size (an older ngl_vk) the size from the start stays, said once.
void FollowWindowSize(uint64_t frame) {
  uint32_t width = 0, height = 0;
  const char* from = "";
  WantedTargetSize(width, height, from);
  static uint32_t pending_width = 0, pending_height = 0, refused_width = 0, refused_height = 0;
  static uint64_t pending_since = 0;
  if (width == g_target_width && height == g_target_height) {
    pending_width = pending_height = 0;
    return;
  }
  if (width == refused_width && height == refused_height) return;
  if (width != pending_width || height != pending_height) {
    pending_width = width;
    pending_height = height;
    pending_since = frame;
    return;
  }
  if (frame - pending_since < 10) return;
#if defined(NGL_VK_SET_TARGET_SIZE)
  if (ngl_vk_set_target_size(width, height) == 0) {
    g_target_width = width;
    g_target_height = height;
    SetPictureSize(width, height);
    pending_width = pending_height = 0;
    LogTargetSize("now", from);
  } else {
    refused_width = width;
    refused_height = height;
    REXLOG_WARN("waw: native side: ngl_vk couldn't make the target {}x{} (see its reason on stderr); it stays {}x{}",
                width, height, g_target_width, g_target_height);
  }
#else
  refused_width = width;
  refused_height = height;
  REXLOG_INFO("waw: native side: {} asks for {}x{}, but this build's ngl_vk can't change its target's size while it "
              "runs; it stays {}x{} until the game starts again", from, width, height, g_target_width,
              g_target_height);
#endif
}

// The kept frame drawn into a picture and handed to the helper to save. [waw-decomp-waw] 2026-11-11 round 5: with
// waw_native_vulkan, every frame, handed to the window as the game's picture; saved only on the saved frames.
// [acct2-bro] 2026-11-28 pools1128: the 2D's way through DrawFrame, counted (its line every 600 frames)
struct TwoDKept {
  uint64_t frames = 0, cut = 0, dropped = 0, skipped = 0;  // over 600 frames: cut, drawn without 2D, not drawn
  uint64_t without = 0;                        // frames in a row drawn without their 2D
  uint64_t failed_in_a_row = 0;                // frames in a row not drawn at all
  int back_lines = 0;
};
TwoDKept g_2d_kept;

void DrawFrame(const uint8_t* base, uint64_t frame, const Frame& kept) {
  if (g_state < 0) return;
  const bool window = NativeVulkanOn();  // round 5: this picture is the game's (waw_native_window.h)
  const bool saved = SavedFrame(frame);
  if (g_state == 0) {
    // round 5: with waw_native_vulkan, on the window's own Vulkan device when ngl_vk can use it
    // round 9: the window's picture at the window's size (or waw_native_size); the check pictures alone at 1280x720
    const char* from = "the check pictures (the game's own frame's size)";
    g_target_width = kPictureWidth;
    g_target_height = kPictureHeight;
    if (window) WantedTargetSize(g_target_width, g_target_height, from);
    if ((window ? StartNglVkForWindow(g_target_width, g_target_height)
                : ngl_vk_init(g_target_width, g_target_height)) != 0) {
      REXLOG_WARN("waw: native side: ngl_vk couldn't start (see its reason on stderr); nothing more is drawn");
      g_state = -1;
      return;
    }
    g_state = 1;
    REXLOG_INFO("waw: native side: ngl_vk started on {}, a {}x{} picture", ngl_vk_device_name(), g_target_width,
                g_target_height);
    LogTargetSize("at the start", from);
    // [waw-decomp-waw] 2026-11-11 round 6: with the window's picture, new textures go to the GPU with the frame's own
    // commands (ngl_vk_set_batched_textures), not one at a time with a wait each (about 10 ms a texture on a shared
    // device, ngl_vk.h; Call of Duty 3's cod3_native_batched_textures does the same): after a forget (ForgetAll) every
    // texture of the view is made again in one frame
    if (window) {
      const bool batched = ngl_vk_set_batched_textures(1) == 0;
      REXLOG_INFO("waw: native Vulkan: new textures go to the GPU {}", batched ? "with the frame (batched)" :
                  "one at a time (no room for the batch's staging buffer)");
    }
  }
  if (window) FollowWindowSize(frame);  // round 9: between frames, before anything of this one is drawn
  const auto setup_start = std::chrono::steady_clock::now();
  // between frames, on the drawing thread: forgotten when ngl_vk ran out of room, or before a frame could
  uint32_t corners_used = 0, corner_room = 0;
  ngl_vk_room(nullptr, nullptr, &corners_used, &corner_room);
  // [acct2-bro] 2026-11-28 iw3fix1128 (A1): and when ngl_vk's textures pass three quarters of its room (Call of Duty
  // 4's cod4r14 guard): a texture made again under the same address leaks its old ngl_vk texture (no per-texture
  // free), and only g_textures' own count (1,500) was watched, so ngl_vk's 2,048 filled first, a frame was drawn grey
  // and everything was forgotten then. (A3): and when a new world was seen (NoteWorld).
  uint32_t textures_used = 0, texture_room = 0;
  ngl_vk_room(&textures_used, &texture_room, nullptr, nullptr);
  g_iwfix.textures_most = std::max(g_iwfix.textures_most, textures_used);
  const bool textures_full = texture_room > 0 && textures_used > texture_room / 4 * 3;
  if (g_forget || textures_full || g_world.changed || corners_used > corner_room / 2) {
    if (g_world.changed) {
      ++g_iwfix.forget_world;
      REXLOG_INFO("waw: native side: frame {}: a new world, \"{}\" at {:08X} (was {}): everything made is forgotten "
                  "({} of {} textures in ngl_vk, {} kept here, {} lightmaps, {} of {} mesh corners)", frame,
                  g_world.name, g_world.address, g_world.was, textures_used, texture_room, g_textures.size(),
                  g_lightmaps.size(), corners_used, corner_room);
    } else {
      ++(textures_full ? g_iwfix.forget_textures : g_iwfix.forget_other);
    }
    g_world.changed = false;
    ForgetAll();
    ++g_window_cost.forgets;
  }
  const std::string summary = SetMeshes(base, kept);
  if (!kept.meshes.empty()) {  // behind everything: the fog's color, where the sky will be
    float clear[3];
    for (int k = 0; k < 3; ++k) clear[k] = std::clamp(kept.meshes.front().fog_color[k], 0.0f, 1.0f);
    ngl_vk_set_clear_color(clear);
  }
  const double setup_ms = MillisecondsSince(setup_start);
  const auto draw_start = std::chrono::steady_clock::now();
  // round 5: a picture that goes to the window on the GPU is read back only when it is also saved
  const bool on_gpu = window && PictureOnGpu();
  if (on_gpu) ngl_vk_set_readback(saved ? 1 : 0);
  // round 5: the 2D over the 3D, with the window's picture only (Keep2D, Quads2D); the world blurred behind a menu
  std::vector<ngl_vk_vertex> quads;
  float screen_width = static_cast<float>(kPictureWidth), screen_height = static_cast<float>(kPictureHeight);
  if (window) {
    const auto quads_start = std::chrono::steady_clock::now();  // [waw-decomp-waw] 2026-11-11 round 6 (WindowCost)
    Quads2D(base, frame, saved, kept, quads);
    g_parts.quads_ms += MillisecondsSince(quads_start);
    if (kept.screen_width >= 320.0f && kept.screen_height >= 200.0f) {
      screen_width = kept.screen_width;
      screen_height = kept.screen_height;
    }
    if (kept.movie_width > 0.0f) {  // [waw-decomp] 2026-12-14 movies
      screen_width = kept.movie_width;
      screen_height = kept.movie_height;
    }
    if (kept.blur > 0.0f && !kept.meshes.empty()) ngl_vk_set_depth_of_field(2.0f, 2.0f, 0.0f, kept.blur);
  }
  // [split-detail] 2026-12-23: split screen's bars are black
  if (window && !kept.meshes.empty())
    PaintBars(PlacesOfViews(kept.meshes), screen_width, screen_height, quads);
  // [waw-decomp/waw2] 2026-11-23 round 7: the film over the whole 3D (keep_depth 0: the gun too, as the game's)
  // [waw-decomp] 2026-12-08 stale W-1 (waw_native_film_at_draw): the film as the game's film pass drew it this frame:
  // one draw, over the whole picture; one per split-screen view, each in its own rectangle (ngl_vk_set_post_view)
  bool film_drawn = false;
  if (!kept.films.empty() && !kept.meshes.empty() && REXCVAR_GET(waw_native_film) &&
      REXCVAR_GET(waw_native_film_at_draw)) {
    auto usable = [](const DrawnFilm& d) { return std::isfinite(d.color_bias[3]) && d.color_bias[3] >= 0.0f; };
    if (kept.films.size() == 1) {
      if (usable(kept.films[0]))
        ngl_vk_set_film_tweak(kept.films[0].color_bias, kept.films[0].tint_base, kept.films[0].tint_delta, 0.0f);
      film_drawn = true;
      ++g_film_at_draw.whole;
    }
#if defined(NGL_VK_POST_VIEWS)
    else if (screen_width > 0.0f && screen_height > 0.0f) {
      int view = 0;
      // thread2's review: the film quad's 2D screen must match the 3D viewports' extent, or the fractions shift. Each
      // film rect against the nearest world viewport's (both as fractions); a miss over 1% is counted and logged.
      const split_screen::ViewPlaces places = PlacesOfViews(kept.meshes);  // [split-detail]
      const std::vector<split_screen::ViewRect> viewports = places.Views();
      for (const DrawnFilm& d : kept.films) {
        if (view >= NGL_VK_POST_VIEWS) break;
        const float rect[4] = {d.rect[0] / screen_width, d.rect[1] / screen_height, d.rect[2] / screen_width,
                               d.rect[3] / screen_height};
        float miss = 1.0f;
        for (const auto& v : viewports) {
          const std::array<float, 4> vr = places.Fractions(v);
          float most = 0.0f;
          for (int k = 0; k < 4; ++k) most = std::max(most, std::fabs(rect[k] - vr[k]));
          miss = std::min(miss, most);
        }
        if (miss > 0.01f) ++g_film_at_draw.misfit;
        if (g_film_at_draw.logged < 12) {
          ++g_film_at_draw.logged;
          REXLOG_INFO("waw: native side: frame {}: film view {}: 2D screen {:.0f}x{:.0f}, rect {:.3f} {:.3f} {:.3f} "
                      "{:.3f}; 3D {}, {} viewports, nearest differs by {:.4f}{}", frame, view,
                      screen_width, screen_height, rect[0], rect[1], rect[2], rect[3], places.Text(),
                      viewports.size(), miss, miss > 0.01f ? " (MISFIT)" : "");
        }
        ngl_vk_set_post_view(view++, rect);
        if (usable(d)) ngl_vk_set_film_tweak(d.color_bias, d.tint_base, d.tint_delta, 0.0f);
      }
      ngl_vk_set_post_view(-1, nullptr);
      film_drawn = true;
      g_film_at_draw.views += static_cast<uint64_t>(view);
    }
#endif
  }
  // [split-detail] 2026-12-23: in split screen each view's own film, only over that view
  if (!film_drawn && !kept.meshes.empty() && REXCVAR_GET(waw_native_film))
    film_drawn = ViewFilms::OfThisThread().Draw(PlacesOfViews(kept.meshes));
  if (!film_drawn && g_film.on && !kept.meshes.empty() && REXCVAR_GET(waw_native_film))
    ngl_vk_set_film_tweak(g_film.color_bias, g_film.tint_base, g_film.tint_delta, 0.0f);
  const ngl_vk_vertex none{};
  // [acct2-bro] 2026-11-28 iw3fix1128 (A2): Call of Duty 4's pattern (its round 8b): the 2D at most what one call
  // takes (Keep2D keeps no more: this only guards), and when the call fails with 2D the frame is drawn again without
  // it (ngl_vk_draw_quads refuses a count past MAX_VERTICES before it touches anything: the frame's meshes, film and
  // blur are still waiting for it), so only a failure with no 2D at all stops the native picture.
  // waw_debug_native_2d_cap takes the refusal path on purpose.
  if (kept.left_over_cap) ++g_iwfix.frames_2d_capped;
  // [acct2-bro] 2026-11-28 pools1128 (debug): waw_debug_native_2d_overflow pads the 2D past ngl_vk's 8192 quads with
  // corners that draw nothing (zero area, no color), in native frames [from, from + frames); 1 lets the cut below
  // take them off again, 2 hands them to ngl_vk, which refuses the call as it does for any 2D past MAX_VERTICES
  const int32_t overflow = REXCVAR_GET(waw_debug_native_2d_overflow);
  const uint64_t overflow_from = static_cast<uint64_t>(std::max(0, REXCVAR_GET(waw_debug_native_2d_overflow_from)));
  const int32_t overflow_frames = REXCVAR_GET(waw_debug_native_2d_overflow_frames);
  const bool padded = overflow > 0 && frame >= overflow_from &&
                      (overflow_frames <= 0 || frame < overflow_from + static_cast<uint64_t>(overflow_frames));
  if (padded) quads.resize(kMax2DCorners + 600, ngl_vk_vertex{});
  if (quads.size() > kMax2DCorners && !(padded && overflow == 2)) {
    quads.resize(kMax2DCorners);  // whole triangles: 3 x 16,384
    ++g_2d_kept.cut;  // [acct2-bro] 2026-11-28 pools1128
  }
  const int32_t forced_cap = REXCVAR_GET(waw_debug_native_2d_cap);
  int drawn = forced_cap > 0 && quads.size() > static_cast<size_t>(forced_cap)
                  ? -1
                  : ngl_vk_draw_quads(quads.empty() ? &none : quads.data(), static_cast<uint32_t>(quads.size()),
                                      screen_width, screen_height, nullptr, 0, 0, 0);
  const size_t kept_2d_corners = quads.size();  // [acct2-bro] 2026-11-28 pools1128: before a failure clears them
  if (drawn != 0 && !quads.empty()) {
    ++g_iwfix.frames_2d_dropped;
    ++g_2d_kept.dropped;  // [acct2-bro] 2026-11-28 pools1128
    if (g_2d_failures++ < 8)
      REXLOG_WARN("waw: native side: frame {}: the 2D failed to draw ({} corners, {} draws, screen {:.0f}x{:.0f}{}); "
                  "drawn without it", frame, quads.size(), kept.draws_2d.size(), screen_width, screen_height,
                  forced_cap > 0 ? ", forced by waw_debug_native_2d_cap" : "");
    quads.clear();
    drawn = ngl_vk_draw_quads(&none, 0, static_cast<float>(kPictureWidth), static_cast<float>(kPictureHeight),
                              nullptr, 0, 0, 0);
  }
  // [acct2-bro] 2026-11-28 pools1128 (on iw3fix1128 b2): with waw_native_vulkan this picture is the game's and
  // nothing else draws one, so a frame that fails even without its 2D is skipped and the next one tried (the window
  // keeps the last picture): it never stops the game's picture. Without it (the native side as a check only) a
  // failure stops the check, as before, with its reason. A 2D drawn again after frames without it says so.
  if (drawn != 0) {
    ++g_2d_kept.skipped;
    if (!window) {
      REXLOG_WARN("waw: native side: drawing frame {} failed even without its 2D (ngl_vk_draw_quads {}): the native "
                  "check stops here (the game's own picture is the emulated one and goes on)", frame, drawn);
      g_state = -1;
      return;
    }
    if (++g_2d_kept.failed_in_a_row == 1 || g_2d_kept.failed_in_a_row % 600 == 0)
      REXLOG_WARN("waw: native side: frame {} not drawn even without its 2D (ngl_vk_draw_quads {}; {} in a row): "
                  "skipped, the next frame is tried; the native picture never stops", frame, drawn,
                  g_2d_kept.failed_in_a_row);
    return;
  }
  g_2d_kept.failed_in_a_row = 0;
  if (!quads.empty() && g_2d_kept.without > 0) {
    if (g_2d_kept.back_lines++ < 8)
      REXLOG_INFO("waw: native side: frame {}: the 2D is drawn again ({} corners) after {} frames drawn without it",
                  frame, quads.size(), g_2d_kept.without);
    g_2d_kept.without = 0;
  } else if (quads.empty() && kept_2d_corners > 0) {
    ++g_2d_kept.without;  // this frame had 2D and was drawn without it
  }
  if (++g_2d_kept.frames >= 600) {
    if (g_2d_kept.cut || g_2d_kept.dropped || g_2d_kept.skipped)
      REXLOG_INFO("waw: native side: frame {}: 2D over the last 600 frames: cut to 8192 quads in {}, drawn without "
                  "it in {}, frames skipped {}", frame, g_2d_kept.cut, g_2d_kept.dropped, g_2d_kept.skipped);
    g_2d_kept.frames = g_2d_kept.cut = g_2d_kept.dropped = g_2d_kept.skipped = 0;
  }
  const double draw_ms = MillisecondsSince(draw_start);
  const auto show_start = std::chrono::steady_clock::now();
  // round 5: with waw_native_vulkan this picture is the game's: to the window through the game's gamma table, on the
  // GPU (no read back) or through the CPU (waw_native_window.h)
  uint8_t shown[3][256];
  const bool from_device = ShownColors(base, shown);
  if (window) {
    LogShownColors(frame, from_device, shown);
    if (on_gpu) ShowOnGpu(shown);
  }
  uint32_t out_width = 0, out_height = 0;
  const uint8_t* pixels = nullptr;
  if (!on_gpu || saved) {
    pixels = static_cast<const uint8_t*>(ngl_vk_target_pixels(&out_width, &out_height));
    if (!pixels || !out_width || !out_height) {
      static int warned = 0;  // round 5: every frame when the window's, so only the first few then
      if (saved || warned++ < 3) REXLOG_WARN("waw: native side: frame {}: ngl_vk gave no picture back", frame);
      return;
    }
    if (window && !on_gpu) ShowPixels(pixels, out_width, out_height, shown);
  }
  if (window) {  // round 5: the cost, every 600 frames
    WindowCost& c = g_window_cost;
    c.setup_ms += setup_ms;
    c.draw_ms += draw_ms;
    c.show_ms += MillisecondsSince(show_start);
    c.meshes += kept.meshes.size();
    if (++c.frames == 600) {
      // [waw-decomp-waw] 2026-11-11 round 6: the parts (FrameParts), the time ngl_vk waited for the GPU's last frame,
      // and what went to the GPU through ngl_vk's staging buffers (full halves: a copy and a wait at once)
      uint32_t gpu_waits = 0;
      uint64_t texture_flushes = 0, staging_flushes = 0;
      const double gpu_wait_ms = static_cast<double>(ngl_vk_take_gpu_wait(&gpu_waits)) / 1e6;
      const uint64_t batched_textures = ngl_vk_take_texture_uploads(&texture_flushes);
      const double staged_mb = static_cast<double>(ngl_vk_take_staging(&staging_flushes)) / (1024.0 * 1024.0);
      REXLOG_INFO("waw: native Vulkan: frame {}: over the last 600 frames everything made was forgotten {} times (no "
                  "room); on average {:.0f} 3D draws kept, the 3D's setup {:.2f} ms, the drawing {:.2f} ms, the "
                  "hand-over to the window {:.2f} ms; {} textures decoded, {} found made under other sampler words",
                  frame, c.forgets, double(c.meshes) / 600.0, c.setup_ms / 600.0, c.draw_ms / 600.0,
                  c.show_ms / 600.0, g_texture_count.decoded, g_texture_count.reused);
      REXLOG_INFO("waw: native Vulkan: frame {}: a frame's parts in ms: KeepMesh in the game's draws {:.2f}; of the "
                  "setup, the skinned corners {:.2f} and ngl_vk_set_meshes {:.2f}; the 2D {:.2f}; ngl_vk waited for "
                  "the GPU {:.2f} ({} waits in 600 frames); {} textures batched ({} full halves), {:.2f} MB a frame "
                  "staged ({} full halves)", frame, g_parts.keep_ms / 600.0, g_parts.skinned_ms / 600.0,
                  g_parts.set_meshes_ms / 600.0, g_parts.quads_ms / 600.0, gpu_wait_ms / 600.0, gpu_waits,
                  batched_textures, texture_flushes, staged_mb / 600.0, staging_flushes);
      // [acct2-bro] 2026-11-28 iw3fix1128: what this round's fixes did over the same 600 frames (IwFixCount)
      uint32_t textures_now = 0, texture_room = 0;
      ngl_vk_room(&textures_now, &texture_room, nullptr, nullptr);
      const IwFixDraws& b = g_iwfix_draws;
      REXLOG_INFO("waw: native Vulkan: frame {}: iw3fix: ngl_vk textures {} of {} now, {} at most; {} made again "
                  "under their address; forgotten for a new world {}, textures past 3/4 {}, else {}; 2D past the cap "
                  "in {} frames, dropped in {}; blended draws by alpha {}, added {}, one+one {}, multiplied {}, "
                  "premultiplied {}, subtracted {}; less-than alpha tests {}; worlds seen {} (\"{}\")", frame,
                  textures_now, texture_room, g_iwfix.textures_most, g_iwfix.remade, g_iwfix.forget_world,
                  g_iwfix.forget_textures, g_iwfix.forget_other, g_iwfix.frames_2d_capped, g_iwfix.frames_2d_dropped,
                  b.alpha, b.add, b.one_one, b.multiply, b.premultiplied, b.subtract, b.turned, g_world.changes,
                  g_world.name);
      // [acct2-bro] 2026-11-28 iw3fix1128 b2 (D1): the draws by their depth state (GameDepthState)
      const DecalCensus& e = g_decals;
      REXLOG_INFO("waw: native Vulkan: frame {}: iw3fix depth: polygon offset 0/1/2/3 in {} {} {} {} draws; moved "
                  "{} (at most {:.2e}): to decals {}, to alpha decals {}, kept opaque {}, kept on another blend {}; "
                  "not moved (no depth scale or dvars) {}; opaque without depth write and no offset {}; no depth test "
                  "{} ({} given z 0), ALWAYS {} ({} given z 0), LESS {}, EQUAL {}, NEVER {}; stencil {}", frame,
                  e.by_offset[0], e.by_offset[1], e.by_offset[2], e.by_offset[3], e.moved, e.most_move, e.to_decal,
                  e.to_decal_alpha, e.kept_opaque, e.kept_blend, e.unplaced, e.opaque_no_write, e.no_test,
                  e.no_test_honored, e.always, e.always_honored, e.less, e.equal, e.never, e.stencil);
      g_decals = DecalCensus{};
      REXLOG_INFO("waw: native Vulkan: frame {}: iw3fix split: {} frames with more than one view or a part, {} draws "
                  "placed in a part; viewports now {}", frame, g_split.frames_split, g_split.placed,
                  g_split.last.empty() ? "none" : g_split.last);
      g_split.frames_split = g_split.placed = 0;
      g_iwfix = IwFixCount{};
      g_iwfix_draws = IwFixDraws{};
      c = WindowCost{};
      g_texture_count = TextureCount{};
      g_parts = FrameParts{};
    }
  }
  if (!saved) return;  // round 5: drawn for the window alone
  Job job;
  job.frame = frame;
  job.width = out_width;
  job.height = out_height;
  job.rgba.assign(pixels, pixels + size_t(out_width) * out_height * 4);
  DisplayRamp(shown).PutOver(job.rgba.data(), size_t(out_width) * out_height);  // as the display shows it
  job.summary = summary;
  HandOver(std::move(job));
}
#endif  // WAW_NGL_VK

// What the kept frame held: its draws by kind.
void LogFrame(uint64_t frame, const Frame& kept) {
  std::string indexed, tess;
  uint32_t indexed_draws = 0, tess_draws = 0;
  for (const auto& [kind, count] : kept.kinds) {
    char entry[64];
    std::snprintf(entry, sizeof entry, " s%u/t%u:%u(%llu)", std::get<1>(kind), std::get<2>(kind), count.first,
                  static_cast<unsigned long long>(count.second));
    (std::get<0>(kind) ? tess : indexed) += entry;
    (std::get<0>(kind) ? tess_draws : indexed_draws) += count.first;
  }
  REXLOG_INFO("waw: native side: frame {}: {} indexed draws, as surface type/technique type:draws(triangles):{}",
              frame, indexed_draws, indexed.empty() ? " none" : indexed);
  REXLOG_INFO("waw: native side: frame {}: {} draws from the tess buffers (surface type 16: outside the draw "
              "lists):{}", frame, tess_draws, tess.empty() ? " none" : tess);
  // [waw-decomp-waw] 2026-11-11 11:00: the check of the world's lit draws (WorldCheck)
  const WorldCheckCounts& c = kept.world_check;
  std::string declarations;
  for (const auto& [type, count] : c.declaration_types)
    declarations += " " + std::to_string(type) + ":" + std::to_string(count);
  REXLOG_INFO("waw: native side: frame {}: world check: {} draws of surface type 0 and {} of type 2 ({} triangles, {} "
              "with 32-bit indices); {} with an index buffer not 4-byte aligned; the world's own index buffer {}, "
              "another {} (the first {:08X}); triangles with two corners alike, read as before 11:05 {}, now {}; "
              "stream 0 offset = the surface's first vertex x 44: {} yes, {} no, {} surface not found; declaration "
              "types{}; stream 1 set {}, stream 2 set {}", frame, c.draws, c.brush_draws, c.triangles, c.wide,
              c.unaligned, c.own_buffer, c.other_buffer, c.first_other_buffer, c.degenerate_before, c.degenerate_now,
              c.offset_same, c.offset_differs, c.surface_not_found,
              declarations.empty() ? std::string(" none") : declarations, c.stream1, c.stream2);
  // [waw-decomp-waw] 2026-11-11 round 3: the models' light (ModelLightAt) and the layered world draws (LogLayer)
  const ModelLightCounts& l = kept.model_light;
  REXLOG_INFO("waw: native side: frame {}: models' light: place from the command stream {}, from the device {} ({} "
              "found by the fallbacks); not read: no model lighting sampler {}, no texture in it {}, texture not as "
              "expected {}, place outside the texture {}, placed and left unlit (strict) {}; layered world draws "
              "(declaration types 3, 4, 7) {}, with a second layer found {}, tinted {}, first layer cut {}", frame,
              l.from_stream, l.from_device, l.found_by_search, l.no_sampler, l.no_texture, l.not_volume, l.outside,
              l.strict_unlit, l.layered, l.layers_found, l.tinted, l.cut);
}

// [waw-decomp-waw] 2026-11-11 round 3: the frame's film, record only (for a film step in ngl_vk later; WAW-NATIVE.md
// round 3 has the call it would take). 0x82402978 (read in the decompile; its only caller 0x82403400 hands it the view
// at *(frontEndData + 0xDB838) + index x 0x6DD0) leaves in the view the three constants the post effect's pixel shader
// takes (postfx_color, PC ps_3_0_2acda88e: c7 colorBias, c5 colorTintBase, c6 colorTintDelta):
//     rgb' = (rgb x colorBias.w + lum) x (colorTintBase + colorTintDelta x lum) + colorBias.rgb,
//     lum = dot(rgb, (0.299, 0.587, 0.114)).
// Read at the swap of a kept frame from the front end's data as it is then (the view the front end made last: this
// frame's or the next one's; the film changes slowly). Film off: colorBias 0 0 0 4095, base 1/4096 x 3, delta 0.
void LogFilm(const uint8_t* base, uint64_t frame) {
  const uint32_t data = Load32(base, kFrontEndDataPointer);
  if (!Readable(data) || !Readable(data + kFrontEndViews + 4u)) {
    REXLOG_INFO("waw: native side: frame {}: film: no front end data ({:08X})", frame, data);
    return;
  }
  const uint32_t views = Load32(base, data + kFrontEndViews), index = Load32(base, data + kFrontEndViewIndex);
  const uint32_t count = Load32(base, data + kFrontEndViewCount);
  const uint32_t view = views + kViewBytes * index;
  if (index > 16 || !Readable(views) || !Readable(view + kViewFilmTintDelta + 16u)) {
    REXLOG_INFO("waw: native side: frame {}: film: no view (views {:08X}, index {}, count {})", frame, views, index,
                count);
    return;
  }
  float bias[4], tint_base[4], tint_delta[4];
  for (uint32_t k = 0; k < 4; ++k) {
    bias[k] = LoadF32(base, view + kViewFilmColorBias + 4u * k);
    tint_base[k] = LoadF32(base, view + kViewFilmTintBase + 4u * k);
    tint_delta[k] = LoadF32(base, view + kViewFilmTintDelta + 4u * k);
  }
  REXLOG_INFO("waw: native side: frame {}: film (view {} of {} at {:08X}, enable byte {}): colorBias {:.4f} {:.4f} "
              "{:.4f} {:.4f}, colorTintBase {:.4f} {:.4f} {:.4f}, colorTintDelta {:.4f} {:.4f} {:.4f}", frame, index,
              count, view, static_cast<uint32_t>(Load8(base, view + kViewFilmEnable)), bias[0], bias[1], bias[2],
              bias[3],
              tint_base[0], tint_base[1], tint_base[2], tint_delta[0], tint_delta[1], tint_delta[2]);
}

// [waw-decomp-waw] 2026-11-11 round 4: record only, for drawing the sky and the 2D next. The sky: a draw whose
// technique's name holds "sky" (the mod tools' techniques/sky.tech: stateMap "color_only", sky.hlsl, the material's
// colorMap as its skyMapSampler, looked up by the way from the eye as Call of Duty 2's sky.hlsl does), the first 6 over
// the run. The 2D: every draw from the tess buffers in frame 4200, the first 80. Each with how it was drawn (indexed or
// from the tess buffers, surface type, technique type), its names, triangles, vertex stride, state bits and its color
// map's fetch constant (word 5 bits 9-10: 3 a cube; format; size).
void LogSkyAnd2D(const uint8_t* base, uint32_t state, uint32_t arguments, uint32_t surface_type, bool tess,
                 uint64_t frame) {
  static int logged_sky = 0, logged_2d = 0;
  const uint32_t technique = Load32(base, state + kStateTechnique);
  const std::string technique_name = NameOf(base, technique);
  const bool sky = technique_name.find("sky") != std::string::npos && logged_sky < 6;
  const bool two_d = tess && frame == 4200 && logged_2d < 80;
  if (!sky && !two_d) return;
  logged_sky += sky;
  logged_2d += two_d;
  const uint32_t prim = state + kStatePrim;
  const uint32_t device = Load32(base, prim + kPrimDevice);
  const uint32_t material = Load32(base, state + kStateMaterial), pass = Load32(base, state + kStatePass);
  std::array<uint32_t, 6> fetch{};
  const int slot = Readable(material) && Readable(pass) ? ColorMapSlot(base, material, pass) : -1;
  if (slot >= 0 && Readable(device)) DeviceTexture(base, device, uint32_t(slot), fetch);
  REXLOG_INFO("waw: native side: frame {}: {} {} draw: surface type {}, technique type {} \"{}\", material \"{}\", vs "
              "\"{}\" ps \"{}\"; {} triangles, stride {}, state bits {:08X}; color map in slot {}: fetch {:08X} "
              "{:08X} {:08X} {:08X} {:08X} {:08X} (dimension {}, format {}, {}x{})", frame, sky ? "a sky" : "a 2D",
              tess ? "tess" : "indexed", surface_type, Load32(base, state + kStateTechniqueType), technique_name,
              Readable(material) ? NameOf(base, material) : std::string("?"),
              Readable(pass) ? NameOf(base, Load32(base, pass + kPassVertexShaders +
                                                         4u * (Load32(base, prim + kPrimDeclType) & 15u)))
                             : std::string("?"),
              Readable(pass) ? NameOf(base, Load32(base, pass + kPassPixelShader)) : std::string("?"),
              Readable(arguments) ? Load32(base, arguments + 4u) : 0u, Load32(base, prim + kPrimStreams),
              Load32(base, state + kStateBits), slot, fetch[0], fetch[1], fetch[2], fetch[3], fetch[4], fetch[5],
              (fetch[5] >> 9) & 3u, fetch[1] & 0x3Fu, (fetch[2] & 0x1FFFu) + 1u, ((fetch[2] >> 13) & 0x1FFFu) + 1u);
}

// [waw-decomp-waw] 2026-11-11 round 4: the frame's sky (the first draw whose technique's name holds "sky"): its color
// map's fetch constant, kept when it is a cube (word 5 bits 9-10: 3) for the sky box (SkyBoxFor).
void KeepSky(const uint8_t* base, uint32_t state, Frame& f) {
  if (f.sky || NameOf(base, Load32(base, state + kStateTechnique)).find("sky") == std::string::npos) return;
  const uint32_t device = Load32(base, state + kStatePrim + kPrimDevice);
  const uint32_t material = Load32(base, state + kStateMaterial), pass = Load32(base, state + kStatePass);
  if (!Readable(device) || !Readable(material) || !Readable(pass)) return;
  const int slot = ColorMapSlot(base, material, pass);
  if (slot < 0 || !DeviceTexture(base, device, uint32_t(slot), f.sky_fetch)) return;
  f.sky = ((f.sky_fetch[5] >> 9) & 3u) == 3u;
}

#if defined(WAW_NGL_VK)
// [acct2-bro] 2026-11-28 iw3fix1128 (A3): the world as this swap sees it (WorldSeen, above): a world whose name or
// address isn't the last one's, or that comes back after a swap saw none, sets `changed` once; the loading screen's
// swaps (another thread) count too, so a level loaded again in place is seen go and come back
void NoteWorld(const uint8_t* base) {
  const uint32_t world = Load32(base, kWorldPointer);
  const std::string name = Readable(world) ? GuestText(base, Load32(base, world)) : std::string();
  if (name.empty()) {  // no world now (0, or its name not readable yet)
    if (g_world.known) g_world.absent = true;
    return;
  }
  if (g_world.known && !g_world.absent && world == g_world.address && name == g_world.name) return;
  char was[96];
  std::snprintf(was, sizeof was, "%s%s%s", g_world.known ? "\"" : "", g_world.known ? g_world.name.c_str() : "none",
                g_world.known ? (g_world.absent ? "\", then none" : "\"") : "");
  g_world.was = was;
  g_world.known = true;
  g_world.absent = false;
  g_world.changed = true;
  g_world.address = world;
  g_world.name = name;
  ++g_world.changes;
}
#endif

}  // namespace

// [waw-decomp-waw] 2026-11-11 round 5: or when the native picture is the game's (waw_native_vulkan)
bool SideOn() { return REXCVAR_GET(waw_debug_native_side) || NativeVulkanOn(); }

// The first few casters of a lamp's shadow map that are neither the world's nor a model's as this file knows them.
static void LogUnknownCaster(uint32_t surface_type, uint32_t stride, uint32_t caller) {
  static int logged = 0;
  if (logged++ < 4)
    REXLOG_INFO("waw: native side: a lamp's shadow caster left out: surface type {}, stride {}, from {:08X}",
                surface_type, stride, caller);
}

void SideIndexedDraw(const uint8_t* base, uint32_t source, uint32_t state, uint32_t arguments,
                     uint32_t surface_type, uint32_t caller, uint32_t caller_r11) {
  std::lock_guard<std::mutex> lock(g_side_mutex);
  if (std::this_thread::get_id() != g_swap_thread || !DrawnFrame(g_frames + 1) || !Readable(state)) return;
  const bool saved = SavedFrame(g_frames + 1);  // [waw-decomp-waw] 2026-11-11 round 5: the record on these only
  const uint32_t technique_type = Load32(base, state + kStateTechniqueType);
  if (saved) {
    const uint32_t triangles = Readable(arguments) ? Load32(base, arguments + 4u) : 0;
    auto& kind = g_frame.kinds[{0u, surface_type, technique_type}];
    ++kind.first;
    kind.second += triangles;
    LogSkyAnd2D(base, state, arguments, surface_type, false, g_frames + 1);  // [waw-decomp-waw] 2026-11-11 round 4
  }
  KeepSky(base, state, g_frame);
  const bool lit = technique_type >= kFirstLitType && technique_type <= kLastLitType;
#if defined(WAW_NGL_VK)
  if (technique_type == SeaWater::kLightsTechniqueType) g_frame.sea.CountLightsDraw();
#endif
  const uint32_t technique = Load32(base, state + kStateTechnique);
  const bool first_pass = Readable(technique) && Load32(base, state + kStatePass) == technique + kTechniquePasses;
  // (this frame's draws are kept at all only when it is drawn or saved: DrawnFrame above)
  const bool caster = technique_type == kShadowMapDepthType && REXCVAR_GET(waw_native_lamps) &&
                      LampShadowMaps::BeingDrawn(base, state);
  if ((!lit && !caster) || !first_pass) return;
#if defined(WAW_NGL_VK)
  const bool sea = lit && (surface_type == SeaWater::kTileSurfaceType ||
                           NameHolds(base, technique, SeaWater::kTechniqueName));
  if (sea) {
    g_frame.sea.Keep(base, state, arguments);
    return;
  }
#endif
  const uint32_t stride = Load32(base, state + kStatePrim + kPrimStreams);
  const bool world = (surface_type == kWorldSurfaceType || surface_type == kBrushModelSurfaceType) &&
                     stride == kWorldStride;
  const bool model = (surface_type == kStaticModelSurfaceType || surface_type == kRigidModelSurfaceType ||
                      surface_type == kSkinnedSurfaceType) && stride == kModelStride;
  if (caster && !world && !model) LogUnknownCaster(surface_type, stride, caller);
  if (!world && !model) return;
  // a static or a rigid model's placement is where its function wrote it for the GPU (kStaticModelDrawReturn);
  // from any other caller the device's copy of the registers may be an earlier draw's, so the draw is left out
  // and counted until that caller is read
  // (any of kPlacedModelDrawReturns since 2026-11-11 09:35, for either type: the five write it the same way; and
  // kSourceMatrixDrawReturn's in the source state's first matrix)
  const bool placed_model = surface_type == kStaticModelSurfaceType || surface_type == kRigidModelSurfaceType;
  const bool by_registers = placed_model && std::find(kPlacedModelDrawReturns.begin(),
                                                      kPlacedModelDrawReturns.end(),
                                                      caller) != kPlacedModelDrawReturns.end();
  const bool by_source = placed_model && caller == kSourceMatrixDrawReturn && Readable(source);
  const bool direct = by_registers || by_source;
  if (placed_model && !direct) {
    ++g_frame.stale;
    ++g_frame.stale_callers[caller];
    static int logged_callers = 0;
    if (logged_callers < 6) {
      ++logged_callers;
      REXLOG_INFO("waw: native side: a model draw of surface type {} from {:08X}, not one of the callers whose "
                  "placement is known: left out", surface_type, caller);
    }
    return;
  }
  g_frame.direct += direct;
  const auto keep_start = std::chrono::steady_clock::now();  // [waw-decomp-waw] 2026-11-11 round 6 (WindowCost)
  const uint32_t lamp_map =
      caster ? g_frame.lamp_shadow_maps.Current(base, source, state, kLargestLampMap) : LampShadowMaps::kNone;
  if (caster && lamp_map == LampShadowMaps::kNone) return;
  KeepMesh(base, source, state, arguments, surface_type, technique_type,
           by_registers ? caller_r11 : by_source ? source : 0, by_registers ? caller_r11 : 0, saved, lamp_map, g_frame);
  if (NativeVulkanOn()) g_parts.keep_ms += MillisecondsSince(keep_start);
}

void SideTessDraw(const uint8_t* base, uint32_t source, uint32_t state, uint32_t arguments, uint32_t surface_type) {
  (void)source;
  std::lock_guard<std::mutex> lock(g_side_mutex);
  if (std::this_thread::get_id() != g_swap_thread || !DrawnFrame(g_frames + 1) || !Readable(state)) return;
  if (SavedFrame(g_frames + 1)) {  // [waw-decomp-waw] 2026-11-11 round 5: the record on the saved frames only
    auto& kind = g_frame.kinds[{1u, surface_type, Load32(base, state + kStateTechniqueType)}];
    ++kind.first;
    kind.second += Readable(arguments) ? Load32(base, arguments + 4u) : 0;
    LogSkyAnd2D(base, state, arguments, surface_type, true, g_frames + 1);  // [waw-decomp-waw] 2026-11-11 round 4
  }
  KeepSky(base, state, g_frame);
#if defined(WAW_NGL_VK)
  if (Load32(base, state + kStateTechniqueType) == SeaWater::kLightsTechniqueType) g_frame.sea.CountLightsDraw();
  if (NativeVulkanOn()) Keep2D(base, state, arguments, g_frame);  // [waw-decomp-waw] 2026-11-11 round 5
#endif
}

void SideFrameEnd(const uint8_t* base) {
  if (!SideOn()) return;
  std::lock_guard<std::mutex> lock(g_side_mutex);
  const uint64_t frame = ++g_frames;
#if defined(WAW_NGL_VK)
  NoteWorld(base);  // [acct2-bro] 2026-11-28 iw3fix1128 (A3): at every swap, whichever thread
#endif
  const std::thread::id self = std::this_thread::get_id();
  if (self != g_swap_thread) {  // another thread's frame: what was kept belongs to no frame
    g_swap_thread = self;
    g_frame.Clear();
    return;
  }
  if (REXCVAR_GET(waw_debug_native_depth_skips)) EndDepthSkipFrame(frame);  // round 10
  if (!DrawnFrame(frame)) return;  // [waw-decomp-waw] 2026-11-11 round 5: every frame with waw_native_vulkan
  if (SavedFrame(frame)) {  // round 5: the record lines on the saved frames only
    LogFrame(frame, g_frame);
    LogFilm(base, frame);  // [waw-decomp-waw] 2026-11-11 round 3, record only
  }
#if defined(WAW_NGL_VK)
  g_film = FilmOf(base);  // [waw-decomp/waw2] 2026-11-23 round 7
  LogFilmChange(frame, g_film);
  DrawFrame(base, frame, g_frame);
#else
  (void)base;
  if (frame == kKeepEvery)
    REXLOG_INFO("waw: native side: this build has no ngl_vk (Vulkan headers or glslc missing): counts only");
#endif
  g_frame.Clear();
}

void SideStart(const std::filesystem::path& folder, SideCaptureFn capture) {
  if (!SideOn() || g_helper.joinable()) return;
  g_folder = folder;
  g_capture = std::move(capture);
  g_stop = false;
  g_helper = std::thread(RunHelper);
  if (REXCVAR_GET(waw_debug_native_side)) {
    const int64_t from = std::max<int64_t>(0, REXCVAR_GET(waw_debug_native_side_from));
    REXLOG_INFO("waw: native side: on; frames {} to {}, every {}, saved in {}", from + int64_t(kKeepEvery),
                from + int64_t(kKeepLast), kKeepEvery,
                folder.string());
  } else {  // [waw-decomp-waw] 2026-11-11 round 5
    REXLOG_INFO("waw: native side: on for the native picture in the window (waw_native_vulkan); no pictures saved");
  }
}

void SideStop() {
  {
    std::lock_guard lock(g_jobs_mutex);
    g_stop = true;
  }
  g_jobs_cv.notify_all();
  if (g_helper.joinable()) g_helper.join();
}

}  // namespace waw::native
