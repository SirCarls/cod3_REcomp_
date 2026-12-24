// Where the camo files are: <game folder>/data/cod3/camos. The game folder is the one that holds the game's own
// files (assets/default.xex), found from where the program is, so it works from an AppImage, a build folder or an
// installed copy.
#pragma once

#include <filesystem>

namespace cod3::camo {

class CamoFolder {
 public:
  static std::filesystem::path Find();

 private:
  static std::filesystem::path ProgramPath(std::error_code* error);
};

}  // namespace cod3::camo
