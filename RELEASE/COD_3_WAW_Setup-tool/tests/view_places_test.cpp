// Tests split_screen/view_places.h on made-up rectangles: every layout of the games, at the console's size and the
// screen's. [split-detail] 2026-12-22

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "checks.h"
#include "split_screen/view_places.h"

namespace {

using split_screen::PictureSize;
using split_screen::ViewPlaces;
using split_screen::ViewRect;

constexpr PictureSize kConsole{1024, 600}, kScreen{1280, 720}, kConsole43{896, 680}, kScreen43{640, 480};

// As ngl_vk_mesh_draw has it: a width of 0 means the whole picture.
struct MadeUpDraw {
  int32_t scissor_x = 0, scissor_y = 0;
  uint32_t scissor_width = 0, scissor_height = 0;
};

// Rectangles as fractions of the screen, as the games' tables have them.
struct Fraction {
  double x, y, width, height;
  ViewRect In(PictureSize scene) const {
    return {int32_t(x * scene.width), int32_t(y * scene.height), int32_t(width * scene.width),
            int32_t(height * scene.height)};
  }
};
const std::vector<Fraction> kHalves{{0, 0, 1, .5}, {0, .5, 1, .5}};
const std::vector<Fraction> kThree{{0, 0, .5, .5}, {.5, 0, .5, .5}, {0, .5, 1, .5}};
const std::vector<Fraction> kQuarters{{0, 0, .5, .5}, {.5, 0, .5, .5}, {0, .5, .5, .5}, {.5, .5, .5, .5}};
const std::vector<Fraction> kShifted{{0, .1067, .5, .64}, {.5, .2533, .5, .64}};              // World at War
const std::vector<Fraction> kShifted43{{.1071, 0, .6696, .4941}, {.2232, .5059, .6696, .4941}};

class ViewPlacesTest {
 public:
  int Run() {
    const std::vector<PictureSize> pictures{kScreen, {1366, 768}, {2560, 1440}, {3440, 1440}};
    for (const PictureSize scene : {kConsole, kScreen})
      for (const PictureSize picture : pictures)
        for (const auto& layout : {kHalves, kThree, kQuarters, kShifted}) SideBySide(layout, scene, picture);
    for (const PictureSize scene : {kConsole43, kScreen43}) SideBySide(kShifted43, scene, kScreen43);
    WhereTheyWereWrong();
    OneView();
    OneViewGrowsOverTheOther();
    Clip();
    Shape();
    WithoutASize();
    return checks_.Report();
  }

 private:
  static ViewPlaces Places(const std::vector<Fraction>& layout, PictureSize scene, PictureSize picture) {
    ViewPlaces places(scene, picture);
    for (const Fraction& view : layout) places.Add(view.In(scene));
    return places;
  }

  static std::vector<MadeUpDraw> Drawn(const ViewPlaces& places, const ViewRect& view) {
    std::vector<MadeUpDraw> draws;
    places.AddDraw(view, MadeUpDraw{}, draws);
    return draws;
  }

  static bool Has(const MadeUpDraw& draw, int32_t x, int32_t y) {
    if (draw.scissor_width == 0) return true;
    return x >= draw.scissor_x && y >= draw.scissor_y && x < draw.scissor_x + int32_t(draw.scissor_width) &&
           y < draw.scissor_y + int32_t(draw.scissor_height);
  }

  // Views that don't overlap: each is drawn once, all of it, and no pixel belongs to two.
  void SideBySide(const std::vector<Fraction>& layout, PictureSize scene, PictureSize picture) {
    const ViewPlaces places = Places(layout, scene, picture);
    const std::string name = places.Text() + " at " + std::to_string(picture.width) + "x" +
                             std::to_string(picture.height);
    checks_.That(places.Split() && places.Views().size() == layout.size(), name + ": split");
    std::vector<MadeUpDraw> all;
    for (const Fraction& view : layout) {
      const std::vector<MadeUpDraw> draws = Drawn(places, view.In(scene));
      checks_.That(draws.size() == 1, name + ": one draw for each view");
      if (draws.size() != 1) return;
      const MadeUpDraw& d = draws.front();
      const double most = 1.0 + double(picture.width) / scene.width;   // the game cuts to whole pixels, and so do we
      checks_.That(std::fabs(d.scissor_x - view.x * picture.width) <= most &&
                       std::fabs(d.scissor_y - view.y * picture.height) <= most &&
                       std::fabs(d.scissor_width - view.width * picture.width) <= 2 * most &&
                       std::fabs(d.scissor_height - view.height * picture.height) <= 2 * most,
                   name + ": where the layout says");
      all.push_back(d);
    }
    bool two = false;
    for (int32_t y = 0; y < picture.height; y += 3)
      for (int32_t x = 0; x < picture.width; ++x)
        two |= std::count_if(all.begin(), all.end(), [&](const MadeUpDraw& d) { return Has(d, x, y); }) > 1;
    checks_.That(!two, name + ": no pixel twice");
  }

  // With a fixed 1024 x 600 the first of four views was 800 x 432 and World at War's two ended at the lower edge.
  void WhereTheyWereWrong() {
    const MadeUpDraw first = Drawn(Places(kQuarters, kScreen, kScreen), {0, 0, 640, 360}).front();
    checks_.That(first.scissor_width == 640 && first.scissor_height == 360, "the first of four is a quarter");
    const ViewRect second = kShifted[1].In(kScreen);
    const MadeUpDraw low = Drawn(Places(kShifted, kScreen, kScreen), second).front();
    checks_.That(low.scissor_y == 182 && low.scissor_y + int32_t(low.scissor_height) == 642,
                 "World at War's second view ends above the lower black bar");
  }

