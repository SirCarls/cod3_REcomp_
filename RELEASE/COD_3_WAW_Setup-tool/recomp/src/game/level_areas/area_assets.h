// cod3 - what one area of a level brought along: its models, meshes and destruction data.
//
// For each kind of asset the game keeps books: a list for every area with all the assets loaded from it. The game
// itself looks assets up in these lists, by name.
#pragma once

#include <cstdint>
#include <unordered_set>

namespace cod3::level_areas {

// Says whether an asset was loaded with one area of the level, from the game's own books.
class AreaAssets {
 public:
  AreaAssets(uint32_t area, uint8_t* base);

  // Whether this model can't be drawn without the area: the model itself, or the mesh of one of its detail levels,
  // was loaded with it.
  bool GiveModel(uint32_t model) const;

  // Whether the model itself was loaded with the area, wherever its meshes came from.
  bool ListsModel(uint32_t model) const { return models_.contains(model); }

  // Whether these data (how a thing breaks) were loaded with the area.
  bool GiveDestruction(uint32_t destruction) const;

 private:
  static std::unordered_set<uint32_t> Listed(uint32_t books, uint32_t area, uint8_t* base);

  uint8_t* base_;  // the game's memory
  std::unordered_set<uint32_t> models_;
  std::unordered_set<uint32_t> meshes_;
  std::unordered_set<uint32_t> destructions_;
};

}  // namespace cod3::level_areas
