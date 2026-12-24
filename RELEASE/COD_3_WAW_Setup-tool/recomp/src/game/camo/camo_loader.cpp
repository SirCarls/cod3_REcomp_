#include "game/camo/camo_loader.h"

#include <cstdio>
#include <fstream>

#include "game/camo/camo_limits.h"

namespace cod3::camo {

uint64_t PreparedCamo::Bytes() const {
  uint64_t total = 0;
  for (const GpuPicture& frame : colour_frames) total += frame.Bytes();
  return total;
}

std::string PreparedCamo::Description() const {
  if (colour_frames.empty()) return "no picture";
  const GpuPicture& first = colour_frames.front();
  char megabytes[32];
  std::snprintf(megabytes, sizeof megabytes, "%.1f MB", double(Bytes()) / (1024.0 * 1024.0));
  std::string text = std::to_string(first.width) + " x " + std::to_string(first.height) + " as ";
  text += first.blocks ? std::string(NameOf(first.format)) + " blocks" : std::string("plain pixels");
  text += ", " + std::to_string(first.levels.size()) + " levels";
  if (colour_frames.size() > 1) text += ", " + std::to_string(colour_frames.size()) + " frames";
  return text + ", " + megabytes;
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

// A file that carries its mean is believed; an older file's mean is worked out from its stored pixels.
MeanColour CamoLoader::MeanOfColourMaps(const CamoFile& file) {
  if (file.stored_mean()) return *file.stored_mean();
  for (const StoredMap& map : file.maps())
    if (map.kind == MapKind::Colour) return PicturePreparer::MeanOf(map);
  return {};
}

bool CamoLoader::LoadBytes(std::span<const uint8_t> bytes, PreparedCamo* camo, std::string* why) const {
  *camo = PreparedCamo();
  CamoFile file;
  if (!file.Parse(bytes, why)) return false;

  bool has_colour = false;
  for (const StoredMap& map : file.maps()) has_colour = has_colour || map.kind == MapKind::Colour;
  if (!has_colour) return *why = "it has no colour map", false;
  camo->mean = MeanOfColourMaps(file);
  if (use_ == PictureUse::GunPattern && camo->mean.Brightest() < ColourLimits::kDarkestMean)
    return *why = "its colour map is black", false;

  const PicturePreparer preparer(rules_);
  for (const StoredMap& map : file.maps()) {
    if (map.kind != MapKind::Colour) continue;
    GpuPicture picture = preparer.Prepare(map);
    if (picture.levels.empty()) return *why = "its colour map has no pixels", false;
    camo->colour_frames.push_back(std::move(picture));
  }
  camo->crawl_u = file.crawl_u(), camo->crawl_v = file.crawl_v(), camo->scale = file.scale();
  camo->frames_per_second = file.frames_per_second();
  return true;
}

}  // namespace cod3::camo
