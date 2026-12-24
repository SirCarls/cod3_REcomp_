// The .c3camo reader: files the setup tool writes are accepted, and every rule of the format refuses a file that
// breaks it, with a sentence that says which rule.
#include <limits>
#include <string>

#include "camo_file_builder.h"
#include "game/camo/camo_file.h"
#include "test_kit.h"

namespace cod3::camo::tests {
namespace {

using Field = CamoFileBuilder::Field;
using RowField = CamoFileBuilder::RowField;

// A version 1 file with all three maps, as the old importer wrote them.
CamoFileBuilder ThreeMapFile() {
  CamoFileBuilder builder;
  builder.speeds.pattern.u = 0.25f, builder.speeds.pattern.v = -0.5f, builder.scale = 2.0f;
  builder.maps.push_back(TestPictures::Map(MapKind::Colour, PixelFormat::Bc1, 64, 32, 7, 1));
  builder.maps.push_back(TestPictures::Map(MapKind::Specular, PixelFormat::Rgba8, 16, 16, 1, 2));
  builder.maps.push_back(TestPictures::Map(MapKind::Environment, PixelFormat::Bc3, 32, 32, 3, 3));
  return builder;
}

CamoFileBuilder FlipBookFile(uint32_t frames) {
  CamoFileBuilder builder;
  builder.version = 3;
  builder.frame_count = frames, builder.speeds.frames_per_second = 12.0f;
  for (uint32_t frame = 0; frame < frames; ++frame) {
    TestMap map = TestPictures::Map(MapKind::Colour, PixelFormat::Bc1, 16, 16, 1, 10 + frame);
    map.frame = frame;
    builder.maps.push_back(std::move(map));
  }
  return builder;
}

// A version 4 file: a still colour map, its shine, and a glow whose two copies slide at speeds of their own.
CamoFileBuilder GlowingFile() {
  CamoFileBuilder builder;
  builder.version = 4;
  builder.speeds.glow_first = {0.02f, 0.12f}, builder.speeds.glow_second = {0.24f, -0.06f};
  builder.maps.push_back(TestPictures::Map(MapKind::Colour, PixelFormat::Bc3, 32, 32, 6, 20));
  builder.maps.push_back(TestPictures::Map(MapKind::Specular, PixelFormat::Bc3, 32, 32, 6, 21));
  builder.maps.push_back(TestPictures::Map(MapKind::Glow, PixelFormat::Bc1, 64, 64, 7, 22));
  return builder;
}

std::string RefusalOf(const std::vector<uint8_t>& file) {
  CamoFile parsed;
  std::string why;
  return parsed.Parse(file, &why) ? std::string("accepted") : why;
}

// The file with one header field changed and the checksums made right again.
std::string WithHeaderField(std::vector<uint8_t> file, size_t at, uint32_t value) {
  CamoFileBuilder::PutU32(&file, at, value);
  CamoFileBuilder::SealHeader(&file);
  return RefusalOf(file);
}

std::string WithHeaderFloat(std::vector<uint8_t> file, size_t at, float value) {
  CamoFileBuilder::PutF32(&file, at, value);
  CamoFileBuilder::SealHeader(&file);
  return RefusalOf(file);
}

std::string WithRowField(std::vector<uint8_t> file, size_t row, size_t field, uint32_t value) {
  CamoFileBuilder::PutU32(&file, CamoFileBuilder::RowAt(file, row) + field, value);
  CamoFileBuilder::SealHeader(&file);
  return RefusalOf(file);
}

TEST_CASE(a_version_1_file_is_read_as_written) {
  const CamoFileBuilder builder = ThreeMapFile();
  const std::vector<uint8_t> bytes = builder.Bytes();
  CamoFile file;
  std::string why;
  CHECK(run, file.Parse(bytes, &why));
  CHECK(run, file.version() == 1 && file.maps().size() == 3);
  CHECK(run, file.speeds().pattern.u == 0.25f && file.speeds().pattern.v == -0.5f && file.scale() == 2.0f);
  CHECK(run, file.frame_count() == 0 && file.speeds().frames_per_second == 0.0f);
  CHECK(run, file.HasMap(MapKind::Colour) && file.HasMap(MapKind::Specular) && file.HasMap(MapKind::Environment));
  CHECK(run, !file.HasMap(MapKind::Glow));
  if (file.maps().size() != 3) return;
  for (size_t map = 0; map < 3; ++map) {
    const StoredMap& read = file.maps()[map];
    const TestMap& written = builder.maps[map];
    CHECK(run, read.kind == written.kind && read.format == written.format);
    CHECK(run, read.width == written.width && read.height == written.height);
    CHECK(run, read.levels.size() == written.levels.size());
    for (size_t level = 0; level < read.levels.size() && level < written.levels.size(); ++level)
      CHECK(run, std::vector<uint8_t>(read.levels[level].begin(), read.levels[level].end()) == written.levels[level]);
  }
}

TEST_CASE(bc7_needs_version_2) {
  CamoFileBuilder builder;
  builder.maps.push_back(TestPictures::Map(MapKind::Colour, PixelFormat::Bc7, 32, 32, 6, 4));
  CHECK(run, RefusalOf(builder.Bytes()) == "a map of an unknown kind or format");
  builder.version = 2;
  CHECK(run, RefusalOf(builder.Bytes()) == "accepted");
}

TEST_CASE(a_flip_book_is_read_frame_by_frame) {
  const std::vector<uint8_t> bytes = FlipBookFile(5).Bytes();
  CamoFile file;
  std::string why;
  CHECK(run, file.Parse(bytes, &why));
  CHECK(run, file.version() == 3 && file.frame_count() == 5 && file.speeds().frames_per_second == 12.0f);
  CHECK(run, file.maps().size() == 5);
  for (size_t frame = 0; frame < file.maps().size(); ++frame) CHECK(run, file.maps()[frame].frame == frame);
}

TEST_CASE(a_glow_is_read_with_the_speeds_of_its_two_copies) {
  const CamoFileBuilder builder = GlowingFile();
  const std::vector<uint8_t> bytes = builder.Bytes();
  CamoFile file;
  std::string why;
  CHECK(run, file.Parse(bytes, &why));
  CHECK(run, file.version() == 4 && file.maps().size() == 3 && file.HasMap(MapKind::Glow));
  const CamoSpeeds& speeds = file.speeds();
  CHECK(run, speeds.glow_first.u == 0.02f && speeds.glow_first.v == 0.12f);
  CHECK(run, speeds.glow_second.u == 0.24f && speeds.glow_second.v == -0.06f);
  CHECK(run, speeds.pattern.u == 0.0f && speeds.pattern.v == 0.0f);
  if (file.maps().size() != 3) return;
  const StoredMap& glow = file.maps()[2];
  CHECK(run, glow.kind == MapKind::Glow && glow.width == 64 && glow.levels.size() == 7);
  CHECK(run, std::vector<uint8_t>(glow.levels[0].begin(), glow.levels[0].end()) == builder.maps[2].levels[0]);
}

TEST_CASE(a_flip_book_may_glow_too) {
  CamoFileBuilder builder = FlipBookFile(128);
  builder.version = 4;
  for (MapKind kind : {MapKind::Specular, MapKind::Environment, MapKind::Glow})
    builder.maps.push_back(TestPictures::Map(kind, PixelFormat::Bc1, 4, 4, 1, 9));
  CHECK(run, RefusalOf(builder.Bytes()) == "accepted");   // the most maps a file may hold
}

TEST_CASE(the_glow_rules_each_refuse) {
  const std::vector<uint8_t> good = GlowingFile().Bytes();
  CHECK(run, RefusalOf(good) == "accepted");
  // The speeds are a part of the header: its length must say so, and its checksum covers them.
  CHECK(run, WithHeaderField(good, Field::kHeaderBytes, 64) == "a camo file of another version");
  std::vector<uint8_t> unsealed = good;
  CamoFileBuilder::PutF32(&unsealed, Field::kGlowSecondV, 0.5f);
  CHECK(run, RefusalOf(unsealed) == "its header checksum is wrong");
  for (size_t speed : {Field::kGlowFirstU, Field::kGlowFirstV, Field::kGlowSecondU, Field::kGlowSecondV}) {
    CHECK(run, WithHeaderFloat(good, speed, std::numeric_limits<float>::quiet_NaN()) ==
                        "a motion setting isn't a number");
    CHECK(run, WithHeaderFloat(good, speed, 16.5f) == "a crawl speed over the limit");
    CHECK(run, WithHeaderFloat(good, speed, -16.0f) == "accepted");
  }
  // No glow in a file that has the speeds, two of them, and one in a file of an older version.
  CHECK(run, WithRowField(good, 2, RowField::kKind, uint32_t(MapKind::Environment)) ==
                      "a glow's picture and its speeds belong together");
  CHECK(run, WithRowField(good, 1, RowField::kKind, uint32_t(MapKind::Glow)) == "two maps of one kind");
  CHECK(run, WithRowField(good, 2, RowField::kKind, uint32_t(MapKind::Glow) + 1) ==
                      "a map of an unknown kind or format");
  CamoFileBuilder older = GlowingFile();
  older.version = 3;
  CHECK(run, RefusalOf(older.Bytes()) == "a map of an unknown kind or format");
}

TEST_CASE(a_version_3_file_may_be_larger_than_older_ones) {
  // 8192 wide is past the old limit of 4096 and within the new one.
  CamoFileBuilder builder;
  builder.maps.push_back(TestPictures::Map(MapKind::Colour, PixelFormat::Bc1, 8192, 4, 1, 5));
  CHECK(run, RefusalOf(builder.Bytes()) == "a map over the caps");
  builder.version = 3;
  CHECK(run, RefusalOf(builder.Bytes()) == "accepted");
}

TEST_CASE(the_header_rules_each_refuse) {
  const std::vector<uint8_t> good = ThreeMapFile().Bytes();
  CHECK(run, RefusalOf(good) == "accepted");

  std::vector<uint8_t> wrong_magic = good;
  wrong_magic[0] = 'X';
  CHECK(run, RefusalOf(wrong_magic) == "not a camo file");
  CHECK(run, RefusalOf(std::vector<uint8_t>(good.begin(), good.begin() + 63)) == "not a camo file");
  CHECK(run, RefusalOf({}) == "not a camo file");

  CHECK(run, WithHeaderField(good, Field::kVersion, 5) == "a newer camo format");
  CHECK(run, WithHeaderField(good, Field::kVersion, 4) == "a camo file of another version");   // its header is longer
  CHECK(run, WithHeaderField(good, Field::kVersion, 0) == "a camo file of another version");
  CHECK(run, WithHeaderField(good, Field::kHeaderBytes, 72) == "a camo file of another version");
  CHECK(run, WithHeaderField(good, Field::kFlags, 1) == "a camo file of another version");
  // Fields that only version 3 has must be zero in older files.
  CHECK(run, WithHeaderField(good, Field::kFrameCount, 2) == "a camo file of another version");
  CHECK(run, WithHeaderField(good, Field::kMeanRedGreen, 1) == "a camo file of another version");
  CHECK(run, WithHeaderField(good, Field::kMeanBlue, 1) == "a camo file of another version");

  CHECK(run, WithHeaderField(good, Field::kRowCount, 0) == "a wrong map count");
  CHECK(run, WithHeaderField(good, Field::kRowCount, 4) == "a wrong map count");
  CHECK(run, RefusalOf(std::vector<uint8_t>(good.begin(), good.begin() + 100)) == "cut off in its table");

  std::vector<uint8_t> unsealed = good;
  CamoFileBuilder::PutF32(&unsealed, Field::kScale, 3.0f);
  CHECK(run, RefusalOf(unsealed) == "its header checksum is wrong");

  std::vector<uint8_t> longer = good;
  longer.push_back(0);
  CHECK(run, RefusalOf(longer) == "its size doesn't match its header");
  CHECK(run, RefusalOf(std::vector<uint8_t>(good.begin(), good.end() - 1)) == "its size doesn't match its header");

  const float not_a_number = std::numeric_limits<float>::quiet_NaN();
  CHECK(run, WithHeaderFloat(good, Field::kCrawlU, not_a_number) == "a motion setting isn't a number");
  CHECK(run, WithHeaderFloat(good, Field::kScale, std::numeric_limits<float>::infinity()) ==
                      "a motion setting isn't a number");
  CHECK(run, WithHeaderFloat(good, Field::kCrawlU, 16.5f) == "a crawl speed over the limit");
  CHECK(run, WithHeaderFloat(good, Field::kCrawlV, -16.5f) == "a crawl speed over the limit");
  CHECK(run, WithHeaderFloat(good, Field::kCrawlV, -16.0f) == "accepted");
  CHECK(run, WithHeaderFloat(good, Field::kScale, 0.0f) == "a scale out of range");
  CHECK(run, WithHeaderFloat(good, Field::kScale, 65.0f) == "a scale out of range");

  std::vector<uint8_t> changed_data = good;
  changed_data.back() ^= 1;
  CHECK(run, RefusalOf(changed_data) == "its data checksum is wrong");
}

TEST_CASE(the_map_rules_each_refuse) {
  const std::vector<uint8_t> good = ThreeMapFile().Bytes();
  CHECK(run, WithRowField(good, 0, RowField::kKind, 0) == "a map of an unknown kind or format");
  CHECK(run, WithRowField(good, 0, RowField::kKind, 4) == "a map of an unknown kind or format");
  CHECK(run, WithRowField(good, 0, RowField::kFormat, 0) == "a map of an unknown kind or format");
  CHECK(run, WithRowField(good, 0, RowField::kFormat, 6) == "a map of an unknown kind or format");
  CHECK(run, WithRowField(good, 0, RowField::kWidth, 0) == "a map over the caps");
  CHECK(run, WithRowField(good, 0, RowField::kHeight, 4097) == "a map over the caps");
  CHECK(run, WithRowField(good, 0, RowField::kLevels, 0) == "a wrong number of levels");
  CHECK(run, WithRowField(good, 0, RowField::kLevels, 8) == "a wrong number of levels");   // 64 x 32 has 7
  CHECK(run, WithRowField(good, 0, RowField::kLevels, 6) == "a map's place in the file is wrong");
  CHECK(run, WithRowField(good, 1, RowField::kOffset, 0) == "a map's place in the file is wrong");
  CHECK(run, WithRowField(good, 2, RowField::kBytes, 4) == "a map's place in the file is wrong");
  // Two maps of one kind.
  CHECK(run, WithRowField(good, 2, RowField::kKind, uint32_t(MapKind::Specular)) == "two maps of one kind");
  CamoFileBuilder two_colours;
  for (uint32_t seed : {11, 12})
    two_colours.maps.push_back(TestPictures::Map(MapKind::Colour, PixelFormat::Bc1, 16, 16, 1, seed));
  CHECK(run, RefusalOf(two_colours.Bytes()) == "two maps of one kind");
  // A frame number where there is no flip book.
  CHECK(run, WithRowField(good, 0, RowField::kFrame, 1) == "its frames are out of order");
  CHECK(run, WithRowField(good, 1, RowField::kFrame, 1) == "a frame number on a map that has none");

  // A map past the size limit of its version: 4096 x 4096 RGBA8 is 64 MB a picture, over version 1's 16 MB.
  CamoFileBuilder small;
  small.maps.push_back(TestPictures::Map(MapKind::Colour, PixelFormat::Rgba8, 4, 4, 1, 6));
  std::vector<uint8_t> huge = small.Bytes();
  CamoFileBuilder::PutU32(&huge, CamoFileBuilder::RowAt(huge, 0) + RowField::kWidth, 4096);
  CamoFileBuilder::PutU32(&huge, CamoFileBuilder::RowAt(huge, 0) + RowField::kHeight, 4096);
  CamoFileBuilder::SealHeader(&huge);
  CHECK(run, RefusalOf(huge) == "a map over the caps");

  // Data the table doesn't account for.
  std::vector<uint8_t> extra = good;
  extra.insert(extra.end(), 8, 0);
  CamoFileBuilder::PutU32(&extra, Field::kDataBytes, CamoFileBuilder::GetU32(extra, Field::kDataBytes) + 8);
  CamoFileBuilder::SealData(&extra);
  CHECK(run, RefusalOf(extra) == "bytes after the last map");
}

TEST_CASE(the_flip_book_rules_each_refuse) {
  const std::vector<uint8_t> good = FlipBookFile(4).Bytes();
  CHECK(run, RefusalOf(good) == "accepted");
  CHECK(run, WithHeaderField(good, Field::kFrameCount, 1) == "a wrong number of frames");
  CHECK(run, WithHeaderField(good, Field::kFrameCount, 129) == "a wrong number of frames");
  CHECK(run, WithHeaderField(good, Field::kFrameCount, 5) == "a wrong number of frames");   // only 4 are there
  CHECK(run, WithHeaderField(good, Field::kFrameCount, 3) == "a wrong number of frames");
  CHECK(run, WithHeaderFloat(good, Field::kFramesPerSecond, 0.0f) == "a frame speed out of range");
  CHECK(run, WithHeaderFloat(good, Field::kFramesPerSecond, 121.0f) == "a frame speed out of range");
  CHECK(run, WithHeaderFloat(good, Field::kFramesPerSecond, -12.0f) == "a frame speed out of range");
  CHECK(run, WithHeaderField(good, Field::kMeanBlue, 0x10000) == "a camo file of another version");
  CHECK(run, WithRowField(good, 2, RowField::kFrame, 3) == "its frames are out of order");

  // A frame of another size than the first.
  CamoFileBuilder unlike = FlipBookFile(3);
  unlike.maps[2] = TestPictures::Map(MapKind::Colour, PixelFormat::Bc1, 8, 8, 1, 7);
  unlike.maps[2].frame = 2;
  CHECK(run, RefusalOf(unlike.Bytes()) == "its frames are not all alike");

  // A frame speed in a file that is not a flip book.
  CamoFileBuilder still;
  still.version = 3;
  still.maps.push_back(TestPictures::Map(MapKind::Colour, PixelFormat::Bc1, 16, 16, 1, 8));
  CHECK(run, RefusalOf(still.Bytes()) == "accepted");
  CHECK(run, WithHeaderFloat(still.Bytes(), Field::kFramesPerSecond, 12.0f) == "a frame speed out of range");

  // The most frames a file may hold, with a specular and an environment map beside them.
  CamoFileBuilder full = FlipBookFile(128);
  full.maps.push_back(TestPictures::Map(MapKind::Specular, PixelFormat::Bc1, 4, 4, 1, 9));
  full.maps.push_back(TestPictures::Map(MapKind::Environment, PixelFormat::Bc1, 4, 4, 1, 9));
  CHECK(run, RefusalOf(full.Bytes()) == "accepted");
}

// No bytes at all can make the reader read outside the file or crash: every changed or shortened file is either
// refused or still a well-formed file. (Run under the address and undefined-behaviour checkers.)
TEST_CASE(damaged_files_never_crash_the_reader) {
  const std::vector<uint8_t> flip_book = FlipBookFile(3).Bytes(), glowing = GlowingFile().Bytes();
  TestNumbers numbers(77);
  int accepted = 0;
  for (int round = 0; round < 8000; ++round) {
    std::vector<uint8_t> damaged = round % 4 < 2 ? flip_book : glowing;
    const int changes = 1 + int(numbers.Next() % 3);
    for (int change = 0; change < changes; ++change) damaged[numbers.Next() % 256 % damaged.size()] = numbers.Byte();
    if (round % 2) CamoFileBuilder::SealHeader(&damaged);   // half get past the checksum, to reach the later rules
    CamoFile file;
    std::string why;
    if (file.Parse(damaged, &why)) {
      ++accepted;
      for (const StoredMap& map : file.maps())
        for (const auto& level : map.levels)
          CHECK(run, level.data() >= damaged.data() && level.data() + level.size() <= damaged.data() + damaged.size());
    } else {
      CHECK(run, !why.empty() && file.maps().empty());
    }
  }
  for (const std::vector<uint8_t>* good : {&flip_book, &glowing})
    for (size_t length = 0; length < good->size(); ++length)
      CHECK(run, RefusalOf(std::vector<uint8_t>(good->begin(), good->begin() + length)) != "accepted");
  CHECK(run, accepted < 8000);
}

}  // namespace
}  // namespace cod3::camo::tests
