// Which camo a gun wears (the choices text), and how a moving camo moves: the same after the same real time at any
// frame rate.
#include <cmath>
#include <initializer_list>
#include <string>

#include "game/camo/camo_choices.h"
#include "game/camo/camo_motion.h"
#include "game/camo/upload_pacer.h"
#include "test_kit.h"

namespace cod3::camo::tests {
namespace {

const char* const kCamoA = "camo_0123456789ab";
const char* const kCamoB = "camo_ba9876543210";

// A flip book that also crawls: `u` and `v` pattern widths and `frames` pictures a second.
CamoSpeeds Moving(float u, float v, float frames) {
  CamoSpeeds speeds;
  speeds.pattern = {u, v}, speeds.frames_per_second = frames;
  return speeds;
}

TEST_CASE(a_guns_own_choice_wins_over_the_every_gun_choice) {
  const CamoChoices choices(std::string("p1 springfield=") + kCamoA + "; p1 *=" + kCamoB + "; p2:all=" + kCamoA);
  CHECK(run, choices.IdFor(1, "springfield") == kCamoA);
  CHECK(run, choices.IdFor(1, "garand") == kCamoB);
  CHECK(run, choices.IdFor(2, "garand") == kCamoA);
  CHECK(run, choices.IdFor(3, "garand").empty());
  CHECK(run, choices.Exact(1, "garand").empty());
  CHECK(run, choices.Exact(1, "*") == kCamoB);
}

TEST_CASE(one_gun_can_keep_the_games_own_look) {
  CamoChoices choices(std::string("p1 *=") + kCamoA + "; p1 garand=none; p2 garand=" + kCamoB);
  CHECK(run, choices.IdFor(1, "garand").empty() && choices.Exact(1, "garand") == CamoChoices::kNothing);
  CHECK(run, choices.IdFor(1, "bar") == kCamoA && choices.IdFor(2, "garand") == kCamoB);
  CHECK(run, CamoChoices(choices.Text()).Text() == choices.Text());
  CHECK(run, choices.Set(1, "garand", "") && choices.IdFor(1, "garand") == kCamoA);   // as every other gun again
}

TEST_CASE(malformed_choices_are_skipped) {
  const CamoChoices choices(std::string("p5 a=") + kCamoA + "; p1 b=camo_XYZ; q1 c=" + kCamoA + "; p1 d d=" + kCamoA +
                            ";; p1 =" + kCamoA + "; p1 ../x=" + kCamoA + "; p2 e=" + kCamoB + "   ;p3 f=" + kCamoA);
  CHECK(run, choices.IdFor(2, "e") == kCamoB);
  CHECK(run, choices.IdFor(3, "f") == kCamoA);
  CHECK(run, choices.Text() == std::string("p2 e=") + kCamoB + "; p3 f=" + kCamoA);
  CHECK(run, CamoChoices("").empty() && CamoChoices("nonsense").empty());
}

TEST_CASE(choices_survive_being_written_and_read_again) {
  CamoChoices choices;
  CHECK(run, choices.Set(1, "springfield", kCamoA));
  CHECK(run, choices.Set(4, "*", kCamoB));
  CHECK(run, !choices.Set(0, "springfield", kCamoA) && !choices.Set(5, "springfield", kCamoA));
  CHECK(run, !choices.Set(1, "spring field", kCamoA) && !choices.Set(1, "springfield", "camo_1"));
  const CamoChoices again(choices.Text());
  CHECK(run, again.Text() == choices.Text());
  CHECK(run, again.IdFor(1, "springfield") == kCamoA && again.IdFor(4, "bar") == kCamoB);
  CHECK(run, choices.Set(1, "springfield", ""));   // an empty id takes the choice away
  CHECK(run, choices.IdFor(1, "springfield").empty());
}

TEST_CASE(a_camo_id_is_camo_and_twelve_hex_digits) {
  CHECK(run, CamoChoices::IsCamoId(kCamoA));
  for (const char* wrong : {"", "camo_", "camo_0123456789a", "camo_0123456789abc", "camo_0123456789aB",
                            "camo_0123456789a/", "CAMO_0123456789ab", "../o_0123456789ab"})
    CHECK(run, !CamoChoices::IsCamoId(wrong));
}

// The same real time gives the same slides and the same flip-book frame, however many frames it was split into.
TEST_CASE(motion_is_the_same_at_every_frame_rate) {
  const double seconds = 10.1;
  CamoSpeeds speeds = Moving(0.3f, -0.07f, 4.0f);
  speeds.glow_first = {0.02f, 0.12f}, speeds.glow_second = {0.24f, 0.06f};
  // 10.1 s at 0.3 widths a second is 3.03 widths: 0.03 past a whole one. 10.1 s at 4 frames a second is frame 40.4:
  // 4 past six whole turns of a six-frame book.
  const auto stands_at = [](const Slide& slide, double right, double down) {
    return std::fabs(slide.so_far().right - right) < 1e-5 && std::fabs(slide.so_far().down - down) < 1e-5;
  };
  for (double frames_a_second : {5.0, 10.0, 20.0, 30.0, 60.0, 144.0, 1000.0}) {
    CamoMotion motion(speeds, 6);
    const long steps = std::lround(seconds * frames_a_second);
    for (long step = 0; step < steps; ++step) motion.Advance(seconds / double(steps), 1.0);
    CHECK(run, stands_at(motion.pattern(), 0.03, -0.707));
    CHECK(run, stands_at(motion.glow_first(), 0.202, 0.212));    // 0.202 and 1.212 widths
    CHECK(run, stands_at(motion.glow_second(), 0.424, 0.606));   // 2.424 and 0.606
    CHECK(run, motion.frame() == 4);
  }
}

TEST_CASE(one_long_frame_moves_as_far_as_many_short_ones) {
  CamoMotion stalled(Moving(0.3f, 0.0f, 4.0f), 6), smooth(Moving(0.3f, 0.0f, 4.0f), 6);
  stalled.Advance(7.3, 1.0);   // a 7.3 second stall: no clamp, the camo is where real time says it is
  for (int step = 0; step < 7300; ++step) smooth.Advance(0.001, 1.0);
  CHECK(run, std::fabs(stalled.pattern().so_far().right - smooth.pattern().so_far().right) < 1e-5);
  CHECK(run, stalled.frame() == smooth.frame());
}

TEST_CASE(the_speed_setting_scales_every_motion_alike) {
  CamoSpeeds speeds = Moving(0.2f, 0.0f, 2.0f);
  speeds.glow_second = {0.0f, 0.5f};
  CamoMotion normal(speeds, 8), doubled(speeds, 8), still(speeds, 8);
  normal.Advance(1.2, 1.0);
  doubled.Advance(0.6, 2.0);
  still.Advance(5.0, 0.0);
  CHECK(run, std::fabs(normal.pattern().so_far().right - doubled.pattern().so_far().right) < 1e-6);
  CHECK(run, std::fabs(normal.glow_second().so_far().down - doubled.glow_second().so_far().down) < 1e-6);
  CHECK(run, normal.frame() == doubled.frame());
  CHECK(run, still.pattern().so_far().right == 0.0f && still.glow_second().so_far().down == 0.0f && still.frame() == 0);
}

TEST_CASE(a_camo_moves_when_any_part_of_it_does) {
  CHECK(run, !CamoMotion().is_moving() && !CamoMotion(CamoSpeeds(), 1).is_moving());
  CHECK(run, CamoMotion(Moving(0.1f, 0.0f, 0.0f), 1).is_moving() && CamoMotion(Moving(0.0f, 0.0f, 4.0f), 2).is_moving());
  CamoSpeeds glowing;
  glowing.glow_second = {0.0f, -0.1f};
  CHECK(run, CamoMotion(glowing, 1).is_moving() && !CamoMotion(glowing, 1).is_flip_book());
}

TEST_CASE(motion_stays_in_range_whatever_time_it_is_given) {
  CamoSpeeds fastest = Moving(-16.0f, 16.0f, 120.0f);
  fastest.glow_first = {16.0f, -16.0f};
  CamoMotion motion(fastest, 128);
  TestNumbers numbers(5);
  const double not_a_number = std::nan("");
  for (int step = 0; step < 20000; ++step) {
    const double seconds = step % 97 == 0 ? 1e9 : step % 89 == 0 ? -1.0 : step % 83 == 0 ? not_a_number
                                                                                           : double(numbers.Next() % 1000) / 500.0;
    motion.Advance(seconds, step % 7 == 0 ? 4.0 : 1.0);
    for (const Slide* slide : {&motion.pattern(), &motion.glow_first(), &motion.glow_second()})
      CHECK(run, std::fabs(slide->so_far().right) <= 1.0f && std::fabs(slide->so_far().down) <= 1.0f);
    CHECK(run, motion.frame() < 128);
  }
  CamoMotion not_a_flip_book(Moving(0.1f, 0.1f, 0.0f), 1);
  not_a_flip_book.Advance(3.0, 1.0);
  CHECK(run, not_a_flip_book.frame() == 0 && !not_a_flip_book.is_flip_book());
}

// The pacer lets through a share of the frame's time, and always at least one texture.
TEST_CASE(the_upload_allowance_follows_the_frames_length) {
  UploadPacer pacer;
  const uint64_t megabyte = 1024 * 1024;
  pacer.BeginFrame(0.2);   // 5 frames a second: a twentieth of 0.2 s at 4 GB a second is about 41 MB
  CHECK(run, pacer.Allows(500 * megabyte));   // the first of a frame always goes
  pacer.Spent(10 * megabyte);
  CHECK(run, pacer.Allows(30 * megabyte) && !pacer.Allows(32 * megabyte));
  pacer.Spent(30 * megabyte);
  CHECK(run, !pacer.Allows(1 * megabyte));
  pacer.BeginFrame(0.001);   // 1000 frames a second: about 0.2 MB
  CHECK(run, pacer.Allows(64 * megabyte));
  pacer.Spent(64 * megabyte);
  CHECK(run, !pacer.Allows(1));
  // Times that make no sense give no allowance beyond the one texture, and a stall gives a second's worth.
  for (double seconds : {0.0, -1.0, std::nan("")}) {
    pacer.BeginFrame(seconds);
    CHECK(run, pacer.Allows(megabyte));
    pacer.Spent(1);
    CHECK(run, !pacer.Allows(1));
  }
  pacer.BeginFrame(1e30);
  pacer.Spent(1);
  CHECK(run, pacer.Allows(200 * megabyte) && !pacer.Allows(210 * megabyte));
}

}  // namespace
}  // namespace cod3::camo::tests
