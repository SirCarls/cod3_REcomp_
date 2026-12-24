// Tests game/split_screen/upright_picture.h: pictures in both orders of their corners, cut to a player's view.
// [online-tests] 2026-12-22

#include <algorithm>
#include <array>
#include <cmath>
#include <string>

#include "checks.h"
#include "game/split_screen/upright_picture.h"

namespace {

using cod3::split_screen::UprightPicture;

struct Picture {
  float x[4], y[4], u[4], v[4];
};
struct View {
  std::string name;
  float left, top, right, bottom;
};

// On the 640x480 screen, as the game counts it.
const std::array<View, 6> kViews{{{"top half", 0, 0, 640, 240}, {"bottom half", 0, 240, 640, 480},
                                  {"top left", 0, 0, 320, 240}, {"top right", 320, 0, 640, 240},
                                  {"bottom left", 0, 240, 320, 480}, {"bottom right", 320, 240, 640, 480}}};

class UprightPictureTest {
 public:
  int Run() {
    for (const View& view : kViews) {
      for (const float shape : {1.0f, 0.75f, 0.5625f}) {  // the picture's shape: 4:3, 16:9, 21:9
        ScoreboardBar(view, shape);
      }
    }
    BothOrdersAgree();
    FirstCornerAnywhere();
    NotUpright();
    return checks_.Report();
  }

 private:
  static bool Near(float a, float b) { return std::fabs(a - b) < 1e-3f; }

  static Picture AcrossFirst(float left, float top, float right, float bottom) {
    return {{left, right, left, right}, {top, top, bottom, bottom}, {0, 1, 0, 1}, {0, 0, 1, 1}};
  }
  static Picture DownFirst(float left, float top, float right, float bottom) {
    return {{left, left, right, right}, {top, bottom, top, bottom}, {0, 0, 1, 1}, {0, 1, 0, 1}};
  }

  // As CutToPart does it: every corner moved into the view, with what the picture shows there.
  static Picture Cut(const Picture& in, const UprightPicture& upright, const View& view) {
    Picture out = in;
    for (int i = 0; i < 4; ++i) {
      out.x[i] = std::clamp(in.x[i], view.left, view.right);
      out.y[i] = std::clamp(in.y[i], view.top, view.bottom);
      const std::array<float, 4> shares = upright.SharesAt(out.x[i], out.y[i]);
      out.u[i] = out.v[i] = 0.0f;
      for (int c = 0; c < 4; ++c) out.u[i] += shares[c] * in.u[c], out.v[i] += shares[c] * in.v[c];
    }
    return out;
  }

  // The bar behind a player's own row: 1364 wide around the middle on the disc, in the panels' order of corners, then
  // made half as wide and moved to the player's quarter by the game.
  void ScoreboardBar(const View& view, float shape) {
    const float size = (view.right - view.left) / 640.0f, middle = 0.5f * (view.left + view.right);
    const float reach = 682.0f * shape * size, top = view.top + 94.5f;
    const Picture bar = DownFirst(middle - reach, top, middle + reach, top + 9.0f);
    const auto upright = UprightPicture::From(bar.x, bar.y);
    checks_.That(upright.has_value(), view.name + ": the bar is upright");
    if (!upright) return;
    const Picture cut = Cut(bar, *upright, view);
    checks_.That(*std::min_element(cut.x, cut.x + 4) >= view.left && *std::max_element(cut.x, cut.x + 4) <= view.right,
                 view.name + ": the bar stays in its view");
    for (int i = 0; i < 4; ++i) {
      checks_.That(Near(cut.u[i], (cut.x[i] - bar.x[0]) / (2.0f * reach)) && Near(cut.v[i], (cut.y[i] - top) / 9.0f),
                   view.name + ": what is left of the bar stays where it was, corner " + std::to_string(i));
    }
  }

  void BothOrdersAgree() {
    const View& view = kViews[2];
    const Picture across = AcrossFirst(-50, -10, 400, 300), down = DownFirst(-50, -10, 400, 300);
    const Picture a = Cut(across, *UprightPicture::From(across.x, across.y), view);
    const Picture d = Cut(down, *UprightPicture::From(down.x, down.y), view);
    constexpr int kSameCorner[4] = {0, 2, 1, 3};
    for (int i = 0; i < 4; ++i) {
      const int j = kSameCorner[i];
      checks_.That(Near(a.x[i], d.x[j]) && Near(a.y[i], d.y[j]) && Near(a.u[i], d.u[j]) && Near(a.v[i], d.v[j]),
                   "both orders are cut alike, corner " + std::to_string(i));
    }
  }

  // Mirrored and upside down pictures: the first corner may be any of the four.
  void FirstCornerAnywhere() {
    for (const auto& [left, right] : {std::pair{10.0f, 90.0f}, std::pair{90.0f, 10.0f}}) {
      for (const auto& [top, bottom] : {std::pair{20.0f, 60.0f}, std::pair{60.0f, 20.0f}}) {
        for (const Picture& p : {AcrossFirst(left, top, right, bottom), DownFirst(left, top, right, bottom)}) {
          const auto upright = UprightPicture::From(p.x, p.y);
          checks_.That(upright.has_value(), "a mirrored picture is upright");
          if (!upright) continue;
          for (int i = 0; i < 4; ++i) {
            const std::array<float, 4> shares = upright->SharesAt(p.x[i], p.y[i]);
            for (int c = 0; c < 4; ++c) checks_.That(Near(shares[c], c == i ? 1.0f : 0.0f), "a corner is all its own");
          }
        }
      }
    }
  }

  void NotUpright() {
    const Picture turned{{50, 90, 10, 50}, {10, 50, 50, 90}, {}, {}};
    checks_.That(!UprightPicture::From(turned.x, turned.y), "a turned picture is not upright");
    const Picture no_width = DownFirst(30, 10, 30, 60), no_height = AcrossFirst(10, 30, 60, 30);
    checks_.That(!UprightPicture::From(no_width.x, no_width.y), "a picture without a width");
    checks_.That(!UprightPicture::From(no_height.x, no_height.y), "a picture without a height");
  }

  Checks checks_{"upright_picture"};
};

}  // namespace

int main() { return UprightPictureTest().Run(); }
