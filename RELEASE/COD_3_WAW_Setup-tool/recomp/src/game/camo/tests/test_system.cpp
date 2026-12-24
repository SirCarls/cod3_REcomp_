// The whole camo system as the game uses it: settings in at the start of a frame, a layer out for each gun drawn.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <string>
#include <thread>

#include "camo_file_builder.h"
#include "counting_texture_maker.h"
#include "game/camo/camo_system.h"
#include "test_folder.h"
#include "test_kit.h"

namespace cod3::camo::tests {
namespace {

const std::string kTiger = "camo_111111111111", kGold = "camo_222222222222";

std::vector<uint8_t> FlatCamo(uint8_t red, uint8_t green, uint8_t blue, float crawl_u, float scale) {
  CamoFileBuilder builder;
  builder.crawl_u = crawl_u, builder.scale = scale;
  builder.maps.push_back(TestPictures::MapOf(MapKind::Colour, PixelFormat::Rgba8,
                                             TestPictures::Flat(16, 16, red, green, blue), 16, 16, 1));
  return builder.Bytes();
}

// A folder with two camos and their list, a counting renderer, and a system over both.
struct SystemUnderTest {
  TestFolder folder{"system"};
  CountingTextureMaker maker;
  std::vector<std::string> log;
  CamoSettings settings;
  std::unique_ptr<CamoSystem> system;

  SystemUnderTest() {
    folder.WriteCamo(kTiger, FlatCamo(255, 102, 0, 0.5f, 2.0f));
    folder.WriteCamo(kGold, FlatCamo(204, 204, 51, 0.0f, 1.0f));
    folder.WriteText("index.tsv", kTiger + "\tTiger\n" + kGold + "\tGold\n");
    system = std::make_unique<CamoSystem>(&maker, folder.path(), [this](const std::string& line) { log.push_back(line); });
    settings.store.cache_bytes = 64 << 20;
  }

