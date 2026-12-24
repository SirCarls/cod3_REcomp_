// Reads one .c3camo file and prepares everything in it for the GPU. No thread and no renderer here: bytes in,
// pictures out, so it can be tested on its own. The reading thread calls it.
#pragma once

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

#include "game/camo/camo_file.h"
#include "game/camo/gpu_picture.h"
#include "game/camo/picture_preparer.h"

namespace cod3::camo {

// One camo ready for the drawing thread to turn into textures. Only the colour map is here: the renderer's camo pass
// draws the pattern's colour over the gun and nothing else, so a file's specular and environment maps are checked
// with the rest of the file but not loaded.
struct PreparedCamo {
  std::vector<GpuPicture> colour_frames;   // one picture, or a flip book's frames in order
  MeanColour mean;                         // of the colour map (of all frames together for a flip book)
  float crawl_u = 0, crawl_v = 0, scale = 1;
  float frames_per_second = 0;

  uint64_t Bytes() const;
  // One line for the log: the size and form the renderer gets, e.g. "2048 x 2048 as BC1 blocks, 12 levels, 2.7 MB".
  std::string Description() const;
};

// What a file's picture is for. The camo layer is weighed by the pattern's mean colour, so a camo's picture may not
// be black. A glove's picture is drawn as it is and may be as dark as it likes.
enum class PictureUse { GunPattern, GlovePicture };

class CamoLoader {
 public:
  explicit CamoLoader(const PrepareRules& rules, PictureUse use = PictureUse::GunPattern) : rules_(rules), use_(use) {}

  // False, with one short sentence in `why`, when the file can't be used.
  bool LoadFile(const std::filesystem::path& path, PreparedCamo* camo, std::string* why) const;
  bool LoadBytes(std::span<const uint8_t> file, PreparedCamo* camo, std::string* why) const;

  // The whole file in memory, after the checks that don't need its contents: a plain file of at most `most_bytes`.
  static bool ReadWholeFile(const std::filesystem::path& path, uint64_t most_bytes, std::vector<uint8_t>* bytes,
                            std::string* why);

 private:
  static MeanColour MeanOfColourMaps(const CamoFile& file);
  const PrepareRules rules_;
  const PictureUse use_;
};

}  // namespace cod3::camo
