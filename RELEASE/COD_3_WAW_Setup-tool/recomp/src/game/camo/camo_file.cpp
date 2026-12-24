#include "game/camo/camo_file.h"

#include <cmath>
#include <cstring>

#include "game/camo/camo_limits.h"
#include "game/camo/checksum.h"

namespace cod3::camo {
namespace {

constexpr size_t kHeaderBytes = 64, kRowBytes = 32;
constexpr uint32_t kNewestVersion = 3;

uint32_t ReadU32(const uint8_t* at) {
  return uint32_t(at[0]) | uint32_t(at[1]) << 8 | uint32_t(at[2]) << 16 | uint32_t(at[3]) << 24;
}

float ReadF32(const uint8_t* at) {
  const uint32_t bits = ReadU32(at);
  float value;
  std::memcpy(&value, &bits, 4);
  return value;
}

bool Refuse(std::string* why, const char* reason) {
  if (why) *why = reason;
  return false;
}

}  // namespace

bool CamoFile::Parse(std::span<const uint8_t> file, std::string* why) {
  *this = CamoFile();
  if (!ParseHeader(file, why) || !ParseRows(file, why) || !CheckFrames(why)) {
    maps_.clear();
    return false;
  }
  const size_t data_start = kHeaderBytes + kRowBytes * row_count_;
  if (Checksum::Crc32(file.data() + data_start, data_bytes_) != data_checksum_) {
    maps_.clear();
    return Refuse(why, "its data checksum is wrong");
  }
  return true;
}

bool CamoFile::ParseHeader(std::span<const uint8_t> file, std::string* why) {
  const uint8_t* head = file.data();
  if (file.size() < kHeaderBytes || std::memcmp(head, "C3CAMO1\0", 8) != 0) return Refuse(why, "not a camo file");
  version_ = ReadU32(head + 8);
  const uint32_t header_bytes = ReadU32(head + 12), flags = ReadU32(head + 20);
  row_count_ = ReadU32(head + 16);
  if (version_ > kNewestVersion && header_bytes == kHeaderBytes) return Refuse(why, "a newer camo format");
  if (version_ < 1 || version_ > kNewestVersion || header_bytes != kHeaderBytes || flags != 0)
    return Refuse(why, "a camo file of another version");

  crawl_u_ = ReadF32(head + 24);
  crawl_v_ = ReadF32(head + 28);
  scale_ = ReadF32(head + 32);
  data_bytes_ = ReadU32(head + 40);
  data_checksum_ = ReadU32(head + 44);
  const uint32_t frames = ReadU32(head + 48), mean_low = ReadU32(head + 52), mean_high = ReadU32(head + 56);
  if (version_ < 3) {
    if (frames || mean_low || mean_high) return Refuse(why, "a camo file of another version");
  } else {
    frame_count_ = frames;
    frames_per_second_ = ReadF32(head + 36);
    if (mean_high >> 16) return Refuse(why, "a camo file of another version");
    stored_mean_ = MeanColour{float(mean_low & 0xFFFF) / 65535.0f, float(mean_low >> 16) / 65535.0f,
                              float(mean_high & 0xFFFF) / 65535.0f};
  }

  const uint32_t most_rows = 2 + (frame_count_ ? frame_count_ : 1);
  if (frame_count_ == 1 || frame_count_ > CamoLimits::OfVersion(version_).most_frames)
    return Refuse(why, "a wrong number of frames");
  if (row_count_ < 1 || row_count_ > most_rows) return Refuse(why, "a wrong map count");
  const uint64_t table_end = kHeaderBytes + uint64_t(kRowBytes) * row_count_;
  if (file.size() < table_end) return Refuse(why, "cut off in its table");
  uint32_t checksum = Checksum::Crc32(head, 60);
  checksum = Checksum::Crc32(head + kHeaderBytes, size_t(table_end - kHeaderBytes), checksum);
  if (checksum != ReadU32(head + 60)) return Refuse(why, "its header checksum is wrong");
  if (file.size() - table_end != data_bytes_) return Refuse(why, "its size doesn't match its header");

  if (!std::isfinite(crawl_u_) || !std::isfinite(crawl_v_) || !std::isfinite(scale_) ||
      !std::isfinite(frames_per_second_))
    return Refuse(why, "a motion setting isn't a number");
  if (std::fabs(crawl_u_) > MotionLimits::kFastestCrawl || std::fabs(crawl_v_) > MotionLimits::kFastestCrawl)
    return Refuse(why, "a crawl speed over the limit");
  if (!(scale_ >= MotionLimits::kSmallestScale && scale_ <= MotionLimits::kLargestScale))
    return Refuse(why, "a scale out of range");
  const bool frame_speed_fits = frame_count_ ? (frames_per_second_ >= MotionLimits::kSlowestFrames &&
                                                frames_per_second_ <= MotionLimits::kFastestFrames)
                                             : frames_per_second_ == 0.0f;
  if (!frame_speed_fits) return Refuse(why, "a frame speed out of range");
  return true;
}

bool CamoFile::ParseRows(std::span<const uint8_t> file, std::string* why) {
  const CamoLimits limits = CamoLimits::OfVersion(version_);
  const uint8_t* table = file.data() + kHeaderBytes;
  const uint8_t* data = table + kRowBytes * row_count_;
  uint64_t expected_offset = 0;
  for (uint32_t row = 0; row < row_count_; ++row) {
    const uint8_t* at = table + kRowBytes * row;
    const uint32_t kind = ReadU32(at), format = ReadU32(at + 4), width = ReadU32(at + 8), height = ReadU32(at + 12);
    const uint32_t levels = ReadU32(at + 16), offset = ReadU32(at + 20), bytes = ReadU32(at + 24);
    const uint32_t frame = ReadU32(at + 28);
    const bool known = kind >= uint32_t(MapKind::Colour) && kind <= uint32_t(MapKind::Environment) &&
                       format >= uint32_t(PixelFormat::Rgba8) && format <= uint32_t(PixelFormat::Bc7);
    if (!known || (format == uint32_t(PixelFormat::Bc7) && version_ < 2))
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
    const uint64_t capped_bytes = version_ >= 3 ? chain_bytes : LevelMath::BytesOfLevel(map.format, width, height);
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

// Each kind once; in a flip book the colour maps are its frames, numbered 0 and up in the file's order and all alike.
bool CamoFile::CheckFrames(std::string* why) const {
  uint32_t colour_maps = 0, specular_maps = 0, environment_maps = 0;
  const StoredMap* first_frame = nullptr;
  for (const StoredMap& map : maps_) {
    if (map.kind != MapKind::Colour) {
      if (map.frame != 0) return Refuse(why, "a frame number on a map that has none");
      ++(map.kind == MapKind::Specular ? specular_maps : environment_maps);
      continue;
    }
    if (map.frame != (frame_count_ ? colour_maps : 0)) return Refuse(why, "its frames are out of order");
    if (!first_frame) first_frame = &map;
    if (map.format != first_frame->format || map.width != first_frame->width ||
        map.height != first_frame->height || map.levels.size() != first_frame->levels.size())
      return Refuse(why, "its frames are not all alike");
    ++colour_maps;
  }
  if (specular_maps > 1 || environment_maps > 1) return Refuse(why, "a map of an unknown kind or format");
  if (frame_count_ ? colour_maps != frame_count_ : colour_maps > 1)
    return Refuse(why, frame_count_ ? "a wrong number of frames" : "a map of an unknown kind or format");
  return true;
}

}  // namespace cod3::camo