  void OneView() {
    ViewPlaces whole(kConsole, kScreen);
    whole.Add({0, 0, 1024, 600});
    checks_.That(!whole.Split() && !whole.OnlyPart(), "one whole view isn't a split screen");
    const auto draws = Drawn(whole, {0, 0, 1024, 600});
    checks_.That(draws.size() == 1 && draws[0].scissor_width == 0, "one whole view is drawn as it is");
    ViewPlaces part(kScreen, kScreen);
    part.Add({640, 360, 640, 360});
    part.Add({640, 360, 640, 360});
    checks_.That(part.Split() && part.OnlyPart() == ViewRect{640, 360, 640, 360}, "one player's part alone");
    part.Add({0, 0, 640, 360});
    checks_.That(!part.OnlyPart(), "two parts aren't one");
    const auto other = Drawn(part, {100, 50, 200, 100});
    checks_.That(other.size() == 1 && other[0].scissor_x == 100 && other[0].scissor_width == 200,
                 "a rectangle that isn't a player's view is cut to itself");
  }

  // The second view grows from its own place to the whole screen, as when World at War's views merge.
  void OneViewGrowsOverTheOther() {
    const Fraction from = kShifted[1];
    for (const PictureSize scene : {kConsole, kScreen}) {
      const ViewRect under = kShifted[0].In(scene);
      for (int step = 0; step <= 20; ++step) {
        const double t = step / 20.0;
        const ViewRect over = Fraction{from.x * (1 - t), from.y * (1 - t), from.width + (1 - from.width) * t,
                                       from.height + (1 - from.height) * t}.In(scene);
        ViewPlaces places(scene, kScreen), alone(scene, kScreen);
        places.Add(under);
        places.Add(over);
        alone.Add(under);
        const auto below = Drawn(places, under), above = Drawn(places, over), before = Drawn(alone, under);
        bool good = above.size() == 1 && before.size() == 1;
        for (int32_t y = 0; good && y < kScreen.height; y += 2)
          for (int32_t x = 0; x < kScreen.width; x += 2) {
            const auto here = [&](const MadeUpDraw& d) { return Has(d, x, y); };
            const auto seen = std::count_if(below.begin(), below.end(), here);
            good &= seen == (Has(before[0], x, y) && !Has(above[0], x, y) ? 1 : 0);
          }
        checks_.That(good, "step " + std::to_string(step) + " of the merge: the lower view is seen where the upper "
                                                             "one isn't, and once");
        if (step == 20) checks_.That(below.empty(), "a covered view isn't drawn at all");
      }
    }
  }

  // The corners and the middle of what a view shows land on the corners and the middle of its place.
  void Clip() {
    const ViewRect view = kShifted[1].In(kScreen);
    const ViewPlaces places = Places(kShifted, kScreen, kScreen);
    float m[16] = {2, 0, 0, 0, 0, 3, 0, 0, 0, 0, .5f, 1, 7, -4, 9, 5};   // any view-projection
    float moved[16];
    std::copy(m, m + 16, moved);
    places.MoveInto(view, moved);
    const auto seen_at = [](const float p[16], const float point[3], float out[3]) {
      float clip[4];
      for (int k = 0; k < 4; ++k) clip[k] = point[0] * p[k] + point[1] * p[4 + k] + point[2] * p[8 + k] + p[12 + k];
      for (int k = 0; k < 3; ++k) out[k] = clip[k] / clip[3];
    };
    bool good = true;
    for (const auto& point : {std::array{0.f, 0.f, 1.f}, std::array{-3.f, 2.f, 4.f}, std::array{5.f, -1.f, 20.f}}) {
      float was[3], is[3];
      seen_at(m, point.data(), was);
      seen_at(moved, point.data(), is);
      const float x = (is[0] + 1) / 2 * 1280, y = (1 - is[1]) / 2 * 720;
      good &= std::fabs(x - (view[0] + (was[0] + 1) / 2 * view[2])) < 0.01f;
      good &= std::fabs(y - (view[1] + (1 - was[1]) / 2 * view[3])) < 0.01f;
      good &= is[2] == was[2];
    }
    checks_.That(good, "points land in the view's place, with their depth as it was");
    std::copy(m, m + 16, moved);
    places.MoveInto({0, 0, 1280, 720}, moved);
    checks_.That(std::equal(m, m + 16, moved), "a whole view isn't moved");
  }

  void Shape() {
    const float across = 1.0f, up = 16.0f / 9.0f;
    const float m[16] = {0, 0, 0, 1, -across, 0, 0, 0, 0, up, 0, 0, 5, 6, 7, 8};   // looks along x, y to the left
    checks_.That(std::fabs(split_screen::ShapeOf(m) - 16.0f / 9.0f) < 0.001f, "the shape a view was made for");
  }

  // Before the game has picked its sizes nothing is known: every draw is for the whole picture.
  void WithoutASize() {
    ViewPlaces places({}, kScreen);
    places.Add({0, 0, 640, 360});
    const auto draws = Drawn(places, {0, 0, 640, 360});
    checks_.That(!places.Split() && draws.size() == 1 && draws[0].scissor_width == 0, "without a size: as it is");
  }

  Checks checks_{"places of the views"};
};

}  // namespace

int main() { return ViewPlacesTest().Run(); }
