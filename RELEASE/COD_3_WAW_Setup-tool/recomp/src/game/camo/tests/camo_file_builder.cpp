#include "camo_file_builder.h"

#include <cmath>
#include <cstring>
#include <utility>

#include "game/camo/block_encoder.h"
#include "game/camo/checksum.h"
#include "game/camo/picture_preparer.h"

namespace cod3::camo::tests {
namespace {

constexpr size_t kPlainHeaderBytes = 64, kGlowHeaderBytes = 80;   // before version 4, and from it on

}  // namespace

std::vector<uint8_t> TestPictures::Pattern(uint32_t width, uint32_t height, uint32_t seed) {
  std::vector<uint8_t> rgba(size_t(width) * height * 4);
  const double phase = double(seed % 97) * 0.13;
  for (uint32_t y = 0; y < height; ++y)
    for (uint32_t x = 0; x < width; ++x) {
      const double u = double(x) / width * 6.283185307179586, v = double(y) / height * 6.283185307179586;
      uint8_t* pixel = &rgba[(size_t(y) * width + x) * 4];
      pixel[0] = uint8_t(128 + 100 * std::sin(u + phase));
      pixel[1] = uint8_t(128 + 100 * std::sin(v * 2 + phase * 2));
      pixel[2] = uint8_t(128 + 100 * std::sin(u + v + phase * 3));
      pixel[3] = 255;
    }
  return rgba;
}

std::vector<uint8_t> TestPictures::Flat(uint32_t width, uint32_t height, uint8_t red, uint8_t green, uint8_t blue) {
  std::vector<uint8_t> rgba(size_t(width) * height * 4);
  for (size_t at = 0; at < rgba.size(); at += 4) rgba[at] = red, rgba[at + 1] = green, rgba[at + 2] = blue, rgba[at + 3] = 255;
  return rgba;
}

TestMap TestPictures::MapOf(MapKind kind, PixelFormat format, std::vector<uint8_t> rgba, uint32_t width,
                            uint32_t height, uint32_t level_count) {
  TestMap map;
  map.kind = kind, map.format = format, map.width = width, map.height = height;
  for (uint32_t level = 0; level < level_count; ++level) {
    if (level) rgba = PicturePreparer::Halve(rgba, width, height, &width, &height);
    map.levels.push_back(LevelMath::IsBlocks(format) ? BlockEncoder::FromRgba(format, rgba, width, height) : rgba);
  }
  return map;
}

TestMap TestPictures::Map(MapKind kind, PixelFormat format, uint32_t width, uint32_t height, uint32_t level_count,
                          uint32_t seed) {
  return MapOf(kind, format, Pattern(width, height, seed), width, height, level_count);
}

void CamoFileBuilder::PutU32(std::vector<uint8_t>* file, size_t at, uint32_t value) {
  for (int byte = 0; byte < 4; ++byte) (*file)[at + byte] = uint8_t(value >> (8 * byte));
}

void CamoFileBuilder::PutF32(std::vector<uint8_t>* file, size_t at, float value) {
  uint32_t bits;
  std::memcpy(&bits, &value, 4);
  PutU32(file, at, bits);
}

uint32_t CamoFileBuilder::GetU32(const std::vector<uint8_t>& file, size_t at) {
  return uint32_t(file[at]) | uint32_t(file[at + 1]) << 8 | uint32_t(file[at + 2]) << 16 | uint32_t(file[at + 3]) << 24;
}

size_t CamoFileBuilder::RowAt(const std::vector<uint8_t>& file, size_t row) {
  return size_t(GetU32(file, Field::kHeaderBytes)) + RowField::kRowBytes * row;
}

// The header's checksum covers everything before the data except itself.
void CamoFileBuilder::SealHeader(std::vector<uint8_t>* file) {
  const size_t after_checksum = Field::kHeaderChecksum + 4, data_start = RowAt(*file, GetU32(*file, Field::kRowCount));
  if (data_start < after_checksum || file->size() < data_start) return;
  uint32_t checksum = Checksum::Crc32(file->data(), Field::kHeaderChecksum);
  checksum = Checksum::Crc32(file->data() + after_checksum, data_start - after_checksum, checksum);
  PutU32(file, Field::kHeaderChecksum, checksum);
}

void CamoFileBuilder::SealData(std::vector<uint8_t>* file) {
  const size_t data_start = RowAt(*file, GetU32(*file, Field::kRowCount));
  if (file->size() < data_start) return;
  PutU32(file, Field::kDataChecksum, Checksum::Crc32(file->data() + data_start, file->size() - data_start));
  SealHeader(file);
}

std::vector<uint8_t> CamoFileBuilder::Bytes() const {
  const size_t header_bytes = version >= 4 ? kGlowHeaderBytes : kPlainHeaderBytes;
  std::vector<uint8_t> file(header_bytes + RowField::kRowBytes * maps.size());
  std::memcpy(file.data(), "C3CAMO1\0", 8);
  PutU32(&file, Field::kVersion, version);
  PutU32(&file, Field::kHeaderBytes, uint32_t(header_bytes));
  PutU32(&file, Field::kRowCount, uint32_t(maps.size()));
  PutF32(&file, Field::kCrawlU, speeds.pattern.u);
  PutF32(&file, Field::kCrawlV, speeds.pattern.v);
  PutF32(&file, Field::kScale, scale);
  if (version >= 3) {
    PutF32(&file, Field::kFramesPerSecond, speeds.frames_per_second);
    PutU32(&file, Field::kFrameCount, frame_count);
    PutU32(&file, Field::kMeanRedGreen, 0x80008000u);   // the mean colour, for older builds of the game: a half each
    PutU32(&file, Field::kMeanBlue, 0x8000u);
  }
  if (version >= 4) {
    PutF32(&file, Field::kGlowFirstU, speeds.glow_first.u);
    PutF32(&file, Field::kGlowFirstV, speeds.glow_first.v);
    PutF32(&file, Field::kGlowSecondU, speeds.glow_second.u);
    PutF32(&file, Field::kGlowSecondV, speeds.glow_second.v);
  }
  uint32_t offset = 0;
  for (size_t row = 0; row < maps.size(); ++row) {
    const TestMap& map = maps[row];
    uint32_t bytes = 0;
    for (const auto& level : map.levels) {
      file.insert(file.end(), level.begin(), level.end());
      bytes += uint32_t(level.size());
    }
    const size_t at = RowAt(file, row);
    PutU32(&file, at + RowField::kKind, uint32_t(map.kind));
    PutU32(&file, at + RowField::kFormat, uint32_t(map.format));
    PutU32(&file, at + RowField::kWidth, map.width);
    PutU32(&file, at + RowField::kHeight, map.height);
    PutU32(&file, at + RowField::kLevels, uint32_t(map.levels.size()));
    PutU32(&file, at + RowField::kOffset, offset);
    PutU32(&file, at + RowField::kBytes, bytes);
    PutU32(&file, at + RowField::kFrame, map.frame);
    offset += bytes;
  }
  PutU32(&file, Field::kDataBytes, offset);
  SealData(&file);
  return file;
}

}  // namespace cod3::camo::tests
