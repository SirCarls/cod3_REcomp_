// cod3 - [acct2-decomp] 2026-11-22 what is drawn at a distance: the Xbox 360's budgets, raised (see
// console_budgets.h).
//
// Both are values the game reads as it goes; nothing here changes what the game simulates, its speed or its clock.
//  - Detail: RE_RenderScene (campaign 0x82430710) turns r_lodscale into the scene's detail scale (smaller: the
//    detailed models stay longer; addresses.h crossref::kRLodScalePtr, ultrawide.cpp's split-screen note). The view
//    gets r_lodscale / cod3_model_detail_distance while the game draws it, then r_lodscale is put back, so the
//    console, a config and ultrawide.cpp's split-screen detail (cod3mp_split_lod, which doubles it inside) all still
//    see the game's value.
//  - Grass: [rexglue-native thread2] 2026-12-01 F5 (owner 08:20: "Add a longer grass option"; FOLIAGE.md section
//    12). The game's grass set-up (0x823F6A68; cod3mp 0x82411848), run as each level's grass file loads, stores four
//    values every view's cull reads: the patches kept (K, the nearest first), the full-density distance (Df), the
//    density factor there (F) and how far blocks are looked at (the reach). Without capture_movie it stores the
//    console's set: K 88, Df [0x826A2510], F 0.5, reach 2000. With capture_movie (the game recording a movie) it
//    stores its other set: K 500, Df = the level grass file's own distance (+0x54), F 0.5, reach = that Df. The
//    grass material's fade is made from the reach when the level's graphics are registered (0x823F7A60, from
//    CG_RegisterGraphics), so the four only take effect at a level load. cod3_grass_distance picks one of the two
//    sets, always all four values together: "console" writes nothing (the game's own values); "long" writes the
//    movie set right after the game's set-up, at the moment the game itself would. Never K alone: K 500 with the
//    console's 2000 reach was a mix the game never ran (FOLIAGE.md section 12). Only the set-up's branch is copied;
//    what else capture_movie changes (a fixed 1/30 s step for the grass and trees' sway, 0x823F3150; the reach moved
//    later by 0x823F6758) stays the game's.
//  - Long grass is steady ([rexglue-native thread2] 2026-12-01 tr8, owner 09:07 "Steady in Long only";
//    flicker1130/GRASS-DATA.md sections 7-9). The game keeps the K nearest patches IN VIEW (its cull 0x823F26A8
//    tests each 1000-unit cell against the reach and the frustum, then grassmanager::FrustumCullGPatch 0x823F10A8
//    feeds a K-entry heap); where more than K are in view, turning changes which K are nearest and the far edge
//    moves. With "long" every in-view patch that the game's own cull, reach test and density test pass is kept:
//    the same tests in the same order (the box and frustum calls are the game's own functions), only the K bound is
//    gone, and the kept list is handed on sorted by distance as the game's 0x823F2DB0 sorts it. The game's heap is
//    a fixed guest array of 2048 (0x82A1DAA0 entries, 0x82A25AA0 heap; 0x823F2778 clamps K to 2048; left as it is),
//    too small for the data (up to 4922 in view at the widest FOV), so the list is gathered host side and written
//    into the frame's list memory in the game's own layout. The native per-view lists (ngl_side, ngl_vk with
//    NGL_VK_GRASS_SIZED) are sized from the level file's own patch count at its load: nothing is ever cut. The
//    level's set is chosen whole: the movie set where the level's own distance is at least the console's 2000 reach, else the console's own set (then "long" changes only the K
//    bound): with no K bound the kept patches are exactly those of the larger reach, so Long's grass is never
//    shorter than Console's in any view (GRASS-DATA.md section 8).

#include "game/console_budgets.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

#include "game/console_math.h"
#include "game/guest.h"
#if !defined(COD3_MP)
#include "game/render_resolution.h"  // [acct2-bro] 2026-11-29 D15: the picture's height (GetWindowPicture)
#endif

REXCVAR_DEFINE_DOUBLE(cod3_model_detail_distance, 2.0, "cod3/Display",
                      "How far models keep their detailed versions, times the Xbox 360's distances: 1 = the "
                      "console's, 2 = twice as far. The game's r_lodscale is divided by this for each 3D view")
    .range(1.0, 4.0)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [acct2-bro] 2026-11-29 D15 (the 11-28 pop-in audit): the detail distance from the picture's height. The game's
// detail scale has no resolution term (RE_RenderScene: min(r_lodscale, 4) x tan(min(fov_x, fov_y) / 2) / tan(40)),
// and the Xbox 360 drew the scene 624 lines tall (1040x624). A model at view depth z covers H / (2 z tan(fov_y / 2))
// of the picture's H lines, so a switch at the same depth is H / 624 times as large on screen here as on the
// console; dividing r_lodscale by H / 624 moves every switch out until it is as large as the console's. On, the
// distance is max(cod3_model_detail_distance, H / 624), at most 4: never less detail than the setting gives, and
// from 1248 lines up each switch as small on screen as on the console (1440p 2.31, 2160p 3.46). Campaign only:
// cod3mp's split views are half as tall and keep their own rule (cod3mp_split_lod).
#if !defined(COD3_MP)
REXCVAR_DEFINE_BOOL(cod3_model_detail_auto, true, "cod3/Display",
                    "Models keep their detail at least as far as the picture's height asks (its lines / 624, the "
                    "Xbox 360's scene), up to 4 times: each detail change is then no larger on screen than on the "
                    "console. cod3_model_detail_distance stays the least")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