  // Frames of a sixtieth of a second, the gun asked for in each, until its layer comes (a few seconds at most).
  bool FramesUntilLayer(int player, const std::string& weapon, GunLayer* layer) {
    for (int frame = 0; frame < 5000; ++frame) {
      system->BeginFrame(settings, 1.0 / 60.0);
      if (system->LayerFor(player, weapon, layer)) return true;
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return false;
  }
};

TEST_CASE(a_gun_gets_the_layer_of_its_chosen_camo) {
  SystemUnderTest test;
  test.settings.choices_text = "p1 springfield=" + kTiger + "; p1 *=" + kGold;
  test.settings.strength = 0.75f;
  GunLayer layer;
  CHECK(run, test.FramesUntilLayer(1, "springfield", &layer));
  CHECK(run, layer.colour_texture != 0 && test.maker.live().count(layer.colour_texture) == 1);
  CHECK(run, std::fabs(layer.mean.red - 1.0f) < 1e-5f && std::fabs(layer.mean.green - 0.4f) < 1e-5f &&
                      layer.mean.blue == 0.0f);
  CHECK(run, layer.scale == 2.0f && layer.strength == 0.75f);

  // The crawl follows real time: half a pattern width a second.
  const float offset_before = layer.offset_u;
  for (int frame = 0; frame < 30; ++frame) test.system->BeginFrame(test.settings, 0.01);
  CHECK(run, test.system->LayerFor(1, "springfield", &layer));
  CHECK(run, std::fabs((layer.offset_u - offset_before) - 0.15f) < 1e-4f);

  // Another gun of the same player wears the every-gun choice; another player has no choice.
  GunLayer other;
  CHECK(run, test.FramesUntilLayer(1, "garand", &other));
  CHECK(run, other.colour_texture != layer.colour_texture && other.scale == 1.0f);
  test.system->BeginFrame(test.settings, 1.0 / 60.0);
  CHECK(run, !test.system->LayerFor(2, "garand", &other));
  CHECK(run, test.maker.made_count() == 2);

  // The log says once which gun wears which camo, however many frames draw it.
  auto lines_saying = [&](const std::string& words) {
    return std::count(test.log.begin(), test.log.end(), words);
  };
  CHECK(run, lines_saying("player 1: springfield wears " + kTiger) == 1);
  CHECK(run, lines_saying("player 1: garand wears " + kGold) == 1);
  // The gun's name, as a choice must spell it, is said once too.
  CHECK(run, lines_saying("first-person gun seen: springfield (the name its camo choice uses)") == 1);
  CHECK(run, lines_saying("first-person gun seen: garand (the name its camo choice uses)") == 1);
  CHECK(run, test.log.size() == 6);   // those four and the two "loaded" lines
}

TEST_CASE(without_a_choice_nothing_is_read_or_drawn) {
  SystemUnderTest test;
  GunLayer layer;
  for (int frame = 0; frame < 100; ++frame) {
    test.system->BeginFrame(test.settings, 1.0 / 60.0);
    CHECK(run, !test.system->LayerFor(1, "springfield", &layer));
  }
  CHECK(run, test.maker.made_count() == 0 && test.system->counts().waiting == 0);
}

TEST_CASE(the_switch_and_the_strength_turn_the_layer_off) {
  SystemUnderTest test;
  test.settings.choices_text = "p1 *=" + kTiger;
  GunLayer layer;
  test.settings.on = false;
  for (int frame = 0; frame < 50; ++frame) {
    test.system->BeginFrame(test.settings, 1.0 / 60.0);
    CHECK(run, !test.system->LayerFor(1, "springfield", &layer));
  }
  test.settings.on = true, test.settings.strength = 0.0f;
  for (int frame = 0; frame < 50; ++frame) {
    test.system->BeginFrame(test.settings, 1.0 / 60.0);
    CHECK(run, !test.system->LayerFor(1, "springfield", &layer));
  }
  CHECK(run, test.maker.made_count() == 0);   // a camo that can't show is not even read
  test.settings.strength = 5.0f;                   // out of range: held to 1
  CHECK(run, test.FramesUntilLayer(1, "springfield", &layer) && layer.strength == 1.0f);
}

// A choice made in the menu while a frame is being drawn takes effect at the next frame's start, never in between.
TEST_CASE(a_choice_changes_only_at_the_start_of_a_frame) {
  SystemUnderTest test;
  test.settings.choices_text = "p1 *=" + kTiger;
  GunLayer tiger, gold, layer;
  CHECK(run, test.FramesUntilLayer(1, "springfield", &tiger));
  test.settings.choices_text = "p1 *=" + kGold;   // the menu's thread writes the setting ...
  CHECK(run, test.system->LayerFor(1, "springfield", &layer) && layer.colour_texture == tiger.colour_texture);
  CHECK(run, test.FramesUntilLayer(1, "springfield", &gold));   // ... and the next frames see it
  CHECK(run, gold.colour_texture != tiger.colour_texture);
  // Switching back is instant while the first camo is still cached.
  test.settings.choices_text = "p1 *=" + kTiger;
  test.system->BeginFrame(test.settings, 1.0 / 60.0);
  CHECK(run, test.system->LayerFor(1, "springfield", &layer) && layer.colour_texture == tiger.colour_texture);
}

TEST_CASE(wrong_questions_get_no_layer) {
  SystemUnderTest test;
  test.settings.choices_text = "p1 *=" + kTiger;
  GunLayer layer;
  CHECK(run, test.FramesUntilLayer(1, "springfield", &layer));
  CHECK(run, !test.system->LayerFor(0, "springfield", &layer));
  CHECK(run, !test.system->LayerFor(5, "springfield", &layer));
  CHECK(run, !test.system->LayerFor(1, "", &layer));
  CHECK(run, !test.system->LayerFor(1, std::string(65, 'a'), &layer));
  CHECK(run, !test.system->LayerFor(1, "springfield", nullptr));
  // A gun whose name the menu couldn't offer still wears the every-gun choice, as it always did.
  CHECK(run, test.system->LayerFor(1, "odd-name.1", &layer));
}

TEST_CASE(the_menu_sees_the_list_and_the_guns_drawn) {
  SystemUnderTest test;
  CHECK(run, test.system->List()->size() == 2 && test.system->List()->at(1).name == "Gold");
  GunLayer layer;
  test.system->BeginFrame(test.settings, 1.0 / 60.0);
  test.system->LayerFor(1, "springfield", &layer);
  test.system->LayerFor(2, "bar", &layer);
  test.system->LayerFor(1, "springfield", &layer);
  test.system->LayerFor(1, "*", &layer);
  test.system->LayerFor(1, "odd-name.1", &layer);
  const std::vector<std::string> guns = test.system->GunsSeen();
  CHECK(run, guns == std::vector<std::string>({"bar", "springfield"}));

  test.folder.WriteText("index.tsv", kGold + "\tGold only\n");
  CHECK(run, test.system->List()->size() == 2);   // read once ...
  test.system->Rescan();                              // ... until the menu's "Look again"
  CHECK(run, test.system->List()->size() == 1 && test.system->List()->at(0).name == "Gold only");
  CHECK(run, test.system->folder() == test.folder.path());
}

// The menu's thread and the drawing thread use the system at the same time.
TEST_CASE(the_menu_can_ask_while_frames_are_drawn) {
  SystemUnderTest test;
  test.settings.choices_text = "p1 *=" + kTiger + "; p2 *=" + kGold;
  std::atomic<bool> stop{false};
  size_t listed = 0;
  std::thread menu([&] {
    while (!stop) {
      listed += test.system->List()->size() + test.system->GunsSeen().size() + test.system->counts().made;
      test.system->Rescan();
    }
  });
  GunLayer layer;
  bool both = false;
  for (int frame = 0; frame < 3000 && !both; ++frame) {
    test.system->BeginFrame(test.settings, 1.0 / 144.0);
    const bool first = test.system->LayerFor(1, "springfield", &layer);
    both = test.system->LayerFor(2, "garand", &layer) && first;
    if (frame % 50 == 49) test.system->Forget(), test.maker.ForgetAll();   // a new level now and then
    std::this_thread::sleep_for(std::chrono::microseconds(200));
  }
  stop = true;
  menu.join();
  CHECK(run, both && listed > 0);
  CHECK(run, test.maker.wrong_frees() == 0);
}

}  // namespace
}  // namespace cod3::camo::tests
