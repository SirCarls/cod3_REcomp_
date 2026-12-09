// [menus-native] 2026-11-30 Big Red One's native Options (Finest Hour's fh_menus_shown.h): what bro_menus.cpp laid out
// this frame, for bro_menus_draw.cpp to
// draw (Call of Duty 3's cod3_menukit_shown.h). Internal to src/menus/.
#pragma once

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include <imgui.h>

#include "menukit/menukit.h"

namespace bro::menus {

struct Shown {
  menukit::Look look = menukit::Look::kModern;
  std::vector<menukit::DrawItem> items;
  std::string prompts;                     // the buttons line
  uint32_t backdrop = IM_COL32(59, 69, 39, 255);  // the game's color (pause_options.toml [menu.backdrop] fallback)
  float dim = 0.72f;                       // the dark layer under the page
};

// Where the menus' 640x480 space lands on the screen: the screen's 4:3 part in the middle, where the game's own 2D
// (its HUD and menus) is drawn (ngl_present.c), so the page sits where the game's pause menu does.
struct Area {
  float x = 0, y = 0, sx = 1, sy = 1;  // screen = x + menu_x * sx, y + menu_y * sy
  ImVec2 At(float mx, float my) const { return ImVec2(x + mx * sx, y + my * sy); }
  float MenuX(float screen_x) const { return (screen_x - x) / sx; }
  float MenuY(float screen_y) const { return (screen_y - y) / sy; }
};

inline Area AreaFor(const ImGuiIO& io) {
  const float w = io.DisplaySize.x, h = io.DisplaySize.y;
  const float box_w = std::min(w, h * 4.0f / 3.0f), box_h = box_w * 3.0f / 4.0f;
  Area f;
  f.x = (w - box_w) * 0.5f;
  f.y = (h - box_h) * 0.5f;
  f.sx = box_w / 640.0f;
  f.sy = box_h / 480.0f;
  return f;
}

// bro_menus_draw.cpp: the page, on ImGui's background draw list (under F2's own windows).
void Draw(const ImGuiIO& io, const Shown& shown);

}  // namespace bro::menus
