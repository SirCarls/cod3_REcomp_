// The camos that are textures: loaded only when worn, at full size, paced by real time, and given back when no gun
// has worn them and the cache is full.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include "camo_file_builder.h"
#include "counting_texture_maker.h"
#include "store_driver.h"
#include "test_folder.h"
#include "test_kit.h"

namespace cod3::camo::tests {
namespace {

const std::string kCamoA = "camo_aaaaaaaaaaaa", kCamoB = "camo_bbbbbbbbbbbb", kCamoC = "camo_cccccccccccc";

// A plain one-picture camo, stored as blocks without its smaller levels.
std::vector<uint8_t> SimpleCamo(uint32_t side, uint32_t seed, PixelFormat format = PixelFormat::Bc3) {
  CamoFileBuilder builder;
  builder.version = format == PixelFormat::Bc7 ? 2 : 1;   // BC7 came with version 2
  builder.maps.push_back(TestPictures::Map(MapKind::Colour, format, side, side, 1, seed));
  return builder.Bytes();
}

// A flip book of plain-pixel frames that also crawls.
std::vector<uint8_t> FlipBookCamo(uint32_t frames, uint32_t side, float frames_per_second, float crawl_u) {
  CamoFileBuilder builder;
  builder.version = 3, builder.frame_count = frames, builder.speeds.frames_per_second = frames_per_second;
  builder.speeds.pattern.u = crawl_u;
  for (uint32_t frame = 0; frame < frames; ++frame) {
    TestMap map = TestPictures::MapOf(MapKind::Colour, PixelFormat::Rgba8,
                                      TestPictures::Flat(side, side, uint8_t(frame + 1), 128, 128), side, side, 1);
    map.frame = frame;
    builder.maps.push_back(std::move(map));
  }
  return builder.Bytes();
}

uint64_t BytesOf(const LiveCamo* camo) { return camo ? camo->bytes : 0; }

TEST_CASE(a_camo_is_loaded_only_when_a_gun_wears_it) {
  TestFolder folder("store_lazy");
  folder.WriteCamo(kCamoA, SimpleCamo(64, 41));
  folder.WriteCamo(kCamoB, SimpleCamo(64, 42));
  CountingTextureMaker maker;
  StoreDriver driver(&maker, folder.path());
  for (int frame = 0; frame < 50; ++frame) driver.Frame({});
  CHECK(run, maker.made_count() == 0);
  CHECK(run, driver.FramesUntilWorn({kCamoA}));
  CHECK(run, maker.made_count() == 1 && maker.live().size() == 1);   // B was never read
  const StoreCounts counts = driver.store().counts();
  CHECK(run, counts.made == 1 && counts.refused == 0 && counts.waiting == 0);
  CHECK(run, counts.live_bytes == maker.live_bytes());
}

// What this is all for: the full-size picture reaches the renderer, as the blocks it was stored in.
TEST_CASE(the_renderer_gets_the_full_size_picture) {
  TestFolder folder("store_full_size");
  folder.WriteCamo(kCamoA, SimpleCamo(2048, 43, PixelFormat::Bc1));
  CountingTextureMaker maker;
  StoreDriver driver(&maker, folder.path());
  CHECK(run, driver.FramesUntilWorn({kCamoA}));
  CHECK(run, maker.live().size() == 1);
  if (maker.live().size() != 1) return;
  const CountingTextureMaker::Made& made = maker.live().begin()->second;
  CHECK(run, made.blocks && made.format == PixelFormat::Bc1);
  CHECK(run, made.width == 2048 && made.height == 2048 && made.levels.size() == 12);
  // The log says what the renderer was given.
  CHECK(run, driver.log().size() == 1);
  if (driver.log().size() != 1) return;
  CHECK(run, driver.log()[0] == kCamoA + " loaded: 2048 x 2048 as BC1 blocks, 12 levels, 2.7 MB");
}

TEST_CASE(the_players_size_cap_and_the_gpus_limit_both_hold) {
  TestFolder folder("store_cap");
  folder.WriteCamo(kCamoA, SimpleCamo(512, 44));
  CountingTextureMaker maker;
  maker.largest_side = 256;
  StoreDriver driver(&maker, folder.path());
  CHECK(run, driver.FramesUntilWorn({kCamoA}));
  CHECK(run, maker.live().size() == 1 && maker.live().begin()->second.width == 256);   // the GPU's limit

  // The player lowers the cap: the camo is given back and made again, smaller.
  driver.settings.largest_side = 64;
  driver.Frame({kCamoA});
  CHECK(run, maker.live().empty() && maker.freed_count() == 1);
  CHECK(run, driver.FramesUntilWorn({kCamoA}));
  CHECK(run, maker.live().size() == 1 && maker.live().begin()->second.width == 64);

  // A cap above the GPU's limit changes nothing: the limit still holds.
  driver.settings.largest_side = 4096;
  CHECK(run, driver.FramesUntilWorn({kCamoA}));
  CHECK(run, maker.live().size() == 1 && maker.live().begin()->second.width == 256);
  CHECK(run, maker.wrong_frees() == 0);
}

TEST_CASE(an_unworn_camo_stays_while_the_cache_has_room) {
  TestFolder folder("store_cache");
  folder.WriteCamo(kCamoA, SimpleCamo(64, 45));
  folder.WriteCamo(kCamoB, SimpleCamo(64, 46));
  folder.WriteCamo(kCamoC, SimpleCamo(64, 47));
  CountingTextureMaker maker;
  StoreDriver driver(&maker, folder.path());
  driver.settings.cache_bytes = 1 << 30;
  CHECK(run, driver.FramesUntilWorn({kCamoA}));
  const uint64_t one_camo = maker.live_bytes();
  CHECK(run, driver.FramesUntilWorn({kCamoB}));
  CHECK(run, driver.FramesUntilWorn({kCamoC}));
  for (int frame = 0; frame < 10; ++frame) driver.Frame({kCamoC});
  CHECK(run, maker.live().size() == 3 && maker.freed_count() == 0);
  // Switching back to a cached camo needs no reading: it is there in the very next frame.
  const uint32_t made_before = maker.made_count();
  driver.Frame({kCamoA});
  CHECK(run, driver.Frame({kCamoA})[0] != nullptr && maker.made_count() == made_before);

  // The cache shrinks to one camo's size: of the two unworn ones (B and C), the one unworn longest (B) goes.
  driver.settings.cache_bytes = one_camo;
  driver.Frame({kCamoA});
  CHECK(run, maker.live().size() == 2 && maker.freed_count() == 1);
  CHECK(run, driver.Frame({kCamoA, kCamoC})[1] != nullptr);   // C is still there
  CHECK(run, driver.store().counts().given_back == 1);
  CHECK(run, std::count_if(driver.log().begin(), driver.log().end(), [](const std::string& line) {
               return line.find(" given back: ") != std::string::npos;
             }) == 1);

  // No cache at all: only what is worn stays.
  driver.settings.cache_bytes = 0;
  driver.Frame({kCamoA});
  driver.Frame({kCamoA});
  CHECK(run, maker.live().size() == 1 && maker.live_bytes() == one_camo);
  CHECK(run, maker.wrong_frees() == 0);
}

// A worn camo is never given back, however small the cache.
TEST_CASE(worn_camos_are_kept_whatever_the_cache_size) {
  TestFolder folder("store_worn");
  folder.WriteCamo(kCamoA, SimpleCamo(64, 48));
  folder.WriteCamo(kCamoB, SimpleCamo(64, 49));
  CountingTextureMaker maker;
  StoreDriver driver(&maker, folder.path());
  driver.settings.cache_bytes = 0;
  CHECK(run, driver.FramesUntilWorn({kCamoA, kCamoB}));
  for (int frame = 0; frame < 100; ++frame) {
    const auto camos = driver.Frame({kCamoA, kCamoB});
    CHECK(run, camos[0] && camos[1]);
  }
  CHECK(run, maker.freed_count() == 0 && maker.made_count() == 2);
}

// Uploads take a share of each frame's real time: many small frames a second get one texture each, a long frame gets
// many, and the camo shows only when all its frames are there.
TEST_CASE(uploads_are_paced_by_real_time_at_every_frame_rate) {
  TestFolder folder("store_pacing");
  const uint32_t frames = 40;
  folder.WriteCamo(kCamoA, FlipBookCamo(frames, 256, 10.0f, 0.0f));   // 256 x 256 plain pixels: about 0.33 MB a frame
  for (double frames_a_second : {5.0, 10.0, 20.0, 30.0, 60.0, 144.0, 1000.0}) {
    CountingTextureMaker maker;
    StoreDriver driver(&maker, folder.path());
    driver.seconds_a_frame = 1.0 / frames_a_second;
    const double allowance = driver.seconds_a_frame / 20.0 * 4.0 * 1024 * 1024 * 1024;
    uint32_t made_before = 0, frames_with_uploads = 0;
    bool shown_early = false, paced = true;
    const bool ready = driver.FramesUntil({kCamoA}, [&] {
      const uint32_t made_now = maker.made_count() - made_before;
      uint64_t bytes_now = 0;
      for (uint32_t texture = made_before; texture < maker.made_count(); ++texture)
        bytes_now += maker.made_bytes_in_order()[texture];
      if (made_now) ++frames_with_uploads;
      paced = paced && (made_now <= 1 || double(bytes_now) <= allowance);
      made_before = maker.made_count();
      const bool shown = driver.store().Wear(kCamoA) != nullptr;
      shown_early = shown_early || (shown && maker.made_count() < frames);
      return shown;
    });
    CHECK(run, ready && paced && !shown_early);
    CHECK(run, maker.made_count() == frames && maker.live().size() == frames);
    // What one frame may take: all of them at 5 frames a second, one at 1000.
    const uint64_t one_texture = maker.made_bytes_in_order()[0];
    const uint32_t a_frame = std::max<uint32_t>(1, uint32_t(allowance / double(one_texture)));
    const uint32_t expected_frames = (frames + a_frame - 1) / a_frame;
    CHECK(run, frames_with_uploads == expected_frames);
  }
}

// The same real time moves a camo the same way at every frame rate, measured from when it first shows.
TEST_CASE(a_live_camo_moves_by_real_time_at_every_frame_rate) {
  TestFolder folder("store_motion");
  folder.WriteCamo(kCamoA, FlipBookCamo(6, 8, 4.0f, 0.3f));
  for (double frames_a_second : {5.0, 10.0, 20.0, 30.0, 60.0, 144.0, 1000.0}) {
    CountingTextureMaker maker;
    StoreDriver driver(&maker, folder.path());
    driver.seconds_a_frame = 1.0 / frames_a_second;
    CHECK(run, driver.FramesUntilWorn({kCamoA}));
    const long steps = std::lround(10.1 * frames_a_second);
    driver.seconds_a_frame = 10.1 / double(steps);
    const LiveCamo* camo = nullptr;
    for (long step = 0; step < steps; ++step) camo = driver.Frame({kCamoA})[0];
    CHECK(run, camo != nullptr);
    if (!camo) continue;
    CHECK(run, std::fabs(camo->LayerNow().pattern.right - 0.03f) < 1e-4f);
    CHECK(run, camo->motion.frame() == 4);
    // The texture drawn is the fifth frame's.
    CHECK(run, camo->ColourNow() == camo->maps.colour_frames[4] && camo->LayerNow().colour == camo->ColourNow());
  }
}

// The debug motion log: place against real time, the same whatever the frame rate.
TEST_CASE(the_motion_log_gives_place_against_real_time) {
  TestFolder folder("store_motion_log");
  folder.WriteCamo(kCamoA, FlipBookCamo(6, 8, 4.0f, 0.3f));
  folder.WriteCamo(kCamoB, SimpleCamo(16, 77));   // does not move: no lines
  for (double frames_a_second : {5.0, 10.0, 20.0, 30.0, 60.0, 144.0, 1000.0}) {
    CountingTextureMaker maker;
    StoreDriver driver(&maker, folder.path());
    driver.settings.log_motion = true;
    driver.settings.speed_scale = 0.5;
    driver.seconds_a_frame = 1.0 / frames_a_second;
    CHECK(run, driver.FramesUntilWorn({kCamoA, kCamoB}));
    const long steps = std::lround(3.5 * frames_a_second);
    for (long step = 0; step < steps; ++step) driver.Frame({kCamoA, kCamoB});
    int lines = 0;
    double seconds_before = 0;
    unsigned long long drawn_before = 0;
    for (const std::string& line : driver.log()) {
      double seconds = 0, offset_u = 0, offset_v = 0, speed = 0;
      unsigned frame = 0, frame_count = 0;
      unsigned long long drawn = 0;
      char id[64] = "";
      if (std::sscanf(line.c_str(), "%63s moving: %lf s, offset %lf %lf, frame %u of %u, speed %lf, drawn frame %llu",
                      id, &seconds, &offset_u, &offset_v, &frame, &frame_count, &speed, &drawn) != 8)
        continue;
      // Two lines give the frame rate the camo moved at: frames drawn between them over the time between them.
      if (++lines > 1)
        CHECK(run, std::fabs(double(drawn - drawn_before) * driver.seconds_a_frame - (seconds - seconds_before)) <
                            2e-4);
      seconds_before = seconds, drawn_before = drawn;
      CHECK(run, id == kCamoA && frame_count == 6 && speed == 0.5);
      // Half speed: 0.15 pattern widths and 2 frames for each second of real time.
      CHECK(run, std::fabs(offset_u - std::fmod(0.15 * seconds, 1.0)) < 2e-4);
      // (a frame boundary can fall within the four decimals a line prints the time with)
      const double frame_position = std::fmod(2.0 * seconds, 6.0);
      const bool near_a_boundary = std::fabs(frame_position - std::round(frame_position)) < 1e-3;
      CHECK(run, near_a_boundary || frame == unsigned(frame_position));
    }
    CHECK(run, lines >= 3);   // one a second, over three and a half seconds and the frames spent loading
  }
}

TEST_CASE(the_speed_setting_reaches_the_motion) {
  TestFolder folder("store_speed");
  folder.WriteCamo(kCamoA, FlipBookCamo(6, 8, 4.0f, 0.3f));
  CountingTextureMaker maker;
  StoreDriver driver(&maker, folder.path());
  driver.settings.speed_scale = 0.0;
  CHECK(run, driver.FramesUntilWorn({kCamoA}));
  const LiveCamo* camo = nullptr;
  for (int frame = 0; frame < 100; ++frame) camo = driver.Frame({kCamoA})[0];
  CHECK(run, camo && camo->LayerNow().pattern.right == 0.0f && camo->motion.frame() == 0);
}

// A still picture with a shine and a glow: the glow's two copies slide behind it.
std::vector<uint8_t> GlowingCamo() {
  CamoFileBuilder builder;
  builder.version = 4;
  builder.speeds.glow_first = {0.02f, 0.12f}, builder.speeds.glow_second = {0.24f, -0.06f};
  builder.maps.push_back(TestPictures::Map(MapKind::Colour, PixelFormat::Bc3, 32, 32, 6, 70));
  builder.maps.push_back(TestPictures::Map(MapKind::Specular, PixelFormat::Bc3, 32, 32, 6, 71));
  builder.maps.push_back(TestPictures::Map(MapKind::Glow, PixelFormat::Bc1, 64, 64, 7, 72));
  return builder.Bytes();
}

TEST_CASE(every_map_of_a_camo_becomes_a_texture_and_is_given_back) {
  TestFolder folder("store_every_map");
  folder.WriteCamo(kCamoA, GlowingCamo());
  CountingTextureMaker maker;
  StoreDriver driver(&maker, folder.path());
  driver.settings.cache_bytes = 0;
  CHECK(run, driver.FramesUntilWorn({kCamoA}));
  CHECK(run, maker.made_count() == 3 && maker.live().size() == 3);
  const LiveCamo* camo = driver.Frame({kCamoA})[0];
  CHECK(run, camo != nullptr);
  if (!camo) return;
  const CamoLayer layer = camo->LayerNow();
  const auto width_of = [&](uint32_t texture) {
    const auto made = maker.live().find(texture);
    return made == maker.live().end() ? 0u : made->second.width;
  };
  CHECK(run, width_of(layer.colour) == 32 && width_of(layer.specular) == 32 && width_of(layer.glow) == 64);
  CHECK(run, layer.colour != layer.specular && layer.environment == 0 && !layer.is_paint);
  CHECK(run, camo->bytes == maker.live_bytes() && driver.store().counts().live_bytes == maker.live_bytes());
  // No gun wears it any more and nothing may be cached: all three go back, each once.
  driver.Frame({});
  driver.Frame({});
  CHECK(run, maker.live().empty() && maker.freed_count() == 3 && maker.wrong_frees() == 0);
}

// The glow's two copies slide by real time, each at its own speed and in its own direction, at every frame rate.
TEST_CASE(a_glow_moves_by_real_time_at_every_frame_rate) {
  TestFolder folder("store_glow");
  folder.WriteCamo(kCamoA, GlowingCamo());
  for (double frames_a_second : {5.0, 10.0, 20.0, 30.0, 60.0, 144.0, 1000.0}) {
    CountingTextureMaker maker;
    StoreDriver driver(&maker, folder.path());
    driver.settings.log_motion = true;
    driver.seconds_a_frame = 1.0 / frames_a_second;
    CHECK(run, driver.FramesUntilWorn({kCamoA}));
    const long steps = std::lround(10.1 * frames_a_second);
    driver.seconds_a_frame = 10.1 / double(steps);
    const LiveCamo* camo = nullptr;
    for (long step = 0; step < steps; ++step) camo = driver.Frame({kCamoA})[0];
    CHECK(run, camo != nullptr);
    if (!camo) continue;
    const CamoLayer layer = camo->LayerNow();
    CHECK(run, layer.pattern.right == 0.0f && layer.pattern.down == 0.0f);
    CHECK(run, std::fabs(layer.glow_first.right - 0.202f) < 1e-4f && std::fabs(layer.glow_first.down - 0.212f) < 1e-4f);
    CHECK(run, std::fabs(layer.glow_second.right - 0.424f) < 1e-4f &&
                        std::fabs(layer.glow_second.down - -0.606f) < 1e-4f);
    // The debug motion log names both places.
    int lines = 0;
    for (const std::string& line : driver.log()) {
      double seconds = 0, first_right = 0, first_down = 0, second_right = 0, second_down = 0;
      const size_t glow = line.find(", glow at ");
      if (glow == std::string::npos ||
          std::sscanf(line.c_str(), "%*s moving: %lf s", &seconds) != 1 ||
          std::sscanf(line.c_str() + glow, ", glow at %lf %lf and %lf %lf", &first_right, &first_down, &second_right,
                      &second_down) != 4)
        continue;
      ++lines;
      CHECK(run, std::fabs(first_right - std::fmod(0.02 * seconds, 1.0)) < 2e-4);
      CHECK(run, std::fabs(first_down - std::fmod(0.12 * seconds, 1.0)) < 2e-4);
      CHECK(run, std::fabs(second_right - std::fmod(0.24 * seconds, 1.0)) < 2e-4);
      CHECK(run, std::fabs(second_down - std::fmod(-0.06 * seconds, 1.0)) < 2e-4);
    }
    CHECK(run, lines >= 9);   // one a second
  }
}

TEST_CASE(a_full_texture_table_is_waited_out) {
  TestFolder folder("store_table");
  folder.WriteCamo(kCamoA, SimpleCamo(64, 50));
  folder.WriteCamo(kCamoB, FlipBookCamo(3, 8, 4.0f, 0.0f));
  CountingTextureMaker maker;
  maker.table_room = 3;   // room for A and two of B's three frames
  StoreDriver driver(&maker, folder.path());
  driver.settings.cache_bytes = 0;
  CHECK(run, driver.FramesUntilWorn({kCamoA}));
  CHECK(run, driver.FramesUntil({kCamoA, kCamoB}, [&] { return maker.freed_count() == 2; }));
  // B didn't fit: the two frames it had made were given back, and it is not tried again while nothing changes.
  CHECK(run, maker.live().size() == 1 && maker.freed_count() == 2);
  const uint32_t made_before = maker.made_count();
  for (int frame = 0; frame < 50; ++frame) CHECK(run, driver.Frame({kCamoA, kCamoB})[1] == nullptr);
  CHECK(run, maker.made_count() == made_before);
  CHECK(run, std::count_if(driver.log().begin(), driver.log().end(), [](const std::string& line) {
               return line.find("no room") != std::string::npos;
             }) == 1);
  CHECK(run, driver.store().counts().refused == 0);

  // A stops being worn and is given back (no cache): now there is room, and B loads.
  CHECK(run, driver.FramesUntilWorn({kCamoB}));
  CHECK(run, maker.live().size() == 3 && maker.wrong_frees() == 0);
}

TEST_CASE(a_gpu_that_refuses_blocks_gets_plain_pixels) {
  TestFolder folder("store_blocks_refused");
  folder.WriteCamo(kCamoA, SimpleCamo(64, 51));
  folder.WriteCamo(kCamoB, SimpleCamo(64, 52));
  CountingTextureMaker maker;
  maker.refuse_blocks = true;   // says it takes blocks, then refuses them
  StoreDriver driver(&maker, folder.path());
  CHECK(run, driver.FramesUntilWorn({kCamoA}));
  CHECK(run, maker.live().size() == 1 && !maker.live().begin()->second.blocks);
  CHECK(run, maker.live().begin()->second.width == 64);   // still full size
  CHECK(run, driver.FramesUntilWorn({kCamoA, kCamoB}));
  CHECK(run, maker.live().size() == 2);
  CHECK(run, std::count_if(driver.log().begin(), driver.log().end(), [](const std::string& line) {
               return line.find("refused a block texture") != std::string::npos;
             }) == 1);
  CHECK(run, driver.store().counts().refused == 0 && maker.wrong_frees() == 0);
}

TEST_CASE(a_store_says_which_files_it_refused) {
  TestFolder folder("store_refused");
  folder.WriteCamo(kCamoA, SimpleCamo(64, 55));
  folder.WriteCamo(kCamoB, {1, 2, 3});
  CountingTextureMaker maker;
  StoreDriver driver(&maker, folder.path());
  CHECK(run, !driver.store().IsRefused(kCamoA) && !driver.store().IsRefused(kCamoB));   // not read yet
  CHECK(run, driver.FramesUntil({kCamoA, kCamoB}, [&] { return driver.store().IsRefused(kCamoB); }));
  CHECK(run, driver.FramesUntilWorn({kCamoA}) && !driver.store().IsRefused(kCamoA));
  driver.store().RetryRefused();
  driver.Frame({});
  CHECK(run, !driver.store().IsRefused(kCamoB));
}

TEST_CASE(files_changed_under_their_old_names_are_read_again) {
  TestFolder folder("store_read_again");
  folder.WriteCamo(kCamoA, SimpleCamo(64, 56));
  folder.WriteCamo(kCamoB, {1, 2, 3});
  CountingTextureMaker maker;
  StoreDriver driver(&maker, folder.path());
  CHECK(run, driver.FramesUntilWorn({kCamoA}));
  CHECK(run, driver.FramesUntil({kCamoA, kCamoB}, [&] { return driver.store().IsRefused(kCamoB); }));
  const uint64_t bytes_before = driver.store().counts().live_bytes;
  folder.WriteCamo(kCamoA, SimpleCamo(128, 57));
  folder.WriteCamo(kCamoB, SimpleCamo(32, 58));
  driver.store().ReadAgain();
  driver.Frame({});
  CHECK(run, maker.live().empty() && !driver.store().IsRefused(kCamoB));
  CHECK(run, driver.FramesUntilWorn({kCamoA, kCamoB}));
  driver.Frame({kCamoA, kCamoB});
  CHECK(run, driver.store().counts().live_bytes > bytes_before && maker.wrong_frees() == 0);
}

TEST_CASE(the_debug_switch_decodes_blocks_on_the_cpu) {
  TestFolder folder("store_cpu_blocks");
  folder.WriteCamo(kCamoA, SimpleCamo(64, 53));
  CountingTextureMaker maker;
  StoreDriver driver(&maker, folder.path());
  driver.settings.decode_blocks_on_cpu = true;
  CHECK(run, driver.FramesUntilWorn({kCamoA}));
  CHECK(run, maker.live().size() == 1 && !maker.live().begin()->second.blocks);
  driver.settings.decode_blocks_on_cpu = false;   // switched back: made again as blocks
  CHECK(run, driver.FramesUntil({kCamoA}, [&] {
    return maker.live().size() == 1 && maker.live().begin()->second.blocks;
  }));
}

TEST_CASE(a_file_that_cant_be_used_is_refused_once) {
  TestFolder folder("store_refused");
  std::vector<uint8_t> damaged = SimpleCamo(64, 54);
  damaged[70] ^= 0xFF;
  folder.WriteCamo(kCamoA, damaged);
  CountingTextureMaker maker;
  StoreDriver driver(&maker, folder.path());
  CHECK(run, driver.FramesUntil({kCamoA, kCamoB}, [&] { return driver.store().counts().refused == 2; }));
  for (int frame = 0; frame < 200; ++frame) driver.Frame({kCamoA, kCamoB});
  CHECK(run, driver.FramesUntilIdle({kCamoA, kCamoB}));
  CHECK(run, driver.store().counts().refused == 2 && driver.log().size() == 2);   // A damaged, B missing
  CHECK(run, maker.made_count() == 0);

  // The player imports again: the files are tried again, and the mended one loads.
  folder.WriteCamo(kCamoA, SimpleCamo(64, 54));
  driver.store().RetryRefused();
  CHECK(run, driver.FramesUntilWorn({kCamoA}));
  CHECK(run, driver.FramesUntil({kCamoA, kCamoB}, [&] { return driver.store().counts().refused == 3; }));
  CHECK(run, maker.made_count() == 1);
}

// A GPU short of memory for a very large camo: the camo steps down until it fits, instead of not showing at all.
TEST_CASE(a_camo_the_renderer_cant_hold_is_made_smaller) {
  TestFolder folder("store_step_down");
  folder.WriteCamo(kCamoA, SimpleCamo(1024, 55, PixelFormat::Bc1));
  CountingTextureMaker maker;
  maker.most_bytes_a_texture = 100 * 1024;   // room for 256 x 256 BC1 with its levels (43,704 bytes), not for 512
  StoreDriver driver(&maker, folder.path());
  CHECK(run, driver.FramesUntilWorn({kCamoA}));
  CHECK(run, maker.live().size() == 1);
  if (maker.live().size() != 1) return;
  CHECK(run, maker.live().begin()->second.width == 256 && maker.live().begin()->second.blocks);
  CHECK(run, driver.store().counts().refused == 0);
  auto lines_with = [&](const std::string& words) {
    return std::count_if(driver.log().begin(), driver.log().end(),
                         [&](const std::string& line) { return line.find(words) != std::string::npos; });
  };
  CHECK(run, lines_with("couldn't make a texture 1024 pixels a side; trying 512") == 1);
  CHECK(run, lines_with("couldn't make a texture 512 pixels a side; trying 256") == 1);
  CHECK(run, lines_with("loaded: 256 x 256 as BC1 blocks") == 1);

  // "Look again" forgets the smaller size: the full size is tried again, and fits once there is room.
  maker.most_bytes_a_texture = 0;
  driver.settings.cache_bytes = 0;
  CHECK(run, driver.FramesUntil({}, [&] { return maker.live().empty(); }));
  driver.store().RetryRefused();
  CHECK(run, driver.FramesUntilWorn({kCamoA}));
  CHECK(run, maker.live().size() == 1 && maker.live().begin()->second.width == 1024);
}

// A renderer that can make nothing at all: the camo is given up on after the smallest size, once.
TEST_CASE(a_camo_the_renderer_cant_make_at_any_size_is_refused) {
  TestFolder folder("store_never");
  folder.WriteCamo(kCamoA, SimpleCamo(16, 56, PixelFormat::Rgba8));
  CountingTextureMaker maker;
  maker.refuse_everything = true;
  StoreDriver driver(&maker, folder.path());
  CHECK(run, driver.FramesUntil({kCamoA}, [&] { return driver.store().counts().refused == 1; }));
  for (int frame = 0; frame < 100; ++frame) driver.Frame({kCamoA});
  CHECK(run, driver.store().counts().refused == 1 && maker.made_count() == 0);
  CHECK(run, driver.log().size() == 5);   // 16, 8, 4 and 2 tried smaller, then given up on at 1
  CHECK(run, driver.log().back() == kCamoA + ".c3camo is not used: the renderer couldn't make its texture");
}

TEST_CASE(a_new_level_forgets_every_texture_without_giving_any_back) {
  TestFolder folder("store_forget");
  folder.WriteCamo(kCamoA, SimpleCamo(64, 55));
  CountingTextureMaker maker;
  StoreDriver driver(&maker, folder.path());
  CHECK(run, driver.FramesUntilWorn({kCamoA}));
  maker.ForgetAll();          // the renderer dropped every texture ...
  driver.store().Forget();    // ... and tells the store
  CHECK(run, driver.Frame({kCamoA})[0] == nullptr);
  CHECK(run, driver.FramesUntilWorn({kCamoA}));
  CHECK(run, maker.live().size() == 1 && maker.freed_count() == 0 && maker.wrong_frees() == 0);
  CHECK(run, maker.made_count() == 2);
}

// A camo the player moved on from while it was being read is loaded only if the cache has room for it.
TEST_CASE(a_camo_no_longer_worn_is_not_loaded_into_a_full_cache) {
  TestFolder folder("store_stale");
  folder.WriteCamo(kCamoA, SimpleCamo(256, 56));
  for (uint64_t cache_bytes : {uint64_t(0), uint64_t(1) << 30}) {
    CountingTextureMaker maker;
    StoreDriver driver(&maker, folder.path());
    driver.settings.cache_bytes = cache_bytes;
    driver.Frame({kCamoA});   // worn in one frame only
    CHECK(run, driver.FramesUntil({}, [&] { return driver.frames() > 3 && driver.store().counts().waiting == 0; }));
    CHECK(run, maker.made_count() == (cache_bytes ? 1u : 0u));
    CHECK(run, driver.store().counts().refused == 0);
    // Worn again, it loads (or is there already).
    CHECK(run, driver.FramesUntilWorn({kCamoA}));
    CHECK(run, maker.live().size() == 1);
  }
}

// Many camos asked for at once all arrive, and memory matches what the renderer holds.
TEST_CASE(many_camos_at_once_all_arrive) {
  TestFolder folder("store_many");
  std::vector<std::string> ids;
  for (int camo = 0; camo < 80; ++camo) {
    char id[32];
    std::snprintf(id, sizeof id, "camo_%012x", camo + 1);
    ids.push_back(id);
    folder.WriteCamo(id, SimpleCamo(32, 60 + camo, camo % 2 ? PixelFormat::Bc1 : PixelFormat::Bc7));
  }
  CountingTextureMaker maker;
  StoreDriver driver(&maker, folder.path());
  CHECK(run, driver.FramesUntilWorn(ids));   // more than the reading queue holds at once (64)
  CHECK(run, maker.live().size() == 80 && maker.made_count() == 80);
  driver.Frame(ids);
  CHECK(run, driver.store().counts().live_bytes == maker.live_bytes());
  uint64_t total = 0;
  for (const LiveCamo* camo : driver.Frame(ids)) total += BytesOf(camo);
  CHECK(run, total == maker.live_bytes());
}

}  // namespace
}  // namespace cod3::camo::tests