#endif
// [rexglue-native thread2] 2026-12-01 F5: one setting for the whole screen, not one per player (_p2.._p4): the game
// keeps one grass set per level, which every view's cull reads, and the fade made from it is the one grass
// material's. One value also keeps split screen fair: grass hides a player equally in every view.
REXCVAR_DEFINE_STRING(cod3_grass_distance, "console", "cod3/Display",
                      "How far grass is drawn: console (the Xbox 360's: the 88 patches nearest you, out to 2000 "
                      "units) or long (longer and steadier: every patch in view is drawn, out to the level's own "
                      "grass distance and never less far than console; costs frame time where grass is dense). "
                      "Applies from the next level or map")
    .allowed({"console", "long"})
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// The setting before 2026-12-01, kept only so a saved value can be carried over (MigrateGrassSetting): above 88 it
// becomes "long", 88 "console". Nothing else reads it.
REXCVAR_DEFINE_INT32(cod3_grass_patches, 88, "cod3",
                     "Retired: cod3_grass_distance replaces it (a saved value above 88 became \"long\" once)")
    .range(88, 1024);

// tr8 PROOF ONLY (removed at landing): cod3_grass_long_steady false gives tr7's Long (the movie set on every level,
// the game's K 500 bound) in the same build, for the Console / tr7-Long / steady-Long cost and edge comparison.
REXCVAR_DEFINE_BOOL(cod3_grass_long_steady, true, "cod3",
                    "tr8 proof switch: on, Long keeps every patch in view (its set chosen per level); off, tr7's "
                    "Long (the movie set, the 500 nearest)");

