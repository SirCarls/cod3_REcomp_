// Says what the game's own reader makes of .c3arms files: describe_arms <file>...
//
// One line a surface and one for the whole pair, with a checksum over every number the game would use. The setup
// tool's cross-check (tests/cross_check_with_game_reader.py) compares these lines with what it wrote.
#include <cstdio>
#include <string>
#include <vector>

#include "game/camo/camo_loader.h"
#include "game/camo/checksum.h"
#include "game/gloves/arms_file.h"
#include "game/gloves/arms_limits.h"

namespace cod3::gloves::tests {
namespace {

class ArmsDescriber {
 public:
  // False when the file was refused.
  static bool Describe(const std::string& path) {
    std::vector<uint8_t> bytes;
    ArmsModel arms;
    std::string why;
    if (!camo::CamoLoader::ReadWholeFile(path, ArmsLimits::kLargestFileBytes, &bytes, &why) ||
        !ArmsFile::Parse(bytes, &arms, &why)) {
      std::printf("REFUSED %s: %s\n", path.c_str(), why.c_str());
      return false;
    }
    int joints = 0;
    for (const auto& joint : arms.joints) joints += joint.has_value();
    std::printf("arms \"%s\" joints %d surfaces %zu corners %zu\n", arms.name.c_str(), joints, arms.surfaces.size(),
                arms.CornerCount());
    for (const ArmsSurface& surface : arms.surfaces)
      std::printf("  surface corners %zu triangles %zu look %u both_sides %d numbers %08x order %08x pictures \"%s\" \"%s\" \"%s\"\n",
                  surface.corners.size(), surface.triangles.size() / 3, unsigned(surface.look), surface.both_sides,
                  NumbersOf(surface), camo::Checksum::Crc32(reinterpret_cast<const uint8_t*>(surface.triangles.data()),
                                                            surface.triangles.size() * sizeof(uint16_t)),
                  surface.colour.c_str(), surface.normal.c_str(), surface.shine.c_str());
    return true;
  }

 private:
  // A checksum over the corners as the file holds them (52 bytes each, with nothing between them).
  static uint32_t NumbersOf(const ArmsSurface& surface) {
    static_assert(sizeof(ArmsCorner) == 52, "a corner in memory is laid out as in the file");
    return camo::Checksum::Crc32(reinterpret_cast<const uint8_t*>(surface.corners.data()),
                                 surface.corners.size() * sizeof(ArmsCorner));
  }
};

}  // namespace
}  // namespace cod3::gloves::tests

int main(int count, char** words) {
  bool all_read = count > 1;
  for (int k = 1; k < count; ++k) all_read = cod3::gloves::tests::ArmsDescriber::Describe(words[k]) && all_read;
  if (count < 2) std::puts("usage: describe_arms <file.c3arms>...");
  return all_read ? 0 : 1;
}
