#include "game/camo/camo_file.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <set>
#include <utility>

#include "game/camo/camo_limits.h"
#include "game/camo/checksum.h"

namespace cod3::camo {
namespace {

constexpr size_t kFirstHeaderBytes = 64, kGlowSpeedBytes = 16, kRowBytes = 32;
constexpr size_t kChecksumPlace = 60;   // the header's checksum covers what is before it and after it, up to the data
constexpr uint32_t kBc7Version = 2, kFlipBookVersion = 3, kGlowVersion = 4, kNewestVersion = kGlowVersion;

uint32_t ReadU32(const uint8_t* at) {
  return uint32_t(at[0]) | uint32_t(at[1]) << 8 | uint32_t(at[2]) << 16 | uint32_t(at[3]) << 24;
}

float ReadF32(const uint8_t* at) {
  const uint32_t bits = ReadU32(at);
  float value;
  std::memcpy(&value, &bits, 4);
  return value;
}

Crawl ReadCrawl(const uint8_t* at) { return {ReadF32(at), ReadF32(at + 4)}; }

bool Refuse(std::string* why, const char* reason) {
  if (why) *why = reason;
  return false;
}

}  // namespace

bool CamoFile::Parse(std::span<const uint8_t> file, std::string* why) {
  *this = CamoFile();
  bool usable = ParseHeader(file, why) && CheckMotion(why) && ParseRows(file, why) && CheckMapsTogether(why);
  if (usable && Checksum::Crc32(file.data() + DataStart(), data_bytes_) != data_checksum_)
    usable = Refuse(why, "its data checksum is wrong");
  if (!usable) maps_.clear();
  return usable;
}

bool CamoFile::HasMap(MapKind kind) const {
  return std::any_of(maps_.begin(), maps_.end(), [kind](const StoredMap& map) { return map.kind == kind; });
}

size_t CamoFile::HeaderBytes() const {
  return version_ >= kGlowVersion ? kFirstHeaderBytes + kGlowSpeedBytes : kFirstHeaderBytes;
}

size_t CamoFile::DataStart() const { return HeaderBytes() + kRowBytes * row_count_; }

// The colour map (every frame of a flip book), the specular and environment maps, and a version 4 file's glow.
uint32_t CamoFile::MostRows() const {
  return std::max(1u, frame_count_) + (version_ >= kGlowVersion ? 3 : 2);
}

bool CamoFile::ParseHeader(std::span<const uint8_t> file, std::string* why) {
  const uint8_t* head = file.data();
  if (file.size() < kFirstHeaderBytes || std::memcmp(head, "C3CAMO1\0", 8) != 0)
    return Refuse(why, "not a camo file");
  version_ = ReadU32(head + 8);
  const uint32_t header_bytes = ReadU32(head + 12), flags = ReadU32(head + 20);
  row_count_ = ReadU32(head + 16);
  if (version_ > kNewestVersion) return Refuse(why, "a newer camo format");
  if (version_ < 1 || header_bytes != HeaderBytes() || flags != 0)
    return Refuse(why, "a camo file of another version");

  speeds_.pattern = ReadCrawl(head + 24);
  scale_ = ReadF32(head + 32);
  data_bytes_ = ReadU32(head + 40);
  data_checksum_ = ReadU32(head + 44);
  const uint32_t frames = ReadU32(head + 48), mean_low = ReadU32(head + 52), mean_high = ReadU32(head + 56);
  if (version_ < kFlipBookVersion) {
    if (frames || mean_low || mean_high) return Refuse(why, "a camo file of another version");
  } else {
    if (mean_high >> 16) return Refuse(why, "a camo file of another version");
    frame_count_ = frames;
    speeds_.frames_per_second = ReadF32(head + 36);
  }
  if (frame_count_ == 1 || frame_count_ > CamoLimits::OfVersion(version_).most_frames)
    return Refuse(why, "a wrong number of frames");
  if (row_count_ < 1 || row_count_ > MostRows()) return Refuse(why, "a wrong map count");

  if (file.size() < DataStart()) return Refuse(why, "cut off in its table");
  uint32_t checksum = Checksum::Crc32(head, kChecksumPlace);
  checksum = Checksum::Crc32(head + kFirstHeaderBytes, DataStart() - kFirstHeaderBytes, checksum);
  if (checksum != ReadU32(head + kChecksumPlace)) return Refuse(why, "its header checksum is wrong");
  if (file.size() - DataStart() != data_bytes_) return Refuse(why, "its size doesn't match its header");
  if (version_ >= kGlowVersion) {
    speeds_.glow_first = ReadCrawl(head + kFirstHeaderBytes);
    speeds_.glow_second = ReadCrawl(head + kFirstHeaderBytes + 8);
  }
  return true;
}

// Every number that moves or stretches the pattern is a number, and within its limits.
bool CamoFile::CheckMotion(std::string* why) const {
  bool all_numbers = std::isfinite(scale_) && std::isfinite(speeds_.frames_per_second);
  bool slow_enough = true;
  for (const Crawl& crawl : {speeds_.pattern, speeds_.glow_first, speeds_.glow_second}) {
    all_numbers = all_numbers && std::isfinite(crawl.u) && std::isfinite(crawl.v);
    slow_enough = slow_enough && std::fabs(crawl.u) <= MotionLimits::kFastestCrawl &&
                  std::fabs(crawl.v) <= MotionLimits::kFastestCrawl;
  }
  if (!all_numbers) return Refuse(why, "a motion setting isn't a number");
  if (!slow_enough) return Refuse(why, "a crawl speed over the limit");
  if (!(scale_ >= MotionLimits::kSmallestScale && scale_ <= MotionLimits::kLargestScale))
    return Refuse(why, "a scale out of range");
  const float frames_per_second = speeds_.frames_per_second;
  const bool frame_speed_fits = frame_count_ ? (frames_per_second >= MotionLimits::kSlowestFrames &&
                                                frames_per_second <= MotionLimits::kFastestFrames)
                                             : frames_per_second == 0.0f;
  return frame_speed_fits || Refuse(why, "a frame speed out of range");
}

bool CamoFile::ParseRows(std::span<const uint8_t> file, std::string* why) {
  const CamoLimits limits = CamoLimits::OfVersion(version_);
  const MapKind last_kind = version_ >= kGlowVersion ? MapKind::Glow : MapKind::Environment;
  const uint8_t* table = file.data() + HeaderBytes();
  const uint8_t* data = file.data() + DataStart();
  uint64_t expected_offset = 0;
  for (uint32_t row = 0; row < row_count_; ++row) {
    const uint8_t* at = table + kRowBytes * row;
    const uint32_t kind = ReadU32(at), format = ReadU32(at + 4), width = ReadU32(at + 8), height = ReadU32(at + 12);
    const uint32_t levels = ReadU32(at + 16), offset = ReadU32(at + 20), bytes = ReadU32(at + 24);
    const uint32_t frame = ReadU32(at + 28);
    const bool known = kind >= uint32_t(MapKind::Colour) && kind <= uint32_t(last_kind) &&
                       format >= uint32_t(PixelFormat::Rgba8) && format <= uint32_t(PixelFormat::Bc7);
    if (!known || (format == uint32_t(PixelFormat::Bc7) && version_ < kBc7Version))
      return Refuse(why, "a map of an unknown kind or format");
    StoredMap map;
    map.kind = MapKind(kind), map.format = PixelFormat(format), map.width = width, map.height = height;
    map.frame = frame;
    if (width < 1 || width > limits.largest_side || height < 1 || height > limits.largest_side)
      return Refuse(why, "a map over the caps");
    if (levels < 1 || levels > std::min(limits.most_levels, LevelMath::FullChainLength(width, height)))
      return Refuse(why, "a wrong number of levels");
    uint64_t chain_bytes = 0;
    for (uint32_t level = 0; level < levels; ++level)
      chain_bytes += LevelMath::BytesOfLevel(map.format, LevelMath::SideOfLevel(width, level),
                                             LevelMath::SideOfLevel(height, level));
    const uint64_t capped_bytes =
        version_ >= kFlipBookVersion ? chain_bytes : LevelMath::BytesOfLevel(map.format, width, height);
    if (capped_bytes > limits.largest_map_bytes) return Refuse(why, "a map over the caps");
    if (offset != expected_offset || bytes != chain_bytes || uint64_t(offset) + bytes > data_bytes_)
      return Refuse(why, "a map's place in the file is wrong");
    const uint8_t* level_start = data + offset;
    for (uint32_t level = 0; level < levels; ++level) {
      const size_t level_bytes = size_t(LevelMath::BytesOfLevel(map.format, LevelMath::SideOfLevel(width, level),
                                                               LevelMath::SideOfLevel(height, level)));
      map.levels.emplace_back(level_start, level_bytes);
      level_start += level_bytes;
    }
    expected_offset += bytes;
    maps_.push_back(std::move(map));
  }
  if (expected_offset != data_bytes_) return Refuse(why, "bytes after the last map");
  return true;
}

// Each kind once, and a glow exactly when the version has its speeds. In a flip book the colour maps are its frames,
// numbered 0 and up in the file's order and all alike.
bool CamoFile::CheckMapsTogether(std::string* why) const {
  uint32_t colour_maps = 0;
  const StoredMap* first_frame = nullptr;
  std::set<MapKind> other_kinds;
  for (const StoredMap& map : maps_) {
    if (map.kind != MapKind::Colour) {
      if (map.frame != 0) return Refuse(why, "a frame number on a map that has none");
      if (!other_kinds.insert(map.kind).second) return Refuse(why, "two maps of one kind");
      continue;
    }
    if (map.frame != (frame_count_ ? colour_maps : 0)) return Refuse(why, "its frames are out of order");
    if (!first_frame) first_frame = &map;
    if (map.format != first_frame->format || map.width != first_frame->width ||
        map.height != first_frame->height || map.levels.size() != first_frame->levels.size())
      return Refuse(why, "its frames are not all alike");
    ++colour_maps;
  }
  if (frame_count_ && colour_maps != frame_count_) return Refuse(why, "a wrong number of frames");
  if (!frame_count_ && colour_maps > 1) return Refuse(why, "two maps of one kind");
  if ((other_kinds.count(MapKind::Glow) != 0) != (version_ >= kGlowVersion))
    return Refuse(why, "a glow's picture and its speeds belong together");
  return true;
}

}  // namespace cod3::camo
