// Builds .c3camo files in memory for the tests, laid out the way the setup tool writes them, and made-up pictures to
// put in them.
#pragma once

#include <cstdint>
#include <vector>

#include "game/camo/camo_file.h"
#include "game/camo/camo_speeds.h"
#include "game/camo/pixel_format.h"

namespace cod3::camo::tests {

// One map of a test file: its levels as the file stores them, largest first.
struct TestMap {
  MapKind kind = MapKind::Colour;
  PixelFormat format = PixelFormat::Rgba8;
  uint32_t width = 0, height = 0, frame = 0;
  std::vector<std::vector<uint8_t>> levels;
};

class TestPictures {
 public:
  // RGBA8 pixels of a smooth pattern (so block formats hold it well); `seed` picks its colours.
  static std::vector<uint8_t> Pattern(uint32_t width, uint32_t height, uint32_t seed);
  static std::vector<uint8_t> Flat(uint32_t width, uint32_t height, uint8_t red, uint8_t green, uint8_t blue);
  // The pattern as a map with `level_count` levels (each half the one before), stored in `format`.
  static TestMap Map(MapKind kind, PixelFormat format, uint32_t width, uint32_t height, uint32_t level_count,
                     uint32_t seed);
  // The same from pixels given.
  static TestMap MapOf(MapKind kind, PixelFormat format, std::vector<uint8_t> rgba, uint32_t width, uint32_t height,
                       uint32_t level_count);
};

class CamoFileBuilder {
 public:
  uint32_t version = 1;
  CamoSpeeds speeds;                // the frames' from version 3 on, the glow's from version 4 on
  float scale = 1;
  uint32_t frame_count = 0;         // from version 3 on: 0, or the flip book's frames
  std::vector<TestMap> maps;

  // The file's bytes, with both checksums right.
  std::vector<uint8_t> Bytes() const;

  // Where the header's fields and a table row's fields are, for tests that change one by hand.
  struct Field {
    static constexpr size_t kVersion = 8, kHeaderBytes = 12, kRowCount = 16, kFlags = 20, kCrawlU = 24, kCrawlV = 28,
                            kScale = 32, kFramesPerSecond = 36, kDataBytes = 40, kDataChecksum = 44, kFrameCount = 48,
                            kMeanRedGreen = 52, kMeanBlue = 56, kHeaderChecksum = 60;
    // Version 4 only.
    static constexpr size_t kGlowFirstU = 64, kGlowFirstV = 68, kGlowSecondU = 72, kGlowSecondV = 76;
  };
  struct RowField {
    static constexpr size_t kKind = 0, kFormat = 4, kWidth = 8, kHeight = 12, kLevels = 16, kOffset = 20, kBytes = 24,
                            kFrame = 28, kRowBytes = 32;
  };
  // Where a row of the table starts; the row after the last is where the data starts.
  static size_t RowAt(const std::vector<uint8_t>& file, size_t row);
  static void PutU32(std::vector<uint8_t>* file, size_t at, uint32_t value);
  static void PutF32(std::vector<uint8_t>* file, size_t at, float value);
  static uint32_t GetU32(const std::vector<uint8_t>& file, size_t at);
  // After a test changed bytes by hand: the checksums are made right again, so only the changed rule can refuse.
  static void SealHeader(std::vector<uint8_t>* file);
  static void SealData(std::vector<uint8_t>* file);
};

}  // namespace cod3::camo::tests
