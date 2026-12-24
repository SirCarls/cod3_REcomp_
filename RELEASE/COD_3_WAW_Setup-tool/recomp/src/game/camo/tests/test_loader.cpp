// One camo file becomes a camo ready for the drawing thread: only the colour map, with its mean, crawl and frames.
#include <cmath>
#include <cstdio>
#include <string>

#include "camo_file_builder.h"
#include "game/camo/camo_index.h"
#include "game/camo/camo_limits.h"
#include "game/camo/camo_loader.h"
#include "test_folder.h"
#include "test_kit.h"

namespace cod3::camo::tests {
namespace {

PrepareRules AllBlocks() {
  PrepareRules rules;
  rules.block_support = BlockSupport::All();
  return rules;
}

TEST_CASE(only_the_colour_map_is_loaded) {
  CamoFileBuilder builder;
  builder.crawl_u = 0.5f, builder.scale = 4.0f;
  builder.maps.push_back(TestPictures::Map(MapKind::Specular, PixelFormat::Bc1, 32, 32, 1, 31));
  builder.maps.push_back(TestPictures::Map(MapKind::Colour, PixelFormat::Bc3, 64, 64, 1, 32));
  builder.maps.push_back(TestPictures::Map(MapKind::Environment, PixelFormat::Bc1, 32, 32, 1, 33));
  PreparedCamo camo;
  std::string why;
  CHECK(run, CamoLoader(AllBlocks()).LoadBytes(builder.Bytes(), &camo, &why));
  CHECK(run, camo.colour_frames.size() == 1);
  if (camo.colour_frames.size() != 1) return;
  CHECK(run, camo.colour_frames[0].width == 64 && camo.colour_frames[0].format == PixelFormat::Bc3);
  CHECK(run, camo.colour_frames[0].levels.size() == 7);
  CHECK(run, camo.crawl_u == 0.5f && camo.scale == 4.0f && camo.frames_per_second == 0.0f);
  CHECK(run, camo.Bytes() == camo.colour_frames[0].Bytes());
}

TEST_CASE(an_older_files_mean_comes_from_its_pixels) {
  CamoFileBuilder builder;
  builder.maps.push_back(TestPictures::MapOf(MapKind::Colour, PixelFormat::Rgba8, TestPictures::Flat(16, 16, 204, 102, 51), 16, 16, 1));
  PreparedCamo camo;
  std::string why;
  CHECK(run, CamoLoader(AllBlocks()).LoadBytes(builder.Bytes(), &camo, &why));
  CHECK(run, std::fabs(camo.mean.red - 0.8f) < 1e-5f && std::fabs(camo.mean.green - 0.4f) < 1e-5f &&
                      std::fabs(camo.mean.blue - 0.2f) < 1e-5f);
}

TEST_CASE(a_newer_files_stored_mean_is_used) {
  CamoFileBuilder builder;
  builder.version = 3;
  builder.mean = {0.1f, 0.6f, 0.9f};
  builder.maps.push_back(TestPictures::MapOf(MapKind::Colour, PixelFormat::Rgba8, TestPictures::Flat(16, 16, 204, 102, 51), 16, 16, 1));
  PreparedCamo camo;
  std::string why;
  CHECK(run, CamoLoader(AllBlocks()).LoadBytes(builder.Bytes(), &camo, &why));
  CHECK(run, std::fabs(camo.mean.red - 0.1f) < 1e-4f && std::fabs(camo.mean.green - 0.6f) < 1e-4f &&
                      std::fabs(camo.mean.blue - 0.9f) < 1e-4f);
}

TEST_CASE(a_camo_without_a_usable_colour_map_is_refused) {
  PreparedCamo camo;
  std::string why;
  CamoFileBuilder no_colour;
  no_colour.maps.push_back(TestPictures::Map(MapKind::Specular, PixelFormat::Bc1, 32, 32, 1, 34));
  CHECK(run, !CamoLoader(AllBlocks()).LoadBytes(no_colour.Bytes(), &camo, &why) && why == "it has no colour map");

  CamoFileBuilder black;
  black.maps.push_back(TestPictures::MapOf(MapKind::Colour, PixelFormat::Rgba8, TestPictures::Flat(16, 16, 3, 3, 3), 16, 16, 1));
  CHECK(run, !CamoLoader(AllBlocks()).LoadBytes(black.Bytes(), &camo, &why) && why == "its colour map is black");

  // Dark, but not black: one channel carries the pattern.
  CamoFileBuilder dark_red;
  dark_red.maps.push_back(TestPictures::MapOf(MapKind::Colour, PixelFormat::Rgba8, TestPictures::Flat(16, 16, 40, 0, 0), 16, 16, 1));
  CHECK(run, CamoLoader(AllBlocks()).LoadBytes(dark_red.Bytes(), &camo, &why));

  std::vector<uint8_t> damaged = dark_red.Bytes();
  damaged.back() ^= 0x55;
  CHECK(run, !CamoLoader(AllBlocks()).LoadBytes(damaged, &camo, &why) && why == "its data checksum is wrong");
  CHECK(run, camo.colour_frames.empty());
}

// A glove's picture is the same kind of file. It is drawn as it is, so it may be black.
TEST_CASE(a_gloves_picture_may_be_black) {
  CamoFileBuilder black;
  black.maps.push_back(TestPictures::MapOf(MapKind::Colour, PixelFormat::Rgba8, TestPictures::Flat(16, 16, 3, 3, 3), 16, 16, 1));
  PreparedCamo picture;
  std::string why;
  CHECK(run, CamoLoader(AllBlocks(), PictureUse::GlovePicture).LoadBytes(black.Bytes(), &picture, &why));
  CHECK(run, picture.colour_frames.size() == 1 && picture.colour_frames[0].width == 16);
  CHECK(run, !CamoLoader(AllBlocks(), PictureUse::GunPattern).LoadBytes(black.Bytes(), &picture, &why));
  CHECK(run, why == "its colour map is black");
}

TEST_CASE(a_flip_books_frames_come_in_order) {
  CamoFileBuilder builder;
  builder.version = 3, builder.frame_count = 6, builder.frames_per_second = 8.0f;
  builder.mean = {0.5f, 0.5f, 0.5f};
  for (uint32_t frame = 0; frame < 6; ++frame) {
    TestMap map = TestPictures::MapOf(MapKind::Colour, PixelFormat::Rgba8,
                                      TestPictures::Flat(8, 8, uint8_t(40 * frame + 20), 90, 90), 8, 8, 1);
    map.frame = frame;
    builder.maps.push_back(std::move(map));
  }
  PreparedCamo camo;
  std::string why;
  CHECK(run, CamoLoader(AllBlocks()).LoadBytes(builder.Bytes(), &camo, &why));
  CHECK(run, camo.colour_frames.size() == 6 && camo.frames_per_second == 8.0f);
  for (uint32_t frame = 0; frame < camo.colour_frames.size(); ++frame) {
    CHECK(run, camo.colour_frames[frame].frame == frame);
    CHECK(run, camo.colour_frames[frame].levels[0][2] == 40 * frame + 20);   // red is the third byte
    CHECK(run, camo.colour_frames[frame].levels.size() == 4);
  }
}

TEST_CASE(a_file_is_checked_before_it_is_read) {
  TestFolder folder("loader");
  CamoFileBuilder builder;
  builder.maps.push_back(TestPictures::Map(MapKind::Colour, PixelFormat::Bc1, 32, 32, 6, 35));
  folder.WriteCamo("camo_0123456789ab", builder.Bytes());
  PreparedCamo camo;
  std::string why;
  const CamoLoader loader(AllBlocks());
  CHECK(run, loader.LoadFile(folder.path() / "camo_0123456789ab.c3camo", &camo, &why));
  CHECK(run, !loader.LoadFile(folder.path() / "camo_000000000000.c3camo", &camo, &why));
  CHECK(run, why.rfind("can't be read", 0) == 0);

  // A file past the size limit is refused by its size alone (this one is all holes: it takes no room on disk).
  folder.Write("huge.c3camo", {});
  std::error_code error;
  std::filesystem::resize_file(folder.path() / "huge.c3camo", CamoLimits::kLargestFileBytes + 1, error);
  if (!error) {
    CHECK(run, !loader.LoadFile(folder.path() / "huge.c3camo", &camo, &why));
    CHECK(run, why == "too big or not a plain file");
  }
  // A link is not followed (where this system lets a test make one).
  std::filesystem::create_symlink(folder.path() / "camo_0123456789ab.c3camo", folder.path() / "link.c3camo", error);
  if (!error) {
    CHECK(run, !loader.LoadFile(folder.path() / "link.c3camo", &camo, &why));
    CHECK(run, why == "too big or not a plain file");
  }
}

TEST_CASE(the_index_lists_only_well_formed_lines) {
  TestFolder folder("index");
  folder.WriteText("index.tsv",
                   "# a comment\n"
                   "camo_0123456789ab\tTiger stripes\n"
                   "camo_ba9876543210\tGold\textra column\n"
                   "not_an_id\tSkipped\n"
                   "camo_00000000000g\tSkipped too\n"
                   "\n"
                   "camo_111111111111\t\n"
                   "camo_222222222222\tBell\x07 and tab stripped\n"
                   "no tab at all\n" +
                       std::string("camo_333333333333\t") + std::string(600, 'x') + "\n");
  CamoIndex index;
  const CamoList list = index.Entries(folder.path());
  CHECK(run, list && list->size() == 4);
  if (!list || list->size() != 4) return;
  const std::vector<IndexEntry>& entries = *list;
  CHECK(run, entries[0].id == "camo_0123456789ab" && entries[0].name == "Tiger stripes");
  CHECK(run, entries[0].search_name == "tiger stripes");   // for the menu's filter box
  CHECK(run, entries[1].name == "Gold");
  CHECK(run, entries[2].name == "camo_111111111111");   // no name: the id stands in
  CHECK(run, entries[3].name == "Bell and tab stripped");

  // The list is read once; Reread picks up an import made since, and a list handed out earlier stays as it was.
  folder.WriteText("index.tsv", "camo_0123456789ab\tOnly one now\n");
  CHECK(run, index.Entries(folder.path())->size() == 4);
  index.Reread(folder.path());
  CHECK(run, index.Entries(folder.path())->size() == 1);
  CHECK(run, list->size() == 4);
  // A folder without a list has no camos.
  TestFolder empty("index_empty");
  CHECK(run, CamoIndex().Entries(empty.path())->empty());
}

// A camo pack can hold thousands of camos; the list takes them all, up to its safety limit.
TEST_CASE(the_index_takes_a_very_long_list_up_to_its_limit) {
  TestFolder folder("index_long");
  std::string text;
  char id[32];
  for (unsigned camo = 0; camo < CamoIndex::kMostEntries + 10; ++camo) {
    std::snprintf(id, sizeof id, "camo_%012x", camo);
    text += std::string(id) + "\tPack camo " + std::to_string(camo) + "\n";
  }
  folder.WriteText("index.tsv", text);
  const CamoList list = CamoIndex().Entries(folder.path());
  CHECK(run, list->size() == CamoIndex::kMostEntries);
  CHECK(run, list->at(10000).id == "camo_000000002710" && list->at(10000).name == "Pack camo 10000");
}

}  // namespace
}  // namespace cod3::camo::tests
