// Reads one .c3camo file and prepares everything in it for the GPU. No thread and no renderer here: bytes in,
// pictures out, so it can be tested on its own. The reading thread calls it.
#pragma once

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

#include "game/camo/camo_file.h"
#include "game/camo/camo_maps.h"
#include "game/camo/camo_speeds.h"
#include "game/camo/gpu_picture.h"
#include "game/camo/picture_preparer.h"

namespace cod3::camo {

// One camo ready for the drawing thread to turn into textures. A map it has not is a picture without levels.
struct PreparedCamo {
  CamoMaps<GpuPicture> maps;
  CamoSpeeds speeds;
  float scale = 1;

  uint64_t Bytes() const;
  // One line for the log: the size and form in which the renderer gets each map, the colour map first, such as
  // "2048 x 2048 as BC1 blocks, 12 levels, 2.7 MB; specular 1024 x 1024 as BC3 blocks, 11 levels, 1.3 MB".
  std::string Description() const;
};

class CamoLoader {
 public:
  explicit CamoLoader(const PrepareRules& rules) : rules_(rules) {}

  // False, with one short sentence in `why`, when the file can't be used.
  bool LoadFile(const std::filesystem::path& path, PreparedCamo* camo, std::string* why) const;
  bool LoadBytes(std::span<const uint8_t> file, PreparedCamo* camo, std::string* why) const;

  // The whole file in memory, after the checks that don't need its contents: a plain file of at most `most_bytes`.
  static bool ReadWholeFile(const std::filesystem::path& path, uint64_t most_bytes, std::vector<uint8_t>* bytes,
                            std::string* why);

 private:
  const PrepareRules rules_;
};

}  // namespace cod3::camo
