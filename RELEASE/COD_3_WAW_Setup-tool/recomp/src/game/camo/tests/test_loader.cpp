// One camo file becomes a camo ready for the drawing thread: every map of it, each in its own place, with the speeds
// of what moves.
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

TEST_CASE(every_map_is_loaded_in_its_place) {
  CamoFileBuilder builder;
  builder.version = 4;
  builder.speeds.pattern.u = 0.5f, builder.scale = 4.0f;
  builder.speeds.glow_first = {0.02f, 0.12f}, builder.speeds.glow_second = {0.24f, 0.06f};
  // (a file may hold them in any order, and each at a size of its own)
  builder.maps.push_back(TestPictures::Map(MapKind::Specular, PixelFormat::Bc1, 32, 32, 1, 31));
  builder.maps.push_back(TestPictures::Map(MapKind::Glow, PixelFormat::Bc7, 16, 16, 1, 34));
  builder.maps.push_back(TestPictures::Map(MapKind::Colour, PixelFormat::Bc3, 64, 64, 1, 32));
  builder.maps.push_back(TestPictures::Map(MapKind::Environment, PixelFormat::Rgba8, 4, 4, 1, 33));
  PreparedCamo camo;
  std::string why;
  CHECK(run, CamoLoader(AllBlocks()).LoadBytes(builder.Bytes(), &camo, &why));
  CHECK(run, camo.maps.colour_frames.size() == 1 && camo.maps.size() == 4);
  if (camo.maps.colour_frames.size() != 1) return;
  const GpuPicture& colour = camo.maps.colour_frames[0];
  CHECK(run, colour.kind == MapKind::Colour && colour.width == 64 && colour.format == PixelFormat::Bc3);
  CHECK(run, colour.levels.size() == 7);
  CHECK(run, camo.maps.specular.kind == MapKind::Specular && camo.maps.specular.width == 32);
  CHECK(run, camo.maps.environment.kind == MapKind::Environment && camo.maps.environment.width == 4);
  CHECK(run, camo.maps.glow.kind == MapKind::Glow && camo.maps.glow.width == 16);
  CHECK(run, camo.scale == 4.0f && camo.speeds.pattern.u == 0.5f && camo.speeds.frames_per_second == 0.0f);
  CHECK(run, camo.speeds.glow_first.v == 0.12f && camo.speeds.glow_second.u == 0.24f);
  // In one row: the colour maps first, then the other three.
  CHECK(run, &camo.maps.At(0) == &colour && &camo.maps.At(1) == &camo.maps.specular);
  CHECK(run, &camo.maps.At(2) == &camo.maps.environment && &camo.maps.At(3) == &camo.maps.glow);
  CHECK(run, camo.Bytes() == colour.Bytes() + camo.maps.specular.Bytes() + camo.maps.environment.Bytes() +
                                 camo.maps.glow.Bytes());
  CHECK(run, camo.Description() == "64 x 64 as BC3 blocks, 7 levels, 0.0 MB; "
                                   "specular 32 x 32 as BC1 blocks, 6 levels, 0.0 MB; "
                                   "environment 4 x 4 as plain pixels, 3 levels, 0.0 MB; "
                                   "glow 16 x 16 as BC7 blocks, 5 levels, 0.0 MB");
}

TEST_CASE(a_map_the_camo_has_not_stays_empty) {
  CamoFileBuilder builder;
  builder.maps.push_back(TestPictures::Map(MapKind::Colour, PixelFormat::Bc1, 32, 32, 6, 32));
  PreparedCamo camo;
  std::string why;
  CHECK(run, CamoLoader(AllBlocks()).LoadBytes(builder.Bytes(), &camo, &why));
  for (const GpuPicture* map : {&camo.maps.specular, &camo.maps.environment, &camo.maps.glow})
    CHECK(run, map->levels.empty() && map->Bytes() == 0);
  CHECK(run, camo.Description() == "32 x 32 as BC1 blocks, 6 levels, 0.0 MB");
}

TEST_CASE(a_camo_without_a_colour_map_is_refused) {
  PreparedCamo camo;
  std::string why;
  CamoFileBuilder no_colour;
  no_colour.maps.push_back(TestPictures::Map(MapKind::Specular, PixelFormat::Bc1, 32, 32, 1, 34));
  CHECK(run, !CamoLoader(AllBlocks()).LoadBytes(no_colour.Bytes(), &camo, &why) && why == "it has no colour map");

  // Black Ops' own gold is a black colour map: its gold is all in the specular map. Black is a colour like any other.
  CamoFileBuilder black;
  black.maps.push_back(TestPictures::MapOf(MapKind::Colour, PixelFormat::Rgba8, TestPictures::Flat(16, 16, 0, 0, 0), 16, 16, 1));
  CHECK(run, CamoLoader(AllBlocks()).LoadBytes(black.Bytes(), &camo, &why) && camo.maps.colour_frames.size() == 1);

  std::vector<uint8_t> damaged = black.Bytes();
  damaged.back() ^= 0x55;
  CHECK(run, !CamoLoader(AllBlocks()).LoadBytes(damaged, &camo, &why) && why == "its data checksum is wrong");
  CHECK(run, camo.maps.colour_frames.empty());
}

TEST_CASE(a_flip_books_frames_come_in_order) {
  CamoFileBuilder builder;
  builder.version = 3, builder.frame_count = 6, builder.speeds.frames_per_second = 8.0f;
  for (uint32_t frame = 0; frame < 6; ++frame) {
    TestMap map = TestPictures::MapOf(MapKind::Colour, PixelFormat::Rgba8,
                                      TestPictures::Flat(8, 8, uint8_t(40 * frame + 20), 90, 90), 8, 8, 1);
    map.frame = frame;
    builder.maps.push_back(std::move(map));
  }
  PreparedCamo camo;
  std::string why;
  CHECK(run, CamoLoader(AllBlocks()).LoadBytes(builder.Bytes(), &camo, &why));
  const std::vector<GpuPicture>& frames = camo.maps.colour_frames;
  CHECK(run, frames.size() == 6 && camo.speeds.frames_per_second == 8.0f);
  for (uint32_t frame = 0; frame < frames.size(); ++frame) {
    CHECK(run, frames[frame].frame == frame);
    CHECK(run, frames[frame].levels[0][2] == 40 * frame + 20);   // red is the third byte
    CHECK(run, frames[frame].levels.size() == 4);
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
