// The game's door to its camos: the layer drawn over a first-person gun, and the lists and choices of the F2 menu.
//
// The setup tool turns the player's own camos (from any Call of Duty, or plain pictures) into checked camo files:
// <game folder>/data/cod3/camos/<id>.c3camo and index.tsv (docs/CONVERTERS.md). The game reads only those. Nothing
// of the game is changed: the native renderer asks LayerFor() at a first-person gun draw and, when it gets a layer,
// draws the gun's own pass with the pattern over it. No answer (no choice, switched off, not loaded yet, a file that
// can't be used) means the gun is drawn exactly as before.
//
// This file is only the door. The work is done by the small classes in game/camo/ (start at camo_system.h); this
// door hands them the settings, the frame's real time and the renderer.
//
// Safety: every camo file is checked again by the game before use (sizes, places, counts, limits, both checksums);
// reading and preparing run on a thread of their own, never in a frame; textures are made on the drawing thread, a
// share of each frame's time at most; a choice changes only at the start of a frame, so a swap in the middle of a
// frame can't happen; a file that fails is logged once and not read again until the menu's "Look again".
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "game/camo/camo_index.h"
#include "game/camo/camo_store.h"

namespace cod3::ngl_camo {

// One camo of the list (index.tsv), for the menu: its id (also its file's name), the name shown, and that name in
// lower case for a filter box.
using Entry = cod3::camo::IndexEntry;

// The camos the setup tool imported, as one list that is never copied (and never null). Read once; Rescan() reads
// the folder again (after an import), which makes a new list, and gives files refused before another try. Any
// thread; the menu's in practice.
using CamoList = cod3::camo::CamoList;
CamoList List();
void Rescan();

// What the renderer needs to draw one gun with its camo. `color` is an ngl_vk texture number.
struct Layer {
  uint32_t color = 0;
  float mean[3] = {0.5f, 0.5f, 0.5f};  // the colour map's mean colour (the layer keeps the gun's own brightness)
  float scale = 1.0f;                  // pattern repeats per unit of the gun's texture coordinates
  float offset[2] = {0.0f, 0.0f};      // the crawl, in pattern widths, by real time (the same at any frame rate)
  float strength = 1.0f;               // 0..1, cod3_camo_strength
};

// The drawing thread, once a frame before the first gun draw: takes the frame's copy of the settings, moves the
// moving camos on by the real time since the last frame, and loads what the last frame's guns wore.
void BeginFrame();

// The layer for the gun `weapon` (as its textures name it, e.g. "springfield" from w_springfield_c) held by
// split-screen player `player` (1-4; 1 outside split screen), or false: draw the gun as the game does. A camo is
// loaded the first time a gun wears it, so the first frames after a choice have no layer yet. Only after BeginFrame,
// on the same thread.
bool LayerFor(int player, std::string_view weapon, Layer* out);

// After ngl_vk_forget (a new level): every texture number here is gone; camos are loaded again when worn.
void Forget();

// The menu: the choice for one player and gun ("*" = all guns; "" = none), kept in cod3_camo_choices.
std::string Choice(int player, std::string_view weapon);
void SetChoice(int player, std::string_view weapon, std::string_view camo_id);

// The menu's thread: the guns drawn in first person this session (their game names), for the per-gun rows.
std::vector<std::string> GunsSeen();

// For the menu and the log, as they stood at the start of the last frame.
struct Counts {
  uint32_t refused = 0;      // files refused this session
  uint32_t made = 0;         // camos loaded this session
  uint32_t waiting = 0;      // being read, or waiting to become textures
  uint32_t given_back = 0;   // camos unloaded again because no gun wore them and the cache was full
  uint64_t loaded_bytes = 0; // video memory the loaded camos take now
};
Counts GetCounts();

// The folder the camos are read from (data/cod3/camos under the game's folder); the gloves' arms sit beside it
// (data/cod3/arms). Any thread.
std::filesystem::path Folder();

// For the gloves (ngl_gloves.h), which share these with the camos. All on the drawing thread, after BeginFrame.
//
// The gun last drawn in this player's hands, as its choices name it ("" before the first one). Where a picture draws
// the arms before the gun, a gun just switched to counts from the next picture on.
const std::string& GunInHand(int player);
// The real time from the frame before to this one, as BeginFrame measured it.
double SecondsOfThisFrame();
// How pictures are loaded and moved, by the camo settings.
cod3::camo::StoreSettings StoreSettingsNow();

}  // namespace cod3::ngl_camo
