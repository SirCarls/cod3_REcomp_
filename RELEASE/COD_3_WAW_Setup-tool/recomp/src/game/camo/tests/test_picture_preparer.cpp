// A stored map becomes a picture for the GPU at full size: blocks stay blocks, missing smaller levels are made, and
// plain pixels are used only when the GPU can't take the blocks.
#include <array>
#include <cmath>
#include <vector>

#include "camo_file_builder.h"
#include "game/camo/block_decoder.h"
#include "game/camo/picture_preparer.h"
#include "test_kit.h"

namespace cod3::camo::tests {
namespace {

// A stored map whose levels point into the test map's bytes.
StoredMap Stored(const TestMap& map) {
  StoredMap stored;
  stored.kind = map.kind, stored.format = map.format, stored.width = map.width, stored.height = map.height;
  stored.frame = map.frame;
  for (const auto& level : map.levels) stored.levels.emplace_back(level);
  return stored;
}

PrepareRules Rules(BlockSupport support, uint32_t largest_side = 0) {
  PrepareRules rules;
  rules.block_support = support, rules.largest_side = largest_side;
  return rules;
}

// The root-mean-square difference of two pictures' colours, of 255. `bgra`: the second one is in the renderer's order.
double Difference(const std::vector<uint8_t>& rgba, const std::vector<uint8_t>& other, bool other_is_bgra) {
  if (rgba.size() != other.size() || rgba.empty()) return 255.0;
  double sum = 0;
  for (size_t at = 0; at + 3 < rgba.size(); at += 4)
    for (int channel = 0; channel < 3; ++channel) {
      const int theirs = other[at + (other_is_bgra ? 2 - channel : channel)];
      sum += double(rgba[at + channel] - theirs) * (rgba[at + channel] - theirs);
    }
  return std::sqrt(sum / (double(rgba.size()) * 0.75));
}

// Every level is the size its place in the chain says, down to 1 x 1.
void CheckChain(TestRun& run, const GpuPicture& picture) {
  CHECK(run, picture.levels.size() == LevelMath::FullChainLength(picture.width, picture.height));
  for (uint32_t level = 0; level < picture.levels.size(); ++level) {
    const uint32_t width = LevelMath::SideOfLevel(picture.width, level);
    const uint32_t height = LevelMath::SideOfLevel(picture.height, level);
    CHECK(run, picture.levels[level].size() == LevelMath::BytesOfLevel(picture.format, width, height));
  }
}

TEST_CASE(stored_blocks_reach_the_gpu_untouched) {
  for (PixelFormat format : {PixelFormat::Bc1, PixelFormat::Bc2, PixelFormat::Bc3, PixelFormat::Bc7}) {
    const TestMap map = TestPictures::Map(MapKind::Colour, format, 128, 64, 8, 21);
    const GpuPicture picture = PicturePreparer(Rules(BlockSupport::All())).Prepare(Stored(map));
    CHECK(run, picture.blocks && picture.format == format);
    CHECK(run, picture.width == 128 && picture.height == 64);
    CHECK(run, picture.levels == map.levels);
    CheckChain(run, picture);
  }
}

// The cause of the old blur: a 2048 map was shrunk to 1024. Now the first level is the full picture.
TEST_CASE(a_large_map_keeps_its_full_size) {
  const TestMap map = TestPictures::Map(MapKind::Colour, PixelFormat::Bc1, 2048, 2048, 1, 22);
  const GpuPicture blocks = PicturePreparer(Rules(BlockSupport::All())).Prepare(Stored(map));
  CHECK(run, blocks.blocks && blocks.width == 2048 && blocks.height == 2048);
  CHECK(run, blocks.levels.size() == 12 && blocks.levels[0] == map.levels[0]);
  const GpuPicture plain = PicturePreparer(Rules(BlockSupport::None())).Prepare(Stored(map));
  CHECK(run, !plain.blocks && plain.width == 2048 && plain.height == 2048 && plain.levels.size() == 12);
}

// The mean colour of a picture, of 255.
std::array<double, 3> MeanOfPixels(const std::vector<uint8_t>& rgba) {
  std::array<double, 3> mean = {};
  for (size_t at = 0; at + 3 < rgba.size(); at += 4)
    for (int channel = 0; channel < 3; ++channel) mean[channel] += rgba[at + channel];
  for (double& channel : mean) channel /= double(rgba.size() / 4);
  return mean;
}

TEST_CASE(missing_smaller_levels_are_made) {
  for (PixelFormat format : {PixelFormat::Bc1, PixelFormat::Bc2, PixelFormat::Bc3, PixelFormat::Bc7}) {
    const std::vector<uint8_t> pattern = TestPictures::Pattern(512, 512, 23);
    const TestMap map = TestPictures::MapOf(MapKind::Colour, format, pattern, 512, 512, 1);
    const GpuPicture picture = PicturePreparer(Rules(BlockSupport::All())).Prepare(Stored(map));
    CHECK(run, picture.blocks && picture.format == format && picture.levels[0] == map.levels[0]);
    CheckChain(run, picture);
    // Each made level is the pattern halved that many times, packed into blocks. The levels a gun on screen uses
    // (the few below the full picture) must be close to it pixel by pixel. The smallest levels pack a whole turn
    // of the test pattern's colours into a block or two, which no block format can hold; there the mean colour
    // must still be right. Measured, of 255: 2.5 at 256 wide, 3.6 at 128, 6.3 at 64; the mean within 2.1 everywhere.
    std::vector<uint8_t> halved = pattern;
    uint32_t width = 512, height = 512;
    for (uint32_t level = 1; level < picture.levels.size(); ++level) {
      halved = PicturePreparer::Halve(halved, width, height, &width, &height);
      const std::vector<uint8_t> shown = BlockDecoder::ToRgba(format, picture.levels[level], width, height);
      if (width >= 64) CHECK(run, Difference(halved, shown, false) < 8.0);
      const std::array<double, 3> wanted = MeanOfPixels(halved), got = MeanOfPixels(shown);
      for (int channel = 0; channel < 3; ++channel) CHECK(run, std::fabs(got[channel] - wanted[channel]) < 3.0);
    }
  }
}

TEST_CASE(blocks_the_gpu_cant_take_become_plain_pixels_in_its_order) {
  const std::vector<uint8_t> flat = TestPictures::Flat(16, 16, 200, 100, 48);
  for (PixelFormat format : {PixelFormat::Bc1, PixelFormat::Bc3, PixelFormat::Bc7}) {
    const TestMap map = TestPictures::MapOf(MapKind::Colour, format, flat, 16, 16, 5);
    BlockSupport all_but_this = BlockSupport::All();
    (format == PixelFormat::Bc1 ? all_but_this.bc1 : format == PixelFormat::Bc3 ? all_but_this.bc3 : all_but_this.bc7) = false;
    const GpuPicture picture = PicturePreparer(Rules(all_but_this)).Prepare(Stored(map));
    CHECK(run, !picture.blocks && picture.format == PixelFormat::Rgba8);
    CheckChain(run, picture);
    // blue first, then green, then red
    const auto& top = picture.levels[0];
    CHECK(run, std::abs(top[0] - 48) <= 4 && std::abs(top[1] - 100) <= 4 && std::abs(top[2] - 200) <= 4);
    CHECK(run, top[3] == 255);
  }
}

TEST_CASE(plain_pixels_change_only_their_order) {
  const std::vector<uint8_t> pattern = TestPictures::Pattern(20, 12, 24);
  const TestMap map = TestPictures::MapOf(MapKind::Colour, PixelFormat::Rgba8, pattern, 20, 12, 1);
  const GpuPicture picture = PicturePreparer(Rules(BlockSupport::All())).Prepare(Stored(map));
  CHECK(run, !picture.blocks && picture.width == 20 && picture.height == 12);
  CheckChain(run, picture);   // 20 x 12, 10 x 6, 5 x 3, 2 x 1, 1 x 1
  CHECK(run, Difference(pattern, picture.levels[0], true) == 0.0);
}

TEST_CASE(a_size_cap_starts_from_the_stored_level_that_fits) {
  const TestMap map = TestPictures::Map(MapKind::Colour, PixelFormat::Bc3, 256, 128, 9, 25);
  const GpuPicture picture = PicturePreparer(Rules(BlockSupport::All(), 64)).Prepare(Stored(map));
  CHECK(run, picture.blocks && picture.width == 64 && picture.height == 32);
  CHECK(run, picture.levels.size() == 7 && picture.levels[0] == map.levels[2]);
  CheckChain(run, picture);
}

TEST_CASE(a_size_cap_shrinks_a_map_stored_without_small_levels) {
  const std::vector<uint8_t> pattern = TestPictures::Pattern(256, 256, 26);
  for (BlockSupport support : {BlockSupport::All(), BlockSupport::None()}) {
    const TestMap map = TestPictures::MapOf(MapKind::Colour, PixelFormat::Bc1, pattern, 256, 256, 1);
    const GpuPicture picture = PicturePreparer(Rules(support, 100)).Prepare(Stored(map));
    CHECK(run, picture.width == 64 && picture.height == 64);   // halved until no side is over 100
    CHECK(run, picture.blocks == support.bc1);
    CheckChain(run, picture);
  }
}

TEST_CASE(odd_sizes_get_a_whole_chain) {
  for (PixelFormat format : {PixelFormat::Rgba8, PixelFormat::Bc1, PixelFormat::Bc7}) {
    const TestMap map = TestPictures::Map(MapKind::Colour, format, 37, 5, 1, 27);
    for (BlockSupport support : {BlockSupport::All(), BlockSupport::None()}) {
      const GpuPicture picture = PicturePreparer(Rules(support)).Prepare(Stored(map));
      CHECK(run, picture.width == 37 && picture.height == 5);
      CheckChain(run, picture);   // 37 x 5, 18 x 2, 9 x 1, 4 x 1, 2 x 1, 1 x 1
    }
  }
}

// A BC1 block whose first colour is not above its second holds three colours and a see-through one (number 3). This
// one is grey in its upper half and see-through in its lower half.
TestMap HalfSeeThrough(uint32_t side, uint32_t level_count) {
  const std::vector<uint8_t> block = {0x10, 0x84, 0x10, 0x84, 0x00, 0x00, 0xFF, 0xFF};
  TestMap map;
  map.format = PixelFormat::Bc1, map.width = map.height = side;
  for (uint32_t level = 0; level < level_count; ++level) {
    std::vector<uint8_t> blocks;
    const uint64_t bytes = LevelMath::BytesOfLevel(PixelFormat::Bc1, LevelMath::SideOfLevel(side, level),
                                                   LevelMath::SideOfLevel(side, level));
    while (blocks.size() < bytes) blocks.insert(blocks.end(), block.begin(), block.end());
    map.levels.push_back(std::move(blocks));
  }
  return map;
}

// The parts of a camo where its glow shows through must stay see-through in the smaller levels made here.
TEST_CASE(see_through_pixels_survive_when_levels_are_made) {
  const PicturePreparer preparer(Rules(BlockSupport::All()));
  const TestMap one_level = HalfSeeThrough(16, 1);
  const GpuPicture made = preparer.Prepare(Stored(one_level));
  CHECK(run, !made.blocks && made.format == PixelFormat::Rgba8 && made.levels.size() == 5);
  CheckChain(run, made);
  for (size_t level = 0; level < made.levels.size(); ++level) {
    // (alpha is each pixel's fourth byte) half of every picture's light is let through, at every size
    double alpha = 0;
    for (size_t at = 3; at < made.levels[level].size(); at += 4) alpha += made.levels[level][at];
    CHECK(run, std::fabs(alpha / double(made.levels[level].size() / 4) - 127.5) <= 1.0);
  }
  // Stored with all its levels, nothing has to be made: the blocks go to the GPU as they are.
  const TestMap every_level = HalfSeeThrough(16, 5);
  const GpuPicture kept = preparer.Prepare(Stored(every_level));
  CHECK(run, kept.blocks && kept.format == PixelFormat::Bc1 && kept.levels == every_level.levels);
  // A solid BC1 picture stays blocks either way.
  const TestMap solid = TestPictures::Map(MapKind::Colour, PixelFormat::Bc1, 16, 16, 1, 28);
  CHECK(run, preparer.Prepare(Stored(solid)).blocks);
}

}  // namespace
}  // namespace cod3::camo::tests
