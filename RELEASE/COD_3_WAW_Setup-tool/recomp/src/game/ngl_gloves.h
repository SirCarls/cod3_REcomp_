// The game's door to its gloves: another Call of Duty's first-person arms, sleeves and gloves alike, drawn in place
// of the game's own, and the lists and choices of the F2 menu.
//
// The setup tool turns arms from the player's own games into checked files: <game folder>/data/cod3/arms/<id>.c3arms
// with their pictures beside them (docs/CONVERTERS.md). The game reads only those. Nothing of the game is changed: the
// native renderer asks DrawInstead() at a surface of the first-person arms and, when it says so, leaves the game's
// surface out. No answer (no choice, switched off, not loaded yet, a file that can't be used) means the game's own
// arms, exactly as before. The worn arms are moved by the game's own animation, picture by picture, so they keep up
// at any frame rate.
//
// This file is only the door. The work is done by the small classes in game/gloves/ (start at gloves_system.h); this
// door hands them the settings, the frame's real time and the renderer.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "game/camo/camo_index.h"
#include "game/gloves/game_arms.h"

struct ngl_vk_mesh_draw;

namespace cod3::ngl_gloves {

// The drawing thread, once a frame after ngl_camo::BeginFrame: takes the frame's copy of the settings, moves moving
// pictures on by the same real time, and loads what the last frame's arms wore.
void BeginFrame();

// The drawing thread: whether anyone wears other arms at all. Cheap; when not, nothing else needs asking.
bool AnyoneWearsArms();

// The drawing thread, for a surface of the front scene that a skeleton moves, in the view of split-screen player
// `player` (1 to 4): true when the caller leaves the game's draw `d` out. The worn arms are then in `draws` (added at
// the first of the arms' surfaces, at most `room` draws), with `d`'s place, light, fog and part of the screen.
bool DrawInstead(int player, const gloves::GameSurface& surface, const gloves::GameArms& game,
                 const ngl_vk_mesh_draw& d, size_t room, std::vector<ngl_vk_mesh_draw>* draws);

// After ngl_vk_forget (a new level): every number here is gone; arms are loaded again when worn.
void Forget();

// The menu: the pairs of arms the setup tool imported (never null), read once; Rescan() reads the folder again.
camo::CamoList List();
void Rescan();
// The menu: the choice for one player and gun ("*" = all guns; "" = none), kept in cod3_glove_choices.
std::string Choice(int player, std::string_view weapon);
void SetChoice(int player, std::string_view weapon, std::string_view arms_id);

// For the menu, as they stood at the start of the last frame.
struct Counts {
  uint32_t refused = 0;       // arms files and pictures refused this session
  uint32_t waiting = 0;       // pictures being read, or waiting to become textures
  uint64_t loaded_bytes = 0;  // video memory the arms' pictures take now
};
Counts GetCounts();

}  // namespace cod3::ngl_gloves
