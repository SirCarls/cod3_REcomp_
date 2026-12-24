// The gloves as the game uses them: settings in at the start of a frame, surfaces out for each player's arms.
#include <atomic>
#include <chrono>
#include <cmath>
#include <string>
#include <thread>
#include <vector>

#include "gloves_under_test.h"
#include "test_kit.h"

namespace cod3::gloves::tests {
namespace {

const std::string kMarine = "marine_arms_0a1b2c3d", kSeal = "seal_arms_4e5f6071", kSpy = "spy_arms_89abcdef";

Vec3 PlaceOf(const DrawnCorner& corner) { return {corner.place[0], corner.place[1], corner.place[2]}; }

// Skeletons like the multiplayer's, and one with its arms in the other order.
SkeletonShape FewBones() {
  SkeletonShape shape;
  shape.few_fingers = true, shape.twist_bones = false;
  return shape;
}
SkeletonShape RightArmFirst() {
  SkeletonShape shape;
  shape.right_arm_first = true;
  return shape;
}

}  // namespace

TEST_CASE(without_a_choice_the_games_own_arms_stay) {
  GlovesUnderTest test;
  test.WriteArms(kMarine);
  const MadeUpGameArms game(1);
  for (int frame = 0; frame < 20; ++frame) {
    test.BeginFrame();
    CHECK(run, !test.system->AnyoneWearsArms());
    CHECK(run, test.system->Draw(1, "garand", test.Arms(), game, 100, &test.drawn) == Instead::GamesOwn);
  }
  CHECK(run, test.drawn.empty() && test.meshes.live().empty() && test.textures.made_count() == 0 && test.log.empty());
}

TEST_CASE(chosen_arms_are_worn_with_all_their_pictures) {
  GlovesUnderTest test;
  test.WriteArms(kMarine);
  test.settings.choices_text = "p1 *=" + kMarine;
  const MadeUpGameArms game(1);
  test.BeginFrame();
  CHECK(run, test.system->AnyoneWearsArms());
  // Not in memory yet: the game's own arms are drawn, never none.
  CHECK(run, test.system->Draw(1, "garand", test.Arms(), game, 100, &test.drawn) == Instead::GamesOwn && test.drawn.empty());
  CHECK(run, test.FramesUntilWorn(1, "garand", game, kMarine));
  CHECK(run, test.drawn.size() == 1);
  if (test.drawn.empty()) return;
  const WornSurface surface = test.drawn[0];
  const uint32_t colour = surface.picture.colour;
  CHECK(run, test.textures.live().count(colour) == 1 && test.textures.live().count(surface.normal) == 1 &&
                 test.textures.live().count(surface.shine) == 1);
  CHECK(run, colour != surface.normal && surface.normal != surface.shine && surface.look == ArmsLook::Solid);
  CHECK(run, !surface.picture.glow && !surface.picture.is_paint);
  // The skeleton is the arms' own shape, so at rest the corners stand where the file has them.
  const ArmsModel made = MadeUpArms::Of({});
  const std::vector<DrawnCorner>& corners = test.meshes.CornersOf(surface.corners);
  CHECK(run, corners.size() == made.surfaces[0].corners.size());
  for (size_t k = 0; k < corners.size(); ++k) {
    const float* place = made.surfaces[0].corners[k].place;
    CHECK(run, (PlaceOf(corners[k]) - Vec3{place[0], place[1], place[2]}).Length() < 1e-4);
  }
  CHECK(run, test.meshes.live().at(surface.mesh).triangles == made.surfaces[0].triangles);
  // It is said once in the log, however many frames draw it, and the skeleton is read once.
  for (int frame = 0; frame < 5; ++frame) CHECK(run, test.FramesUntilWorn(1, "garand", game, kMarine));
  CHECK(run, test.LinesSaying("player 1: garand wears " + kMarine) == 1 && game.bones_read == 1);
}

TEST_CASE(every_player_and_gun_has_its_own_arms) {
  GlovesUnderTest test;
  test.WriteArms(kMarine), test.WriteArms(kSeal), test.WriteArms(kSpy);
  test.settings.choices_text = "p1 *=" + kMarine + "; p1 garand=" + kSeal + "; p2 garand=" + kSpy;
  const MadeUpGameArms first(1), second(2, FewBones());
  CHECK(run, test.FramesUntilWorn(1, "thompson", first, kMarine));
  CHECK(run, test.FramesUntilWorn(1, "garand", first, kSeal));       // the gun was switched in the middle of the game
  CHECK(run, test.FramesUntilWorn(1, "", first, kMarine));           // no gun in the hands: the choice for all guns
  CHECK(run, test.FramesUntilWorn(2, "garand", second, kSpy));
  test.BeginFrame();
  CHECK(run, test.system->Draw(2, "thompson", test.Arms(), second, 100, &test.drawn) == Instead::GamesOwn);
  // Both players in one frame, each with their own arms in their own pose.
  test.BeginFrame();
  std::vector<WornSurface> one, other;
  CHECK(run, test.system->Draw(1, "garand", test.Arms(100), first, 100, &one) == Instead::Ours);
  CHECK(run, test.system->Draw(2, "garand", test.Arms(200), second, 100, &other) == Instead::Ours);
  CHECK(run, test.MadeUpOf(one) == kSeal && test.MadeUpOf(other) == kSpy);
  for (int player : {0, 5, -1})
    CHECK(run, test.system->Draw(player, "garand", test.Arms(300), first, 100, &one) == Instead::GamesOwn);
}

TEST_CASE(new_arms_take_over_only_when_they_are_ready) {
  GlovesUnderTest test;
  test.WriteArms(kMarine), test.WriteArms(kSeal);
  test.settings.choices_text = "p1 *=" + kMarine;
  const MadeUpGameArms game(1);
  CHECK(run, test.FramesUntilWorn(1, "garand", game, kMarine));
  test.settings.choices_text = "p1 *=" + kSeal;
  bool seal = false;
  for (int frame = 0; frame < 5000 && !seal; ++frame) {
    test.BeginFrame();
    test.drawn.clear();
    CHECK(run, test.system->Draw(1, "garand", test.Arms(), game, 100, &test.drawn) == Instead::Ours);   // never bare
    seal = test.MadeUpOf(test.drawn) == kSeal;
    CHECK(run, seal || test.MadeUpOf(test.drawn) == kMarine);
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  CHECK(run, seal);
  test.settings.choices_text = "";                          // back to the game's own, at once
  test.BeginFrame();
  CHECK(run, test.system->Draw(1, "garand", test.Arms(), game, 100, &test.drawn) == Instead::GamesOwn);
  test.settings.choices_text = "p1 *=" + kMarine;           // and on again at once: the pair is still in memory
  test.BeginFrame();
  test.drawn.clear();
  CHECK(run, test.system->Draw(1, "garand", test.Arms(), game, 100, &test.drawn) == Instead::Ours);
  test.settings.on = false;
  test.BeginFrame();
  CHECK(run, !test.system->AnyoneWearsArms());
  CHECK(run, test.system->Draw(1, "garand", test.Arms(), game, 100, &test.drawn) == Instead::GamesOwn);
}

TEST_CASE(a_damaged_pair_leaves_the_games_own_arms) {
  GlovesUnderTest test;
  test.WriteArms(kMarine);
  test.folder.WriteText(kSeal + ".c3arms", "not an arms file");
  test.settings.choices_text = "p1 *=" + kMarine;
  const MadeUpGameArms game(1);
  CHECK(run, test.FramesUntilWorn(1, "garand", game, kMarine));
  test.settings.choices_text = "p1 *=" + kSeal;
  for (int frame = 0; frame < 5000 && test.system->counts().refused == 0; ++frame) {
    test.BeginFrame();
    test.system->Draw(1, "garand", test.Arms(), game, 100, &test.drawn);
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  test.BeginFrame();
  CHECK(run, test.system->Draw(1, "garand", test.Arms(), game, 100, &test.drawn) == Instead::GamesOwn);
  CHECK(run, test.LinesSaying(kSeal + ".c3arms is not used: it is not an arms file") == 1);
  CHECK(run, test.system->counts().refused == 1);

  // Imported again, and the menu's "Look again" pressed.
  test.WriteArms(kSeal);
  test.system->Rescan();
  CHECK(run, test.FramesUntilWorn(1, "garand", game, kSeal));
  CHECK(run, test.system->counts().refused == 0);
}

TEST_CASE(look_again_reads_a_pair_whose_pictures_changed) {
  GlovesUnderTest test;
  test.WriteArms(kMarine);
  test.settings.choices_text = "p1 *=" + kMarine;
  const MadeUpGameArms game(1);
  CHECK(run, test.FramesUntilWorn(1, "garand", game, kMarine));
  std::filesystem::remove(test.folder.path() / kMarine / "made_up_s.c3camo");   // the same arms, without their shine
  test.system->Rescan();
  test.BeginFrame();
  CHECK(run, test.meshes.live().empty() && test.textures.live().empty());
  CHECK(run, test.FramesUntilWorn(1, "garand", game, kMarine));
  CHECK(run, test.drawn.size() == 1 && test.drawn[0].picture.colour != 0 && test.drawn[0].normal != 0 &&
                 test.drawn[0].shine == 0);
  CHECK(run, test.meshes.wrong_frees() == 0 && test.textures.wrong_frees() == 0);
}

TEST_CASE(one_gun_can_keep_the_games_own_arms) {
  GlovesUnderTest test;
  test.WriteArms(kMarine);
  test.settings.choices_text = "p1 *=" + kMarine + "; p1 garand=none";
  const MadeUpGameArms game(1);
  CHECK(run, test.FramesUntilWorn(1, "bar", game, kMarine));
  test.BeginFrame();
  CHECK(run, test.system->Draw(1, "garand", test.Arms(), game, 100, &test.drawn) == Instead::GamesOwn);
}

TEST_CASE(a_damaged_picture_is_done_without) {
  GlovesUnderTest test;
  test.WriteArms(kMarine);
  test.folder.WriteText(kMarine + "/made_up_n.c3camo", "damaged");
  std::filesystem::remove(test.folder.path() / kMarine / "made_up_s.c3camo");
  test.settings.choices_text = "p1 *=" + kMarine;
  const MadeUpGameArms game(1);
  CHECK(run, test.FramesUntilWorn(1, "garand", game, kMarine));
  CHECK(run, test.drawn.size() == 1 && test.drawn[0].picture.colour != 0 && test.drawn[0].normal == 0 &&
                 test.drawn[0].shine == 0);
}

TEST_CASE(an_object_is_drawn_as_ours_or_as_the_games_never_as_both) {
  GlovesUnderTest test;
  test.WriteArms(kMarine);
  test.settings.choices_text = "p1 *=" + kMarine;
  const MadeUpGameArms game(1);
  const GameSurface sleeve{100, 7, "-"}, arms = test.Arms(100), gun{300, 9, "w_garand_c"};
  // The sleeve comes first and has another picture: in the very first frame the model isn't known as arms yet.
  const auto draw = [&](const GameSurface& surface) { return test.system->Draw(1, "garand", surface, game, 100, &test.drawn); };
  for (int frame = 0; frame < 5000; ++frame) {
    test.BeginFrame();
    test.drawn.clear();
    const Instead first = draw(sleeve), second = draw(arms), third = draw(sleeve);
    CHECK(run, draw(gun) == Instead::GamesOwn);
    if (first == Instead::Ours) {
      CHECK(run, second == Instead::Nothing && third == Instead::Nothing && test.drawn.size() == 1);
      break;
    }
    CHECK(run, first == Instead::GamesOwn && second == Instead::GamesOwn && third == Instead::GamesOwn && test.drawn.empty());
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  CHECK(run, test.drawn.size() == 1);
  // An object without a model number is never taken for arms by its number.
  test.BeginFrame();
  CHECK(run, draw({400, 0, "w_garand_c"}) == Instead::GamesOwn);
}

TEST_CASE(without_room_the_games_own_arms_are_drawn) {
  GlovesUnderTest test;
  test.WriteArms(kMarine);
  test.settings.choices_text = "p1 *=" + kMarine;
  const MadeUpGameArms game(1);
  CHECK(run, test.FramesUntilWorn(1, "garand", game, kMarine));
  test.drawn.clear();
  test.BeginFrame();
  CHECK(run, test.system->Draw(1, "garand", test.Arms(), game, 0, &test.drawn) == Instead::GamesOwn && test.drawn.empty());
  test.BeginFrame();
  test.meshes.frame_corners_left = 10;   // the renderer has no room for this picture's corners
  CHECK(run, test.system->Draw(1, "garand", test.Arms(), game, 100, &test.drawn) == Instead::GamesOwn && test.drawn.empty());
  test.meshes.frame_corners_left = 1000000;
  CHECK(run, test.FramesUntilWorn(1, "garand", game, kMarine));

  GlovesUnderTest full;                  // and one with no room for a single shape
  full.WriteArms(kMarine);
  full.meshes.most_meshes = 0;
  full.settings.choices_text = "p1 *=" + kMarine;
  for (int frame = 0; frame < 5000 && full.system->counts().refused == 0; ++frame) {
    full.BeginFrame();
    CHECK(run, full.system->Draw(1, "garand", full.Arms(), game, 100, &full.drawn) == Instead::GamesOwn);
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  CHECK(run, full.LinesSaying("the renderer has no room for its shape") == 1);
}

TEST_CASE(a_skeleton_that_is_no_arms_keeps_the_games_own) {
  GlovesUnderTest test;
  test.WriteArms(kMarine);
  test.settings.choices_text = "p1 *=" + kMarine;
  const MadeUpGameArms game(1);
  CHECK(run, test.FramesUntilWorn(1, "garand", game, kMarine));
  MadeUpGameArms unreadable(2);
  unreadable.can_be_read = false;
  for (int frame = 0; frame < 5; ++frame) {
    test.BeginFrame();
    CHECK(run, test.system->Draw(1, "garand", test.Arms(), unreadable, 100, &test.drawn) == Instead::GamesOwn);
  }
  CHECK(run, unreadable.bones_read == 1 && test.LinesSaying("can't be worn on these arms of the game's") == 1);
}

TEST_CASE(a_new_level_loads_everything_again) {
  GlovesUnderTest test;
  test.WriteArms(kMarine);
  test.settings.choices_text = "p1 *=" + kMarine;
  const MadeUpGameArms game(1);
  CHECK(run, test.FramesUntilWorn(1, "garand", game, kMarine));
  test.meshes.ForgetAll(), test.textures.ForgetAll();
  test.system->Forget();
  test.BeginFrame();
  CHECK(run, test.system->Draw(1, "garand", test.Arms(), game, 100, &test.drawn) == Instead::GamesOwn);
  const MadeUpGameArms next_level(1, RightArmFirst());   // the number may come again for another skeleton
  CHECK(run, test.FramesUntilWorn(1, "garand", next_level, kMarine) || test.LinesSaying("loaded") == 2);
  CHECK(run, next_level.bones_read == 1);
  CHECK(run, test.meshes.wrong_frees() == 0 && test.textures.wrong_frees() == 0);
}

TEST_CASE(only_a_few_unworn_pairs_stay_in_memory) {
  GlovesUnderTest test;
  std::vector<std::string> pairs;
  for (int k = 0; k < 14; ++k) pairs.push_back("arms_" + std::to_string(k)), test.WriteArms(pairs.back());
  const MadeUpGameArms game(1);
  for (const std::string& pair : pairs) {
    test.settings.choices_text = "p1 *=" + pair;
    CHECK(run, test.FramesUntilWorn(1, "garand", game, pair));
  }
  for (int frame = 0; frame < 3; ++frame) test.BeginFrame(), test.system->Draw(1, "garand", test.Arms(), game, 100, &test.drawn);
  CHECK(run, test.meshes.live().size() == 9);   // the one worn and eight more
  CHECK(run, test.meshes.wrong_frees() == 0);
}

// The picture of a moving pair slides by real time: the same after two seconds at every frame rate. A picture slides
// to the right when every corner of the arms moves to the left on it.
TEST_CASE(a_moving_picture_slides_alike_at_every_frame_rate) {
  for (int frames_a_second : {5, 10, 20, 30, 60, 144, 1000}) {
    GlovesUnderTest test;
    test.WriteArms(kMarine, 0.2f);
    test.settings.choices_text = "p1 *=" + kMarine;
    const MadeUpGameArms game(1);
    CHECK(run, test.FramesUntilWorn(1, "garand", game, kMarine));
    const auto slide = [&] { return test.meshes.CornersOf(test.drawn.at(0).corners)[0].uv[0]; };
    const float before = slide();
    for (int frame = 0; frame < 2 * frames_a_second; ++frame) {
      test.BeginFrame(1.0 / frames_a_second);
      test.drawn.clear();
      CHECK(run, test.system->Draw(1, "garand", test.Arms(), game, 100, &test.drawn) == Instead::Ours);
    }
    CHECK(run, std::fabs(slide() - before + 0.4f) < 1e-4f);
    CHECK(run, test.drawn[0].picture.pattern.right == 0.0f);   // the corners carry it: the renderer adds nothing
  }
}

// A picture with a glow behind it: the renderer gets the glow and where its two copies have slid to.
TEST_CASE(a_glowing_picture_brings_its_glow) {
  GlovesUnderTest test;
  test.WriteArms(kMarine);
  using camo::tests::TestPictures;
  camo::tests::CamoFileBuilder glowing;
  glowing.version = 4;
  glowing.speeds.glow_first = {0.1f, 0.0f}, glowing.speeds.glow_second = {0.0f, -0.2f};
  glowing.maps.push_back(TestPictures::Map(camo::MapKind::Colour, camo::PixelFormat::Rgba8, 16, 16, 5, 7));
  glowing.maps.push_back(TestPictures::Map(camo::MapKind::Glow, camo::PixelFormat::Rgba8, 32, 32, 6, 8));
  test.folder.Write(kMarine + "/made_up_c.c3camo", glowing.Bytes());
  test.settings.choices_text = "p1 *=" + kMarine;
  const MadeUpGameArms game(1);
  CHECK(run, test.FramesUntilWorn(1, "garand", game, kMarine));
  if (test.drawn.empty()) return;
  const camo::CamoLayer before = test.drawn[0].picture;
  CHECK(run, before.glow != 0 && before.glow != before.colour && !before.is_paint);
  test.BeginFrame(0.5);
  test.drawn.clear();
  CHECK(run, test.system->Draw(1, "garand", test.Arms(), game, 100, &test.drawn) == Instead::Ours);
  const camo::CamoLayer after = test.drawn.at(0).picture;
  CHECK(run, std::fabs(after.glow_first.right - before.glow_first.right - 0.05f) < 1e-5f);
  CHECK(run, std::fabs(after.glow_second.down - before.glow_second.down + 0.1f) < 1e-5f);
}

TEST_CASE(the_menu_lists_the_pairs) {
  GlovesUnderTest test;
  test.folder.WriteText("index.tsv", kMarine + "\tMarine\t100\t200\t3\n../up\tNo\n" + kSeal + "\tSeal\t1\t2\t0\n");
  const auto list = test.system->List();
  CHECK(run, list->size() == 2 && list->at(0).id == kMarine && list->at(0).name == "Marine" && list->at(1).name == "Seal");
  CHECK(run, test.system->folder() == test.folder.path());
}

// The menu's thread and the drawing thread use the system at the same time (the thread checker watches this one).
TEST_CASE(the_menu_can_ask_while_arms_are_drawn) {
  GlovesUnderTest test;
  test.WriteArms(kMarine);
  test.folder.WriteText("index.tsv", kMarine + "\tMarine\n");
  test.settings.choices_text = "p1 *=" + kMarine;
  const MadeUpGameArms game(1);
  std::atomic<bool> stop{false};
  size_t seen = 0;
  std::thread menu([&] {
    for (int round = 0; !stop; ++round) {
      seen += test.system->List()->size() + test.system->counts().refused;
      if (round < 50) test.system->Rescan();   // ("Look again" reads everything again, so it isn't pressed for ever)
    }
  });
  const bool worn = test.FramesUntilWorn(1, "garand", game, kMarine);
  stop = true;
  menu.join();
  CHECK(run, worn && seen > 0);
}

}  // namespace cod3::gloves::tests