namespace cod3::budgets {
namespace {

using cod3::guest::ReadF32;
using cod3::guest::ReadU32;
using cod3::guest::WriteF32;
using cod3::guest::WriteU32;

#if defined(COD3_MP)
constexpr uint32_t kLodScaleDvar = 0x82BA333C;  // cvar_t* r_lodscale (ultrawide.cpp kMpLodScaleDvar)
constexpr uint32_t kGrassBudget = 0x825D5414;   // u32 (dev/waw-decomp/cod3/mp/globals.tsv: 0x8240C138, 0x82411848)
// [rexglue-native thread2] 2026-12-01 F5: the set-up's other three (mp/globals_sp_to_mp.tsv; D mp 82410000.c 989-1002)
constexpr uint32_t kGrassFullDensity = 0x825D5418;  // float Df (0x8240AB38, 0x8240C138)
constexpr uint32_t kGrassFactor = 0x825D541C;       // float F
constexpr uint32_t kGrassReach = 0x825D5440;        // float (ultrawide.cpp kGrassDistance)
// tr8 steady Long (mp/globals_sp_to_mp.tsv, mp/names.tsv; MP decomp 82400000.c 0x8240AB38, 0x8240C840)
constexpr uint32_t kGrassMode = 0x825B24E0;         // u32: 2 = the near ramp (0x8240AB38)
constexpr uint32_t kGrassRampStart = 0x82683098;    // float: the console's Df (400.0, read from the xex)
constexpr uint32_t kGrassKeptCount = 0x82BCCAB0;    // u32: the patches the last cull kept (ultrawide kGrassVisible)
constexpr uint32_t kListCursor = 0x82A8C144;        // the frame's list memory cursor (list_memory.cpp)
constexpr uint32_t kCurrentScene = 0x82A8C12C;      // the scene being built (+0x344 nodes, +0x348 count)
constexpr uint32_t kVisQueryNodeVtable = 0x8207A718;  // GrassVisQueryNode [0x8207B7B0]
constexpr uint32_t kRenderNodeVtable = 0x8207A700;    // GrassRenderNode [0x8207B798]
// [rexglue-native thread2] 2026-12-01 grass-long-align: the constants 0x8240AB38 loads (generated cod3mp_recomp.25.cpp
// sub_8240AB38; the same cells as grass_native.cpp's cod3mp Addresses). Read, not written in, so the hook's density
// is the game's to the bit: D mp 82400000.c 6085+ shows these cells as 650 / 2.6 / 0.001 / 1 / 0.
constexpr uint32_t kGrassHalf = 0x82062C94;         // float 0.5: the patch's middle height (r31 0x8206178C + 0x1508)
constexpr uint32_t kGrassDensityCap = 0x8206178C;   // float 1: the most density stored, and the ramp's base
constexpr uint32_t kGrassDensityFloor = 0x820641A0; // float 0: the near ramp before its start, and the least kept
constexpr uint32_t kGrassRampEnd = 0x820854AC;      // float 650: the near ramp ends here
constexpr uint32_t kGrassRampSlope = 0x8208556C;    // float 2.6: the near ramp's slope
constexpr uint32_t kGrassLeastDensity = 0x820852B4; // float 0.001: below it a patch isn't kept
#else
constexpr uint32_t kLodScaleDvar = 0x82A11B5C;  // cvar_t* r_lodscale (addresses.h crossref::kRLodScalePtr)
constexpr uint32_t kGrassBudget = 0x825CC590;   // u32 (dev/waw-decomp/cod3/globals.tsv: 0x823F26A8, 0x823F6A68)
// [rexglue-native thread2] 2026-12-01 F5: the set-up's other three (globals.tsv; D 823F0000.c 4547-4561)
constexpr uint32_t kGrassFullDensity = 0x825CC594;  // float Df (0x823F10A8, 0x823F26A8)
constexpr uint32_t kGrassFactor = 0x825CC598;       // float F
constexpr uint32_t kGrassReach = 0x825CC59C;        // float (0x823F26A8, 0x823F7A60's fade)
// tr8 steady Long (globals.tsv; D 823F0000.c 658-764, 1904-1990)
constexpr uint32_t kGrassMode = 0x825A2158;         // u32: 2 = the near ramp (0x823F10A8)
constexpr uint32_t kGrassRampStart = 0x826A2510;    // float: the console's Df (400.0, read from the xex)
constexpr uint32_t kGrassKeptCount = 0x82A2AD80;    // u32: the patches the last cull kept
constexpr uint32_t kListCursor = 0x8290E9BC;        // the frame's list memory cursor (list_memory.cpp)
constexpr uint32_t kCurrentScene = 0x8290E9A4;      // the scene being built (+0x344 nodes, +0x348 count)
constexpr uint32_t kVisQueryNodeVtable = 0x8207B7B0;  // GrassVisQueryNode (names.tsv)
constexpr uint32_t kRenderNodeVtable = 0x8207B798;    // GrassRenderNode (names.tsv)
// [rexglue-native thread2] 2026-12-01 grass-long-align: the constants 0x823F10A8 loads (generated cod3_recomp.70.cpp
// grassmanager__FrustumCullGPatch; the same cells as grass_native.cpp's Addresses). Read, not written in, so the
// hook's density is the game's to the bit: D 823F0000.c 708-719's 650 / 2.6 / 0.001 / 1 / 0 are these cells.
constexpr uint32_t kGrassHalf = 0x82062720;         // float 0.5: the patch's middle height (r31 0x82064200 - 0x1AE0)
constexpr uint32_t kGrassDensityCap = 0x82064200;   // float 1: the most density stored, and the ramp's base
constexpr uint32_t kGrassDensityFloor = 0x82062C54; // float 0: the near ramp before its start, and the least kept
constexpr uint32_t kGrassRampEnd = 0x8207C7E4;      // float 650: the near ramp ends here
constexpr uint32_t kGrassRampSlope = 0x8207C8D0;    // float 2.6: the near ramp's slope
constexpr uint32_t kGrassLeastDensity = 0x8207C614; // float 0.001: below it a patch isn't kept
#endif
// The grass manager (0x823F2DB0's *r3) and a patch (12 bytes in the level's grass file: +0 its index in the cell,
// +4/+8 its lowest and highest z); GRASS-DATA.md section 1.
constexpr uint32_t kManagerGrassFile = 0x4C;     // the level's grass file (+0x0C the patch size)
constexpr uint32_t kManagerCells = 0x1A8;        // the cells this cull kept: {cell, list} x count
constexpr uint32_t kManagerCellCount = 0x1B0;    // ... their count; a kept patch records the index it will get
constexpr uint32_t kManagerHalfPatch = 0x194;    // half the patch size
constexpr uint32_t kManagerPatchesARow = 0x19C;  // patches a row in a cell (10)
constexpr uint32_t kConsoleReachUnits = 2000;    // the console set's reach (0x44FA0000)
// The level grass file's layout (GRASS-DATA.md section 1): +0x10 block count, blocks from +0x74 (0x28 bytes, +0x24
// cell count), each cell 0x10 bytes (+4 patch count) and its patches 0x0C bytes each.
constexpr uint32_t kFileBlockCount = 0x10, kFileBlocks = 0x74, kBlockBytes = 0x28, kBlockCellCount = 0x24;
constexpr uint32_t kCellBytes = 0x10, kCellPatchCount = 0x04, kPatchBytes = 0x0C;
constexpr uint32_t kMostCellPatches = 100;  // 10 x 10 a cell
// The set-up's r4, the level's grass file: it stores nothing unless the file starts with this tag and version
// (0x823F6A68's first compares; cod3mp's the same).
constexpr uint32_t kGrassFileTag = 0x5F424749;  // "_BGI"
constexpr uint32_t kGrassFileVersion = 12;
constexpr uint32_t kGrassFileDistance = 0x54;   // float: the distance capture_movie's set uses for Df and the reach
constexpr uint32_t kMovieGrass = 500;           // capture_movie's K
constexpr float kMovieFactor = 0.5f;            // its F (the same 0.5 as the console's)
constexpr uint32_t kCvarValue = 0x1C;  // cvar_t's float (addresses.h cvar::kValue)
constexpr uint32_t kConsoleGrass = 88;   // what the set-up stores without capture_movie

bool ValidPointer(uint32_t address) { return address >= 0x10000 && (address & 3) == 0; }

// [rexglue-native thread2] 2026-12-01 grass-long-align: FrustumCullGPatch's single-precision steps as the generated
// code writes them (an FPR holds a double), so the steady Long list matches the native cull's (grass_native.cpp
// CullPatch) to the bit. Each op is its own statement through Rs, so the compiler can't fuse or reorder across it.
double Rs(double x) { return double(float(x)); }                                // frsp, and fadds/fmuls/fdivs
double Fmadds(double a, double b, double c) { return rex::ppc::ScalarSingle::MultiplyAdd(a, b, c); }
double Cfid(int32_t v) { return double(int64_t(v)); }                           // extsw + fcfid
int32_t Divw(int32_t n, int32_t d) { return (d && !(n == INT32_MIN && d == -1)) ? n / d : 0; }  // divw's 0 rule
// lfs: a guest single widened to the register's double (an x86 conversion quiets a signaling NaN, as the PPC does).
double Lfs(uint8_t* base, uint32_t address) { return double(cod3::guest::ReadF32(base, address)); }
// stfs: the register's double narrowed to a single. Through a volatile, because the compiler folds
// float(double(f)) back to f, which would keep a signaling NaN that the game's lfs/stfs round trip quiets.
float Stfs(double x) {
  volatile double held = x;
  return float(held);
}

bool GrassDistanceLong() { return rex::cvar::GetFlagByName("cod3_grass_distance") == "long"; }

// Every patch in the level's grass file (the walk 0x823F6A68 makes). 0 for a file that doesn't read sanely.
uint32_t CountFilePatches(uint8_t* base, uint32_t file) {
  const uint32_t blocks = ReadU32(base, file + kFileBlockCount);
  if (blocks > 4096) return 0;
  uint32_t at = file + kFileBlocks, patches = 0;
  for (uint32_t b = 0; b < blocks; ++b) {
    const uint32_t cells = ReadU32(base, at + kBlockCellCount);
    if (cells > 65536) return 0;
    at += kBlockBytes;
    for (uint32_t c = 0; c < cells; ++c) {
      const uint32_t count = ReadU32(base, at + kCellPatchCount);
      if (count > kMostCellPatches) return 0;
      patches += count;
      at += kCellBytes + kPatchBytes * count;
    }
  }
  return patches;
}

}  // namespace

// tr8: set at each level's grass set-up (the game thread), read by every view's cull of that level: true when the
// level got Long, so its views keep every in-view patch (no K bound). Like the four values, it changes only at a
// level load.
std::atomic<bool> g_steady_long{false};
// tr8: the level's own grass patch count (every patch its file holds) and a number that changes at each level's grass
// set-up; ngl_side sizes the native per-view lists from them, once a level (coordinator ruling: no fixed limit). A
// view never keeps more than the level has, so nothing is ever cut.
std::atomic<uint32_t> g_level_patches{0}, g_level_generation{0};

uint32_t LevelGrassPatches() { return g_level_patches.load(std::memory_order_acquire); }
uint32_t LevelGrassGeneration() { return g_level_generation.load(std::memory_order_acquire); }

namespace {

// One patch kept by the steady cull, in the order the game's cull reaches it; written out as the game's 16-byte
// entry {+0 patch, +4 density, +8 distance, +0xC cell index (u16), +0xE 0}.
struct KeptPatch {
  uint32_t patch;
  float density, distance;
  uint16_t cell;
};
// The view being culled now (the game thread; views are culled one after another), or null: not collecting.
thread_local std::vector<KeptPatch>* t_kept = nullptr;

}  // namespace

// [native1201] 2026-12-01 C14 (console_budgets.h): the native cull feeds the same list FrustumCullGPatch's hook does.
bool CollectingLongGrass() { return t_kept != nullptr; }
bool KeepLongGrassPatch(uint32_t patch, float density, float distance, uint16_t cell) {
  if (!t_kept) return false;
  t_kept->push_back({patch, density, distance, cell});
  return true;
}
size_t LongGrassCount() { return t_kept ? t_kept->size() : 0; }
bool LongGrassEntry(size_t i, uint32_t* patch, float* density, float* distance, uint16_t* cell) {
  if (!t_kept || i >= t_kept->size()) return false;
  const KeptPatch& k = (*t_kept)[i];
  *patch = k.patch;
  *density = k.density;
  *distance = k.distance;
  *cell = k.cell;
  return true;
}

// [rexglue-native thread2] 2026-12-01 F5: a cod3_grass_patches saved in the settings file (only a value set on
// purpose is there: the file keeps what differs from the default) becomes cod3_grass_distance once, unless that is
// saved too: above 88 "long" (the nearest to more grass the game has), 88 "console". The old line is then dropped.
void MigrateGrassSetting() {
  if (rex::cvar::GetFlagSource("cod3_grass_patches") != rex::cvar::Source::kConfig) return;
  const int patches = REXCVAR_GET(cod3_grass_patches);
  if (rex::cvar::GetFlagSource("cod3_grass_distance") != rex::cvar::Source::kConfig) {
    rex::cvar::SetFlagByName("cod3_grass_distance", patches > static_cast<int>(kConsoleGrass) ? "long" : "console");
    REXLOG_INFO("cod3: budgets: the saved cod3_grass_patches {} is now cod3_grass_distance {}", patches,
                rex::cvar::GetFlagByName("cod3_grass_distance"));
  }
  rex::cvar::ResetToDefault("cod3_grass_patches");
}

#if !defined(COD3_MP)
constexpr double kConsoleSceneLines = 624.0;  // [acct2-bro] 2026-11-29 D15: the console's scene, 1040x624
#endif

uint32_t DetailBegin(uint8_t* base, float* saved) {
  double distance = REXCVAR_GET(cod3_model_detail_distance);
#if !defined(COD3_MP)
  if (REXCVAR_GET(cod3_model_detail_auto)) {  // [acct2-bro] 2026-11-29 D15: at least the picture's height asks
    cod3::WindowPicture picture;
    if (cod3::GetWindowPicture(&picture) && picture.picture_height > 0)
      distance = std::max(distance, picture.picture_height / kConsoleSceneLines);
  }
#endif
  if (!(distance > 1.0)) return 0;
  const uint32_t dvar = ReadU32(base, kLodScaleDvar);
  if (!ValidPointer(dvar)) return 0;  // not registered yet (before the renderer starts)
  *saved = ReadF32(base, dvar + kCvarValue);
  if (!(*saved > 0.01f && *saved < 16.0f)) return 0;  // not a value the game would use: leave it alone
  const float scale = static_cast<float>(*saved / std::min(distance, 4.0));
  WriteF32(base, dvar + kCvarValue, scale);
  static std::atomic<float> logged{0.0f};
  if (logged.exchange(scale, std::memory_order_relaxed) != scale)
    REXLOG_INFO("cod3: budgets: models keep their detail {:.2f} times as far (r_lodscale {:.2f}, {:.2f} for each 3D "
                "view)",
                distance, *saved, scale);
  return dvar;
}

void DetailEnd(uint8_t* base, uint32_t dvar, float saved) {
  if (dvar) WriteF32(base, dvar + kCvarValue, saved);
}

}  // namespace cod3::budgets

