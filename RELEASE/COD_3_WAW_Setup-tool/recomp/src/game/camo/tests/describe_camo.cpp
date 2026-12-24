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
#include "game/camo/picture_preparer.h"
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
    const std::vector<const StoredMap*> frames = ColourFrames(file);
    const StoredMap& first = *frames.front();
    char text[512];
    std::snprintf(text, sizeof text,
                  "version %u; %s; %u x %u %s, %zu levels stored; crawl %g %g; scale %g; mean %.4f %.4f %.4f (%s); "
                  "mean of its pixels %s; %zu other maps",
                  file.version(), FramesText(file).c_str(), first.width, first.height, NameOf(first.format),
                  first.levels.size(), double(file.crawl_u()), double(file.crawl_v()), double(file.scale()),
                  double(prepared.mean.red), double(prepared.mean.green), double(prepared.mean.blue),
                  file.stored_mean() ? "carried by the file" : "worked out by the game", MeanOfPixels(frames).c_str(),
                  file.maps().size() - frames.size());
    *line = text;
    return true;
  }

 private:
  static std::vector<const StoredMap*> ColourFrames(const CamoFile& file) {
    std::vector<const StoredMap*> frames;
    for (const StoredMap& map : file.maps())
      if (map.kind == MapKind::Colour) frames.push_back(&map);
    return frames;
  }

  static std::string FramesText(const CamoFile& file) {
    if (file.frame_count() == 0) return "a still picture";
    char text[64];
    std::snprintf(text, sizeof text, "%u frames at %g a second", file.frame_count(), double(file.frames_per_second()));
    return text;
  }

  // The full count over every frame: what the game would work out if the file did not carry its mean.
  static std::string MeanOfPixels(const std::vector<const StoredMap*>& frames) {
    double red = 0, green = 0, blue = 0;
    for (const StoredMap* frame : frames) {
      const MeanColour mean = PicturePreparer::MeanOf(*frame);
      red += mean.red, green += mean.green, blue += mean.blue;
    }
    char text[64];
    const double count = double(frames.size());
    std::snprintf(text, sizeof text, "%.4f %.4f %.4f", red / count, green / count, blue / count);
    return text;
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
