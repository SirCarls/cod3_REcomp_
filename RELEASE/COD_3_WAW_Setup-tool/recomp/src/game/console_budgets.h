// cod3 - [acct2-decomp] 2026-11-22 what is drawn at a distance: the Xbox 360's budgets, raised for the PC.
//
// The owner, 2026-11-22: lift "Detail at a distance" and "Grass at a distance", "On by default" after tests. Both
// programs; both settings put the console's own values back.
//  - cod3_model_detail_distance: how far models keep their detailed versions, times the console's distances. The
//    game picks a model's detail from r_lodscale (smaller: more detail); for each 3D view (RE_RenderScene) it gets
//    r_lodscale divided by this, and its own value back afterwards, so the dvar itself never changes.
//  - cod3_grass_distance ([rexglue-native thread2] 2026-12-01 F5, owner 08:20 "Add a longer grass option"; it
//    replaces cod3_grass_patches): which of the game's own two grass sets each level gets. "console" (the default)
//    writes nothing: the game's 88 patches, full density distance, 0.5 and 2000 reach. "long" writes the set the
//    game stores itself when it records a movie (capture_movie): 500 patches, with the level's own grass distance as
//    the full-density distance and the reach. Written right after the game's grass set-up (sub_823F6A68), so it
//    takes effect at the next level load. [tr8, owner 09:07 "Steady in Long only"] "long" keeps every patch in view
//    (no K bound) and takes the movie set only where its distance reaches the console's 2000, else the console's
//    set: never shorter than "console" (flicker1130/GRASS-DATA.md sections 7-8).

#pragma once

#include <cstddef>

#include <cstdint>

namespace cod3::budgets {

// Around one RE_RenderScene call (the game's main thread): r_lodscale for the view, and the value to put back.
// DetailBegin returns the dvar written (0: none, nothing to put back).
uint32_t DetailBegin(uint8_t* base, float* saved);
void DetailEnd(uint8_t* base, uint32_t dvar, float saved);

// [rexglue-native thread2] 2026-12-01 F5: once at start, after the settings file is read: a saved
// cod3_grass_patches becomes cod3_grass_distance ("long" above 88, else "console"), unless that is saved too.
void MigrateGrassSetting();

// [rexglue-native thread2] 2026-12-01 tr8: the level's own grass patch count (its grass file's every patch; 0 before
// a level with grass) and a number that changes at each level's grass set-up, for sizing the native per-view grass
// lists once a level (ngl_side.cpp GrassFor).
uint32_t LevelGrassPatches();
uint32_t LevelGrassGeneration();

// [native1201] 2026-12-01 C14: the steady Long collector, for a native grass cull (grass_native.cpp). True while a
// steady Long view's cull runs on this thread (0x823F2DB0's hook, console_budgets.cpp): its patches go to
// KeepLongGrassPatch instead of the game's heap.
bool CollectingLongGrass();
// One patch that passed the cull's view, box and density tests, in the order the cull reaches it: what
// FrustumCullGPatch's hook keeps (density as written, at most 1; the list count at manager+0x1B0 as the cell
// index). False when no steady Long view is being culled on this thread (nothing kept).
bool KeepLongGrassPatch(uint32_t patch, float density, float distance, uint16_t cell);
// The collector's list so far (count, and entry i): for the native cull's in-binary Long check, which compares
// what the game's cull + FrustumCullGPatch's hook collected with the native result.
size_t LongGrassCount();
bool LongGrassEntry(size_t i, uint32_t* patch, float* density, float* distance, uint16_t* cell);

}  // namespace cod3::budgets