// The grass set-up (cod3mp: sub_82411848, mp_aliases.h): the game's own set first; then, with "long", the game's
// movie set in its place, all four values, as 0x823F6A68's capture_movie branch writes them.
REX_EXTERN(__imp__sub_823F6A68);
REX_HOOK_RAW(sub_823F6A68) {
  namespace b = cod3::budgets;
  using cod3::guest::ReadF32;
  using cod3::guest::ReadU32;
  const uint32_t grass_file = ctx.r4.u32;  // (r3 and r4 are the game's to change: read before it runs)
  __imp__sub_823F6A68(ctx, base);
  if (!b::ValidPointer(grass_file) || ReadU32(base, grass_file) != b::kGrassFileTag ||
      ReadU32(base, grass_file + 4) != b::kGrassFileVersion)
  {
    cod3::budgets::g_steady_long.store(false, std::memory_order_relaxed);  // (a level without grass: nothing to keep)
    return;  // not a grass file the set-up takes: it stored nothing, and nothing is written here either
  }
  // The native per-view lists: sized from the level's own count, once (ngl_side, on its next grass frame).
  b::g_level_patches.store(b::CountFilePatches(base, grass_file), std::memory_order_release);
  b::g_level_generation.fetch_add(1, std::memory_order_acq_rel);
  const bool long_grass = b::GrassDistanceLong();
  // Long chooses one whole set for the level: the movie set when its distance reaches at least the console's 2000,
  // else the console's own set (written by the game already). Never a mix of the two.
  const float distance = ReadF32(base, grass_file + b::kGrassFileDistance);
  const bool steady = REXCVAR_GET(cod3_grass_long_steady);  // tr8 proof switch; at landing always true
  const bool movie_set = long_grass && distance >= (steady ? static_cast<float>(b::kConsoleReachUnits) : 1.0f) &&
                         distance < 100000.0f;
  if (movie_set) {
    cod3::guest::WriteU32(base, b::kGrassBudget, b::kMovieGrass);
    cod3::guest::WriteF32(base, b::kGrassFullDensity, distance);
    cod3::guest::WriteF32(base, b::kGrassFactor, b::kMovieFactor);
    cod3::guest::WriteF32(base, b::kGrassReach, distance);
  }
  b::g_steady_long.store(long_grass && steady, std::memory_order_relaxed);
  // Once per level: the set in use, as the game's cull will read it (the check plan's line).
  REXLOG_INFO("cod3: budgets: grass {}: {} patches{}, full density to {:.0f}, factor {:.2f}, blocks to {:.0f} (the "
              "level's own distance {:.0f}, {} patches in all)",
              !long_grass ? "console (the game's own)"
                          : !steady ? "long (tr7: the game's movie set)"
                          : movie_set ? "long (the game's movie set, every patch in view)"
                                      : "long (the console's set, every patch in view)",
              ReadU32(base, b::kGrassBudget), long_grass && steady ? " (no bound)" : "",
              ReadF32(base, b::kGrassFullDensity), ReadF32(base, b::kGrassFactor), ReadF32(base, b::kGrassReach),
              distance, b::LevelGrassPatches());
}

