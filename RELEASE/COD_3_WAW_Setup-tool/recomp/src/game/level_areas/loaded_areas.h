// cod3 - the areas of a level that are in memory now.
//
// A big level is stored in areas (Saint-Lo has zn01 to zn15) that the game loads and unloads around the player.
#pragma once

#include <cstdint>
#include <string>

namespace cod3::level_areas {

// Which areas of the level are loaded, from the records of the game's own loader. An area is named by its number.
class LoadedAreas {
 public:
  static constexpr uint32_t kMost = 99;

  explicit LoadedAreas(uint8_t* base) : base_(base) {}

  // The area with what the whole level needs. It is loaded as long as the level is.
  uint32_t LevelsOwn() const;

  // Whether the area is loaded and the game isn't about to unload it.
  bool Stays(uint32_t area) const;

  // "zn03", for the log.
  std::string Name(uint32_t area) const;

 private:
  uint32_t Record(uint32_t area) const;

  uint8_t* base_;  // the game's memory
};

}  // namespace cod3::level_areas
