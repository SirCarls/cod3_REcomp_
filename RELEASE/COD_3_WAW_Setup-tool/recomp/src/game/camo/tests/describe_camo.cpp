// Says what the game makes of .c3camo files, one line for each: what the file holds, or why the game refuses it.
//
//   describe_camo <file.c3camo>...
//
// It runs the game's own file reader and loader (CamoFile, CamoLoader), so "the game takes this file" is checked by
// the very code the game runs. The setup tool's converter is checked with it: files written by the Python writer
// must come out here with the numbers the converter meant. Ends with code 1 when any file is refused.
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

#include "game/camo/camo_file.h"
#include "game/camo/camo_limits.h"
#include "game/camo/camo_loader.h"
#include "game/camo/pixel_format.h"

namespace cod3::camo::tests {
namespace {

class CamoDescriber {
 public:
  // One line about the file. False when the game would not use it.
  bool Describe(const std::filesystem::path& path, std::string* line) const {
    std::vector<uint8_t> bytes;
    std::string why;
    PreparedCamo prepared;
    CamoFile file;
    const CamoLoader loader{PrepareRules{}};
    if (!CamoLoader::ReadWholeFile(path, CamoLimits::kLargestFileBytes, &bytes, &why) || !file.Parse(bytes, &why) ||
        !loader.LoadBytes(bytes, &prepared, &why)) {
      *line = "REFUSED: " + why;
      return false;
    }
    const CamoSpeeds& speeds = file.speeds();
    char text[160];
    std::snprintf(text, sizeof text, "version %u; %s; crawl %g %g; scale %g", file.version(), FramesText(file).c_str(),
                  double(speeds.pattern.u), double(speeds.pattern.v), double(file.scale()));
    *line = text + MapsText(file);
    if (file.HasMap(MapKind::Glow)) {
      std::snprintf(text, sizeof text, "; the glow's copies crawl %g %g and %g %g", double(speeds.glow_first.u),
                    double(speeds.glow_first.v), double(speeds.glow_second.u), double(speeds.glow_second.v));
      *line += text;
    }
    return true;
  }

 private:
  static std::string FramesText(const CamoFile& file) {
    if (file.frame_count() == 0) return "a still picture";
    char text[64];
    std::snprintf(text, sizeof text, "%u frames at %g a second", file.frame_count(),
                  double(file.speeds().frames_per_second));
    return text;
  }

  // Every map as it is stored; of a flip book's frames, which are all alike, the first.
  static std::string MapsText(const CamoFile& file) {
    std::string all;
    for (const StoredMap& map : file.maps()) {
      if (map.frame != 0) continue;
      char text[120];
      std::snprintf(text, sizeof text, "; %s %u x %u %s, %zu levels stored", NameOf(map.kind), map.width, map.height,
                    NameOf(map.format), map.levels.size());
      all += text;
    }
    return all;
  }
};

}  // namespace
}  // namespace cod3::camo::tests

int main(int argument_count, char** arguments) {
  if (argument_count < 2) {
    std::fprintf(stderr, "use: describe_camo <file.c3camo>...\n");
    return 2;
  }
  bool all_taken = true;
  for (int index = 1; index < argument_count; ++index) {
    const std::filesystem::path path(arguments[index]);
    std::string line;
    all_taken = cod3::camo::tests::CamoDescriber().Describe(path, &line) && all_taken;
    std::printf("%s: %s\n", path.filename().string().c_str(), line.c_str());
  }
  return all_taken ? 0 : 1;
}