// ---------------------------------------------------------------------------------------------------------------
// tr8 steady Long: every in-view patch the game's cull passes is kept (GRASS-DATA.md section 7).
//
// The game per view (RE_RenderScene -> 0x82430210 -> 0x823F2DB0 [cod3mp 0x8240C840]): 0x823F26A8 [0x8240C138]
// resets the heap, makes the view's planes, walks every cell, tests it against the reach and the frustum and calls
// FrustumCullGPatch [0x8240AB38] for each patch of a cell in view; that function tests a partly-in-view cell's patch
// box (0x820FA740 [0x8210C668]), works out the distance and density, and keeps the K nearest in a heap. 0x823F2DB0
// then copies the kept entries into the frame's list memory, sorts them by distance and adds two scene nodes.
// Here, for a Long level: 0x823F2DB0's hook runs the game's own cull (through its symbol, so ultrawide.cpp's
// cod3mp_split_grass still scales each split view's reach), FrustumCullGPatch's hook keeps every patch that passes
// the game's own tests (the same arithmetic, in single precision as the game's), and 0x823F2DB0's work is done here
// with that list in the game's layout. Console levels run the game's code untouched.
#if defined(COD3_MP)
#define COD3_GRASS_LIST sub_8240C840
#define COD3_GRASS_CULL sub_8240C138
#define COD3_GRASS_PATCH sub_8240AB38
#define COD3_GRASS_BOX sub_8210C668
#else
#define COD3_GRASS_LIST sub_823F2DB0
#define COD3_GRASS_CULL sub_823F26A8
#define COD3_GRASS_PATCH grassmanager__FrustumCullGPatch
#define COD3_GRASS_BOX sub_820FA740
#endif
#define COD3_IMP_(name) __imp__##name
#define COD3_IMP(name) COD3_IMP_(name)

