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

// The same real time gives the same crawl and the same flip-book frame, however many frames it was split into.
TEST_CASE(motion_is_the_same_at_every_frame_rate) {
  const double seconds = 10.1;
  double first_u = 0, first_v = 0;
  uint32_t first_frame = 0;
  bool have_first = false;
  for (double frames_a_second : {5.0, 10.0, 20.0, 30.0, 60.0, 144.0, 1000.0}) {
    CamoMotion motion(0.3f, -0.07f, 6, 4.0f);
    const long steps = std::lround(seconds * frames_a_second);
    for (long step = 0; step < steps; ++step) motion.Advance(seconds / double(steps), 1.0);
    if (!have_first) first_u = motion.offset_u(), first_v = motion.offset_v(), first_frame = motion.frame();
    have_first = true;
    CHECK(run, std::fabs(motion.offset_u() - first_u) < 1e-5);
    CHECK(run, std::fabs(motion.offset_v() - first_v) < 1e-5);
    CHECK(run, motion.frame() == first_frame);
  }
  // 10.1 s at 0.3 widths a second is 3.03 widths: 0.03 past a whole one. 10.1 s at 4 frames a second is frame 40.4:
  // 4 past six whole turns of a six-frame book.
  CHECK(run, std::fabs(first_u - 0.03) < 1e-5);
  CHECK(run, std::fabs(first_v - -0.707) < 1e-5);
  CHECK(run, first_frame == 4);
}

TEST_CASE(one_long_frame_moves_as_far_as_many_short_ones) {
  CamoMotion stalled(0.3f, 0.0f, 6, 4.0f), smooth(0.3f, 0.0f, 6, 4.0f);
  stalled.Advance(7.3, 1.0);   // a 7.3 second stall: no clamp, the camo is where real time says it is
  for (int step = 0; step < 7300; ++step) smooth.Advance(0.001, 1.0);
  CHECK(run, std::fabs(stalled.offset_u() - smooth.offset_u()) < 1e-5);
  CHECK(run, stalled.frame() == smooth.frame());
}

TEST_CASE(the_speed_setting_scales_crawl_and_flip_book_alike) {
  CamoMotion normal(0.2f, 0.0f, 8, 2.0f), doubled(0.2f, 0.0f, 8, 2.0f), still(0.2f, 0.0f, 8, 2.0f);
  normal.Advance(1.2, 1.0);
  doubled.Advance(0.6, 2.0);
  still.Advance(5.0, 0.0);
  CHECK(run, std::fabs(normal.offset_u() - doubled.offset_u()) < 1e-6 && normal.frame() == doubled.frame());
  CHECK(run, still.offset_u() == 0.0f && still.frame() == 0);
}

TEST_CASE(motion_stays_in_range_whatever_time_it_is_given) {
  CamoMotion motion(-16.0f, 16.0f, 128, 120.0f);
  TestNumbers numbers(5);
  const double not_a_number = std::nan("");
  for (int step = 0; step < 20000; ++step) {
    const double seconds = step % 97 == 0 ? 1e9 : step % 89 == 0 ? -1.0 : step % 83 == 0 ? not_a_number
                                                                                           : double(numbers.Next() % 1000) / 500.0;
    motion.Advance(seconds, step % 7 == 0 ? 4.0 : 1.0);
    CHECK(run, motion.offset_u() >= -1.0f && motion.offset_u() <= 1.0f);
    CHECK(run, motion.offset_v() >= -1.0f && motion.offset_v() <= 1.0f);
    CHECK(run, motion.frame() < 128);
  }
  CamoMotion not_a_flip_book(0.1f, 0.1f, 1, 0.0f);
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
