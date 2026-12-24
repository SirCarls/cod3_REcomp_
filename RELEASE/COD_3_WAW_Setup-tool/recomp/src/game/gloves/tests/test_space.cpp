// The small mathematics under the gloves: turns, maps between spaces, and which side of a surface is its front.
#include <array>
#include <cmath>
#include <vector>

#include "game/gloves/front_side.h"
#include "game/gloves/space_map.h"
#include "game/gloves/turn.h"
#include "made_up_hand.h"
#include "test_kit.h"

namespace cod3::gloves::tests {
namespace {

using camo::tests::TestNumbers;

bool Near(Vec3 one, Vec3 other, double off = 1e-9) { return (one - other).Length() <= off; }
double From(TestNumbers& numbers, double least, double most) {
  return least + (most - least) * (numbers.Next() / 4294967295.0);
}
Vec3 SomeDirection(TestNumbers& numbers) {
  for (;;) {
    const Vec3 v{From(numbers, -1, 1), From(numbers, -1, 1), From(numbers, -1, 1)};
    if (v.Length() > 0.1 && v.Length() < 1.0) return v.Direction();
  }
}

}  // namespace

TEST_CASE(the_smallest_turn_takes_one_direction_to_another) {
  TestNumbers numbers(1);
  for (int k = 0; k < 200; ++k) {
    const Vec3 from = SomeDirection(numbers), to = SomeDirection(numbers);
    const Turn turn = Turn::Between(from, to);
    CHECK(run, Near(turn(from), to));
    // What is at right angles to both stays where it is: that makes it the smallest turn.
    const Vec3 axis = from.Cross(to).Direction();
    CHECK(run, Near(turn(axis), axis));
    const Vec3 any = SomeDirection(numbers);
    CHECK(run, std::fabs(turn(any).Length() - 1.0) < 1e-12);
  }
  const Vec3 x{1, 0, 0};
  CHECK(run, Near(Turn::Between(x, x)({0.3, 0.4, 0.5}), {0.3, 0.4, 0.5}));
  for (Vec3 from : {x, Vec3{0, 1, 0}, Vec3{0.6, 0.0, -0.8}}) {
    const Turn half = Turn::Between(from, from * -1.0);   // no smallest turn: any half turn will do
    CHECK(run, Near(half(from), from * -1.0));
    CHECK(run, std::fabs(half(SomeDirection(numbers)).Length() - 1.0) < 1e-12);
  }
}

TEST_CASE(a_turn_between_frames_takes_each_axis_to_its_own) {
  TestNumbers numbers(2);
  for (int k = 0; k < 50; ++k) {
    const auto frame = [&] {
      const Vec3 x = SomeDirection(numbers), y = SomeDirection(numbers).Without(x).Direction();
      return Turn::Frame{x, y, x.Cross(y)};
    };
    const Turn::Frame from = frame(), to = frame();
    const Turn turn = Turn::BetweenFrames(from, to);
    CHECK(run, Near(turn(from.x), to.x) && Near(turn(from.y), to.y) && Near(turn(from.z), to.z));
    const Turn then = turn.Then(Turn::BetweenFrames(to, from));
    const Vec3 any = SomeDirection(numbers);
    CHECK(run, Near(then(any), any));
  }
}

TEST_CASE(a_map_and_its_way_back_cancel) {
  TestNumbers numbers(3);
  for (int k = 0; k < 50; ++k) {
    const auto some = [&] { return Vec3{From(numbers, -2, 2), From(numbers, -2, 2), From(numbers, -2, 2)}; };
    const SpaceMap map{some(), some(), some(), some()};
    if (std::fabs(map.Growth()) < 0.1) continue;
    const Vec3 place = some();
    CHECK(run, Near(map.Back().Place(map.Place(place)), place, 1e-7));
    CHECK(run, Near(map.Then(map.Back()).Place(place), place, 1e-7));
    CHECK(run, Near(map.Then(map).Place(place), map.Place(map.Place(place)), 1e-7));
  }
}

TEST_CASE(normals_stay_at_right_angles_to_their_surface) {
  TestNumbers numbers(4);
  for (int k = 0; k < 50; ++k) {
    // Stretched along one direction, turned and moved, as a finger's piece is.
    const Vec3 along = SomeDirection(numbers);
    const Turn turn = Turn::Between(SomeDirection(numbers), SomeDirection(numbers));
    const double length = From(numbers, 0.3, 2), thickness = From(numbers, 0.3, 2);
    const auto carried = [&](Vec3 v) { return turn(along * (v.Dot(along) * length) + v.Without(along) * thickness); };
    const SpaceMap map{carried({1, 0, 0}), carried({0, 1, 0}), carried({0, 0, 1}), {5, 6, 7}};
    const Vec3 normal = SomeDirection(numbers), in_the_surface = SomeDirection(numbers).Without(normal).Direction();
    const Vec3 turned_normal = map.ForNormals().Direction(normal);
    CHECK(run, std::fabs(turned_normal.Direction().Dot(map.Direction(in_the_surface).Direction())) < 1e-9);
    CHECK(run, turned_normal.Dot(map.Direction(normal)) > 0);   // and on the same side
  }
  const SpaceMap even{{0, 0.5, 0}, {-0.5, 0, 0}, {0, 0, 0.5}, {}};   // turned and half as large
  CHECK(run, std::fabs(even.ForNormals().Direction({0.6, 0, 0.8}).Length() - 1.0) < 1e-12);
  const SpaceMap flat{{0, 0, 0}, {0, 0, 0}, {0, 0, 0}, {}};
  CHECK(run, flat.ForNormals().IsFinite());
}

// Against counting: a small ball's triangles, seen through a camera, wind the way FrontSide says when they face it.
TEST_CASE(the_front_winds_on_the_screen_as_foretold) {
  TestNumbers numbers(5);
  int seen[2] = {};
  for (int k = 0; k < 60; ++k) {
    // A camera that looks along its z axis at a ball in front of it, for row vectors; every other one mirrors.
    const Vec3 ahead = SomeDirection(numbers), aside = SomeDirection(numbers).Without(ahead).Direction();
    const Vec3 up = ahead.Cross(aside);
    const double mirror = k % 2 ? -1.0 : 1.0, wide = From(numbers, 0.5, 2);
    const float world[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 3, -2, 1, 1};
    const Vec3 ball{3, -2, 1}, eye = ball - ahead * 10.0;
    const Vec3 rows[3] = {{aside.x, up.x, ahead.x}, {aside.y, up.y, ahead.y}, {aside.z, up.z, ahead.z}};
    float camera[16] = {};
    const auto put = [&](int row, Vec3 v, double one) {   // x and y on the screen; the distance is both z and w
      camera[4 * row] = float(v.x * wide * mirror), camera[4 * row + 1] = float(v.y * wide);
      camera[4 * row + 2] = float(v.z - 0.1 * one), camera[4 * row + 3] = float(v.z);
    };
    for (int row = 0; row < 3; ++row) put(row, rows[row], 0);
    put(3, {-eye.Dot(aside), -eye.Dot(up), -eye.Dot(ahead)}, 1);

    int winding[2] = {};   // clockwise, counter-clockwise
    for (int t = 0; t < 100; ++t) {
      const Vec3 out = SomeDirection(numbers), one = SomeDirection(numbers).Without(out).Direction(), other = out.Cross(one);
      const std::array<Vec3, 3> corners{out + one * 0.1, out + (other - one) * 0.1, out - (other + one) * 0.1};   // counter-clockwise from outside
      if (out.Dot(ahead) > -0.3) continue;   // its front can't be seen from the eye
      double x[3], y[3];
      for (int c = 0; c < 3; ++c) {
        double clip[4] = {};
        const Vec3 p = corners[size_t(c)] + ball;
        for (int column = 0; column < 4; ++column)
          clip[column] = p.x * camera[column] + p.y * camera[4 + column] + p.z * camera[8 + column] + camera[12 + column];
        x[c] = clip[0] / clip[3], y[c] = clip[1] / clip[3];
      }
      const double area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);   // y points up the screen
      ++winding[area < 0 ? 0 : 1];
    }
    const Winding foretold = FrontSide::OnTheScreen(world, camera);
    CHECK(run, winding[0] == 0 || winding[1] == 0);
    CHECK(run, foretold == (winding[0] ? Winding::Clockwise : Winding::CounterClockwise));
    ++seen[winding[0] ? 0 : 1];
  }
  CHECK(run, seen[0] > 0 && seen[1] > 0);   // both ways came up
  const float nothing[16] = {};
  CHECK(run, FrontSide::OnTheScreen(nothing, nothing) == Winding::Unknown);
}

}  // namespace cod3::gloves::tests