REX_EXTERN(COD3_GRASS_CULL);
REX_EXTERN(COD3_GRASS_BOX);

// FrustumCullGPatch(r3 manager, r4 the cell's "something kept" byte, r5 the level's grass file, r6 the patch, r10 2
// when the cell is partly in view; f1 Df^2 x F, f2/f3 the cell's corner x/y; stack +0x54 the view's planes, +0x5C
// the eye (16-aligned vector), +0x64 K, +0x6C/+0x74 the heap's free cursor and end) [G tr8 cod3_recomp.70.cpp 21565+].
REX_EXTERN(COD3_IMP(COD3_GRASS_PATCH));
REX_HOOK_RAW(COD3_GRASS_PATCH) {
  namespace b = cod3::budgets;
  using cod3::guest::ReadF32;
  using cod3::guest::ReadU32;
  std::vector<b::KeptPatch>* kept = b::t_kept;
  if (!kept) {  // not a steady Long view: the game's own
    COD3_IMP(COD3_GRASS_PATCH)(ctx, base);
    return;
  }
  // [rexglue-native thread2] 2026-12-01 grass-long-align: every step below is the generated code's (tr8
  // cod3_recomp.70.cpp 21565+, cod3mp_recomp.25.cpp sub_8240AB38; grass_native.cpp CullPatch is the same), in its
  // order, with its constants read from where it reads them, so a Long view's list is the game's to the bit and
  // G-L1's "entries the same" against the native cull holds without a tolerance.
  using b::Cfid;
  using b::Divw;
  using b::Fmadds;
  using b::Lfs;
  using b::Rs;
  using b::Stfs;
  const uint32_t manager = ctx.r3.u32, flag = ctx.r4.u32, file = ctx.r5.u32, patch = ctx.r6.u32;
  const bool partial = ctx.r10.u32 == 2;
  // f1, f2, f3 as the registers hold them (doubles): fdivs and fmadds take them so, not narrowed first.
  const double numerator = ctx.f1.f64, cell_x = ctx.f2.f64, cell_y = ctx.f3.f64;
  const uint32_t stack = ctx.r1.u32;
  const uint32_t planes = ReadU32(base, stack + 0x54), eye = ReadU32(base, stack + 0x5C) & ~15u;  // lvx128: & ~15
  ctx.fpscr.disableFlushMode();  // scalar steps without flushing (the generated code's stfd at entry)
  const double patch_size = Lfs(base, file + 0x0C), half = Lfs(base, manager + b::kManagerHalfPatch);
  const int32_t per_row = static_cast<int32_t>(ReadU32(base, manager + b::kManagerPatchesARow));
  const int32_t index = static_cast<int32_t>(ReadU32(base, patch));
  const double low = Lfs(base, patch + 4), high = Lfs(base, patch + 8);
  // The patch's row and column (divw, then mullw/subf: a 0 or odd per_row goes the game's way, not dropped), its
  // corner by fmadds (one rounding, as the game; the old hook rounded the product and the sum apart).
  const int32_t row = Divw(index, per_row);
  const int32_t col = static_cast<int32_t>(static_cast<uint32_t>(index) -
                                           static_cast<uint32_t>(per_row) * static_cast<uint32_t>(row));
  const double z_mid = Rs(Rs(low + high) * Lfs(base, b::kGrassHalf));
  const double y0 = Fmadds(Rs(Cfid(row)), patch_size, cell_y);
  const double x0 = Fmadds(Rs(Cfid(col)), patch_size, cell_x);
  // The distance as the game's VMX code makes it: eye - middle (vsubfp) and vmsum3fp128 (the dot product of
  // lanes 1-3: the guest's x, y, z) with flush-to-zero and denormals-are-zero on, then fsqrts with them off. Lane 3
  // is the guest's element 0; lane 0 (the w the guest leaves as stack data) is left out of it.
  const simde__m128 eye_v = simde_mm_set_ps(ReadF32(base, eye), ReadF32(base, eye + 4), ReadF32(base, eye + 8), 0.0f);
  const simde__m128 middle_v = simde_mm_set_ps(Stfs(Rs(half + x0)), Stfs(Rs(half + y0)), Stfs(z_mid), 0.0f);
  ctx.fpscr.enableFlushModeUnconditional();
  const simde__m128 difference = rex::ppc::VmxFloat::Subtract(eye_v, middle_v);
  const simde__m128 squared = rex::ppc::XenonDotProduct::Dot3(difference, difference);
  ctx.fpscr.disableFlushModeUnconditional();
  const double distance = Rs(std::sqrt(double(simde_mm_cvtss_f32(squared))));
  if (partial) {  // the patch's own box against the view, by the game's function (nonzero: outside)
    const uint64_t saved_r1 = ctx.r1.u64;
    ctx.r1.u32 = stack - 0x80;  // room of our own below the caller's frame; the box above the callee's frame
    const uint32_t box = ctx.r1.u32 + 0x60;
    const double size = Lfs(base, file + 0x0C);  // (the game loads it again here)
    const double corners[6] = {x0, y0, low, Rs(size + x0), Rs(size + y0), high};
    for (int i = 0; i < 6; ++i) cod3::guest::WriteF32(base, box + 4 * i, Stfs(corners[i]));
    ctx.r3.u64 = box;
    ctx.r4.u64 = planes;
    COD3_GRASS_BOX(ctx, base);
    const bool outside = (ctx.r3.u32 & 0xFF) != 0;
    ctx.r1.u64 = saved_r1;
    if (outside) return;
  }
  ctx.fpscr.disableFlushMode();  // (the box test may leave flushing on; the game turns it off here too)
  // The near ramp (mode 2): the floor before its start, (d - start) x slope up to its end, else d. Each test is the
  // game's fcmpu + blt/bge, so a NaN d falls through to "d" as there (C++'s < is false on NaN, as fcmpu's lt bit).
  const double floor = Lfs(base, b::kGrassDensityFloor);
  double density = distance;
  if (static_cast<int32_t>(ReadU32(base, b::kGrassMode)) == 2) {
    const double start = Lfs(base, b::kGrassRampStart);
    if (distance < start) {
      density = floor;
    } else if (distance < Lfs(base, b::kGrassRampEnd)) {
      density = Rs(Rs(distance - start) * Lfs(base, b::kGrassRampSlope));
    }
  }
  // Past full density: F Df^2 / d^2; else the ramp to the factor as ONE fmadds (cap + (F - cap) x d / Df). The
  // game's branch is "bgt", so a NaN goes the ramp's way (the old hook's "<=" sent it the other).
  double cap = Lfs(base, b::kGrassDensityCap);
  const double full = Lfs(base, b::kGrassFullDensity);
  if (density > full) {
    density = Rs(density * density);
    density = Rs(numerator / density);
  } else {
    density = Rs(density / full);
    const double span = Rs(Lfs(base, b::kGrassFactor) - cap);
    density = Fmadds(span, density, cap);
  }
  // Dropped only by the game's two "blt"s: below the floor, or (not above the cap) below the least density. A NaN
  // density passes both and is kept with a NaN density, as the game and the native cull keep it.
  if (density < floor) return;
  if (!(density > cap)) {
    cap = density;  // the density written: the cap above it, else itself
    if (density < Lfs(base, b::kGrassLeastDensity)) return;
  }
  cod3::guest::WriteU8(base, flag, 1);  // the cell gets recorded (0x823F26A8 adds it to manager +0x1A8)
  kept->push_back({patch, Stfs(cap), Stfs(distance),
                   static_cast<uint16_t>(ReadU32(base, manager + b::kManagerCellCount))});
}

