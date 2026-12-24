// cod3 - [waw-decomp/menus2] 2026-11-23 Native menus: what the game thread laid out, for the overlay to draw
// (cod3_menukit.cpp publishes, cod3_menukit_draw.cpp draws). Internal to src/ui/menus/.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "menukit/menukit.h"

namespace cod3::nativemenus {

// One menu system's page as laid out this frame, in the menus' 640x480 space of its player's view.
struct Shown {
  uint32_t system = 0;
  menukit::Look look = menukit::Look::kModern;
  std::vector<menukit::DrawItem> items;
  float part[4] = {0.0f, 0.0f, 1.0f, 1.0f};  // the player's view: x, y, width, height as shares of the picture
  int64_t ns = 0;                            // when (steady clock)
  std::string prompts;                       // the buttons line, in the chosen language
};

// Game thread: replaces that system's last layout.
void Publish(Shown shown);

// [acct2-bro] 2026-11-29 One player's menu box as shares of the picture (owner 02:10: "remember split-screen
// stuff"): that player's view (`part`, as Shown::part), kept between 4:3 and 16:9 and centered in the view, so a
// page keeps the shape it was laid out for in a cod3mp half view (32:9 on a 16:9 picture), a quarter view, on 21:9
// and 32:9 pictures and in custom windows. `aspect` is the picture's width / height (cod3::DisplayAspect). The
// drawer (where the page lands) and the pointer (cod3_menukit.cpp TakePointer) both use it, so they agree.
struct MenuBox {
  float x = 0.0f, y = 0.0f, w = 1.0f, h = 1.0f;
};

inline MenuBox MenuBoxInView(const float part[4], float aspect) {
  constexpr float kNarrowest = 4.0f / 3.0f, kWidest = 16.0f / 9.0f;
  MenuBox b;
  b.x = part[0], b.y = part[1], b.w = part[2], b.h = part[3];
  if (!(aspect > 0.0f) || !(part[2] > 0.0f) || !(part[3] > 0.0f)) return b;
  const float shape = aspect * part[2] / part[3];  // the view's own width / height
  if (shape > kWidest) {  // aspect * w / h = 16:9, centered across the view
    b.w = part[2] * kWidest / shape;
    b.x = part[0] + (part[2] - b.w) * 0.5f;
  } else if (shape < kNarrowest) {  // aspect * w / h = 4:3, centered down the view
    b.h = part[3] * shape / kNarrowest;
    b.y = part[1] + (part[3] - b.h) * 0.5f;
  }
  return b;
}

}  // namespace cod3::nativemenus
