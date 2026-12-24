// Everything the game's camos need, as one object: which camo each gun wears, the camos loaded as textures, the
// list for the menu and the guns seen so far. The game owns one and calls it from two places: where it draws
// (BeginFrame, GunInHand, LayerFor, Forget) and from the F2 menu's thread (the rest). Several threads may draw one
// picture: they take turns here (the game's RendererTurn), and the answers don't depend on who comes first.
//
// This class reads no setting and no clock itself: the caller hands both in, so the tests can drive it with any
// settings at any frame rate.
#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "game/camo/camo_choices.h"
#include "game/camo/camo_index.h"
#include "game/camo/camo_layer.h"
#include "game/camo/camo_store.h"
#include "game/camo/seen_guns.h"
#include "game/camo/texture_maker.h"
#include "game/camo/wear_log.h"

namespace cod3::camo {

// The player's camo settings, as they stand at the start of a frame.
struct CamoSettings {
  bool on = true;              // off: every gun exactly as the game draws it
  std::string choices_text;    // which camo each player's guns wear (CamoChoices' text form)
  float strength = 1.0f;       // how strongly the camo covers the gun, 0 to 1
  StoreSettings store;
};

class CamoSystem {
 public:
  CamoSystem(TextureMaker* maker, std::filesystem::path folder, CamoStore::Log log);

  // The drawing thread, once a frame before the first gun is drawn. `seconds_since_last_frame` is real time.
  void BeginFrame(const CamoSettings& settings, double seconds_since_last_frame);
  // The drawing thread: the layer for the gun `weapon` held by split-screen player `player` (1 to 4). False: draw
  // the gun as the game does (no choice, switched off, or the camo is not loaded yet).
  bool LayerFor(int player, std::string_view weapon, CamoLayer* layer);
  // The drawing threads: the gun in this player's hands in the last picture that showed one ("" before the first),
  // whether or not it wears a camo. The gloves can be chosen for each gun, too. The same answer all through a picture;
  // when a gun's parts go by several names it is the first by alphabet, whatever order they are drawn in.
  const std::string& GunInHand(int player) const { return guns_in_hand_[IsPlayer(player) ? size_t(player - 1) : 0]; }
  // The drawing thread: the renderer forgot every texture (a new level).
  void Forget() { store_.Forget(); }

  // The menu's thread.
  CamoList List() { return index_.Entries(folder_); }
  void Rescan();
  std::vector<std::string> GunsSeen() { return seen_guns_.Names(); }
  StoreCounts counts() { return store_.counts(); }
  const std::filesystem::path& folder() const { return folder_; }

 private:
  static constexpr int kMostPlayers = GunChoices::kMostPlayers;
  static constexpr size_t kLongestWeaponName = 64;
  static bool IsPlayer(int player) { return player >= 1 && player <= kMostPlayers; }
  void SettleGunsInHand();

  const std::filesystem::path folder_;
  CamoIndex index_;
  SeenGuns seen_guns_;
  CamoStore::Log log_;
  WearLog wear_log_;
  CamoStore store_;
  std::array<std::string, kMostPlayers> guns_in_hand_;           // the last picture's
  std::array<std::string, kMostPlayers> guns_of_this_picture_;   // as far as they are drawn; "": none yet
  // The frame's copy of the settings, taken in BeginFrame: a choice never changes in the middle of a frame.
  bool on_ = false;
  float strength_ = 1.0f;
  std::string choices_text_;
  CamoChoices choices_;
};

}  // namespace cod3::camo