// 0x823F2DB0 [0x8240C840](r3 the manager's holder).
REX_EXTERN(COD3_IMP(COD3_GRASS_LIST));
REX_HOOK_RAW(COD3_GRASS_LIST) {
  namespace b = cod3::budgets;
  using cod3::guest::ReadU32;
  using cod3::guest::WriteF32;
  using cod3::guest::WriteU16;
  using cod3::guest::WriteU32;
  if (!b::g_steady_long.load(std::memory_order_relaxed)) {
    COD3_IMP(COD3_GRASS_LIST)(ctx, base);
    return;
  }
  const uint32_t holder = ctx.r3.u32;
  const uint32_t manager = b::ValidPointer(holder) ? ReadU32(base, holder) : 0;
  if (!b::ValidPointer(manager)) return;
  for (uint32_t at : {0x4Cu, 0x00u, 0x50u, 0x54u, 0x58u, 0x5Cu, 0x64u, 0x60u})  // the game's own checks
    if (!ReadU32(base, manager + at)) return;
  static thread_local std::vector<b::KeptPatch> kept;  // its room kept between frames
  kept.clear();
  kept.reserve(b::LevelGrassPatches());  // (once a level: a view keeps at most every patch of the level)
  b::t_kept = &kept;
  ctx.r3.u64 = manager;
  COD3_GRASS_CULL(ctx, base);
  b::t_kept = nullptr;
  // The game's order: by distance, nearest first (its 0x8234B780 sort with 0x823EE2E0).
  std::stable_sort(kept.begin(), kept.end(),
                   [](const b::KeptPatch& l, const b::KeptPatch& r) { return l.distance < r.distance; });
  const uint32_t count = static_cast<uint32_t>(kept.size());
  WriteU32(base, b::kGrassKeptCount, count);  // as the game's cull leaves it (read by the logs)
  const int32_t cells = static_cast<int32_t>(ReadU32(base, manager + b::kManagerCellCount));
  if (cells <= 0 || !count) return;
  // The list block, as 0x823F2DB0 lays it out: 16 bytes {cells*, entry pointers*, entries*, u16 cells, u16 count},
  // the cells (8 bytes each), the pointers (4 each), the entries (16 each).
  const uint32_t block = (ReadU32(base, b::kListCursor) + 15u) & ~15u;
  if (!block) return;
  const uint32_t cell_list = block + 16, pointers = cell_list + 8u * cells, entries = pointers + 4u * count;
  WriteU32(base, b::kListCursor, entries + 16u * count);
  WriteU16(base, block + 0x0C, static_cast<uint16_t>(cells));
  WriteU16(base, block + 0x0E, static_cast<uint16_t>(count));
  WriteU32(base, block + 0, cell_list);
  WriteU32(base, block + 4, pointers);
  WriteU32(base, block + 8, entries);
  std::memmove(base + cell_list, base + ReadU32(base, manager + b::kManagerCells), 8u * cells);
  for (uint32_t i = 0; i < count; ++i) {
    const uint32_t entry = entries + 16u * i;
    WriteU32(base, entry + 0, kept[i].patch);
    WriteF32(base, entry + 4, kept[i].density);
    WriteF32(base, entry + 8, kept[i].distance);
    WriteU16(base, entry + 0x0C, kept[i].cell);
    WriteU16(base, entry + 0x0E, 0);
    WriteU32(base, pointers + 4u * i, entry);
  }
  // The two scene nodes (0x34 bytes): the visibility query node, then the render node 0x20 into it.
  const uint32_t node = (ReadU32(base, b::kListCursor) + 15u) & ~15u, scene = ReadU32(base, b::kCurrentScene);
  if (!node || !b::ValidPointer(scene)) return;
  WriteU32(base, b::kListCursor, node + 0x34);
  WriteU32(base, node + 0x00, b::kVisQueryNodeVtable);
  WriteU32(base, node + 0x08, 0);
  WriteU32(base, node + 0x0C, holder);
  WriteU32(base, node + 0x10, block);
  WriteU32(base, node + 0x04, ReadU32(base, scene + 0x344));
  WriteU32(base, scene + 0x344, node);
  WriteU32(base, scene + 0x348, ReadU32(base, scene + 0x348) + 1);
  const uint32_t render = node + 0x20;
  WriteU32(base, render + 0x00, b::kRenderNodeVtable);
  WriteU32(base, render + 0x08, 0xFFFFFFFFu);
  WriteU32(base, node + 0x2C, holder);
  WriteU32(base, node + 0x30, block);
  WriteU32(base, render + 0x04, ReadU32(base, scene + 0x344));
  WriteU32(base, scene + 0x344, render);
  WriteU32(base, scene + 0x348, ReadU32(base, scene + 0x348) + 1);
}
