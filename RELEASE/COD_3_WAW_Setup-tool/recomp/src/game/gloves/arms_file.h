// Reads a .c3arms file, which the setup tool writes from the player's own games
// (c3w/converters/gloves/arms_file.py; docs/formats/camos_and_arms.md has the layout as a table).
//
// The file is not trusted: its checksum, every count, every number and every name is checked, so nothing that comes
// out of here can lead outside the arms' folder, outside an array, or to a corner that is nowhere.
#pragma once

#include <cstdint>
#include <span>
#include <string>

#include "game/gloves/arms_model.h"

namespace cod3::gloves {

class ArmsFile {
 public:
  static constexpr const char* kEnding = ".c3arms";

  // The arms in a file's bytes, or false and why not, in words for the player.
  static bool Parse(std::span<const uint8_t> file, ArmsModel* arms, std::string* why);
};

}  // namespace cod3::gloves
