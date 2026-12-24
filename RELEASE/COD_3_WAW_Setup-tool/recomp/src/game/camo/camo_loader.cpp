#include "game/camo/camo_loader.h"

#include <cstdio>
#include <fstream>
#include <utility>

#include "game/camo/camo_limits.h"

namespace cod3::camo {
namespace {

// The size and form of one map, or of a flip book's frames, which are all alike. `bytes` is what they take together.
std::string FormOf(const GpuPicture& picture, size_t frames, uint64_t bytes) {
  char megabytes[32];
  std::snprintf(megabytes, sizeof megabytes, "%.1f MB", double(bytes) / (1024.0 * 1024.0));
  std::string text = std::to_string(picture.width) + " x " + std::to_string(picture.height) + " as ";
  text += picture.blocks ? std::string(NameOf(picture.format)) + " blocks" : std::string("plain pixels");
  text += ", " + std::to_string(picture.levels.size()) + " levels";
  if (frames > 1) text += ", " + std::to_string(frames) + " frames";
  return text + ", " + megabytes;
}

}  // namespace

uint64_t PreparedCamo::Bytes() const {
  uint64_t total = 0;
  for (size_t place = 0; place < maps.size(); ++place) total += maps.At(place).Bytes();
  return total;
}

std::string PreparedCamo::Description() const {
  const std::vector<GpuPicture>& frames = maps.colour_frames;
  if (frames.empty()) return "no picture";
  uint64_t frame_bytes = 0;
  for (const GpuPicture& frame : frames) frame_bytes += frame.Bytes();
  std::string text = FormOf(frames.front(), frames.size(), frame_bytes);
  for (const GpuPicture* map : {&maps.specular, &maps.environment, &maps.glow})
    if (!map->levels.empty()) text += std::string("; ") + NameOf(map->kind) + " " + FormOf(*map, 1, map->Bytes());
  return text;
}

bool CamoLoader::ReadWholeFile(const std::filesystem::path& path, uint64_t most_bytes, std::vector<uint8_t>* bytes,
                               std::string* why) {
  std::error_code size_error, link_error;
  const auto size = std::filesystem::file_size(path, size_error);
  if (size_error) return *why = "can't be read (" + size_error.message() + ")", false;
  if (size > most_bytes || std::filesystem::is_symlink(path, link_error))
    return *why = "too big or not a plain file", false;
  bytes->resize(static_cast<size_t>(size));
  std::ifstream file(path, std::ios::binary);
  if (!file.read(reinterpret_cast<char*>(bytes->data()), std::streamsize(bytes->size())))
    return *why = "can't be read (short)", false;
  return true;
}

bool CamoLoader::LoadFile(const std::filesystem::path& path, PreparedCamo* camo, std::string* why) const {
  std::vector<uint8_t> bytes;
  return ReadWholeFile(path, CamoLimits::kLargestFileBytes, &bytes, why) && LoadBytes(bytes, camo, why);
}

bool CamoLoader::LoadBytes(std::span<const uint8_t> bytes, PreparedCamo* camo, std::string* why) const {
  *camo = PreparedCamo();
  CamoFile file;
  if (!file.Parse(bytes, why)) return false;
  if (!file.HasMap(MapKind::Colour)) return *why = "it has no colour map", false;

  const PicturePreparer preparer(rules_);
  for (const StoredMap& map : file.maps()) {
    GpuPicture picture = preparer.Prepare(map);
    switch (map.kind) {
      case MapKind::Colour: camo->maps.colour_frames.push_back(std::move(picture)); break;
      case MapKind::Specular: camo->maps.specular = std::move(picture); break;
      case MapKind::Environment: camo->maps.environment = std::move(picture); break;
      case MapKind::Glow: camo->maps.glow = std::move(picture); break;
    }
  }
  camo->speeds = file.speeds();
  camo->scale = file.scale();
  return true;
}

}  // namespace cod3::camo
