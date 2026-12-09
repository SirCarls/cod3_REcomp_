// [menus-native] 2026-11-30 Big Red One's native Options: Finest Hour's drawer (fh/src/menus/fh_menus_draw.cpp,
// [acct2-fh]
// 2026-11-29), the drawer of both looks, Call of Duty 3's
// (recomp/src/ui/menus/cod3_menukit_draw.cpp, [waw-decomp/menus2] 2026-11-23) copied for Finest Hour (owner 02:09
// "Copy cod3's"), drawn with the F2 window's Dear ImGui from what bro_menus.cpp laid out (bro_menus_shown.h).
// menukit's items are in the menus' 640x480 space; here they land on the screen's 4:3 part in the middle, where the
// game's own menus are drawn.
//
// Modern (CoD3's: the owner's 2026-11-16 "a modern and left aligned menu", "more sleek while still keeping the in-game
// menu's look"): no solid blocks, a thin gold tick on the chosen page, a faint gold tint on the chosen row, hairlines,
// 2 px sliders with a small knob, CoD3's khaki and gold. Original: the game's own way (menukit's original metrics), a
// dark panel, an olive band on the chosen row and step arrows. Both in the F2 window's font for now (the game's own
// font and panel pictures are a later step, as in CoD3).
//
// Under both: the game's picture from the player's disc, or until the setup tool rips it, the game's color
// (MENU-STYLE-GUIDE.md section 3a), with a dark layer (`dim`) so the words read on it.

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <string>

#include <imgui.h>

#include "menus/bro_menus_shown.h"

namespace bro::menus {
namespace {

// The modern look's colors (CoD3's, f2-menus' mock-up, sleek version, 2026-11-16 14:20).
constexpr ImU32 kGold = IM_COL32(217, 178, 94, 255);
constexpr ImU32 kGoldLight = IM_COL32(240, 207, 134, 255);
constexpr ImU32 kText = IM_COL32(232, 228, 216, 255);
constexpr ImU32 kDim = IM_COL32(154, 149, 128, 255);
constexpr ImU32 kBand = IM_COL32(217, 178, 94, 23);
constexpr ImU32 kHair = IM_COL32(255, 255, 255, 16);
constexpr ImU32 kTrack = IM_COL32(255, 255, 255, 46);
// The original look's: a dark panel, khaki letters, an olive band on the chosen row.
constexpr ImU32 kPanel = IM_COL32(18, 20, 12, 206);
constexpr ImU32 kOliveBand = IM_COL32(104, 112, 66, 176);
constexpr ImU32 kKhaki = IM_COL32(214, 206, 170, 255);
constexpr ImU32 kChosen = IM_COL32(255, 240, 190, 255);
constexpr ImU32 kKhakiDim = IM_COL32(140, 136, 110, 255);
constexpr ImU32 kRuleLine = IM_COL32(214, 206, 170, 90);

void Text(ImDrawList* dl, float size, ImVec2 at, ImU32 col, const std::string& text, float wrap = 0.0f) {
  if (text.empty() || size < 4.0f) return;
  dl->AddText(ImGui::GetFont(), size, at, col, text.c_str(), nullptr, wrap);
}

float Width(float size, const std::string& text) {
  return ImGui::GetFont()->CalcTextSizeA(size, FLT_MAX, 0.0f, text.c_str()).x;
}

// Text centered on a box's height, from its left edge (right edge when `right`).
void BoxText(ImDrawList* dl, const Area& f, const menukit::Box& b, float size, ImU32 col, const std::string& text,
             bool right = false) {
  const ImVec2 a = f.At(b.x0, b.y0), z = f.At(b.x1, b.y1);
  const float y = (a.y + z.y - size) * 0.5f;
  const float x = right ? z.x - Width(size, text) : a.x;
  Text(dl, size, ImVec2(x, y), col, text);
}

// A filled triangle pointing `direction` (-1 left, 1 right, 2 up, 3 down) with its tip at `tip`.
void Triangle(ImDrawList* dl, ImVec2 tip, float size, int direction, ImU32 col) {
  const float h = size * 0.5f;
  const float dx = direction == -1 ? size : direction == 1 ? -size : 0.0f;
  const float dy = direction == 2 ? size : direction == 3 ? -size : 0.0f;
  const ImVec2 a = dx != 0.0f ? ImVec2(tip.x + dx, tip.y - h) : ImVec2(tip.x - h, tip.y + dy);
  const ImVec2 b = dx != 0.0f ? ImVec2(tip.x + dx, tip.y + h) : ImVec2(tip.x + h, tip.y + dy);
  dl->AddTriangleFilled(tip, a, b, col);
}

// A row's letters: the value of the chosen row stands out in the modern look, the whole chosen row in the original.
ImU32 RowColor(bool modern, bool focused, bool locked, bool value) {
  if (locked) return modern ? kDim : kKhakiDim;
  if (modern) return focused && value ? kGoldLight : kText;
  return focused ? kChosen : kKhaki;
}

}  // namespace

void Draw(const ImGuiIO& io, const Shown& s) {
  if (io.DisplaySize.x < 64.0f || io.DisplaySize.y < 64.0f) return;
  ImDrawList* dl = ImGui::GetBackgroundDrawList();  // under F2's own windows
  const Area f = AreaFor(io);
  const bool modern = s.look == menukit::Look::kModern;
  const float k = f.sy;  // pixels per menu unit, vertically (text sizes follow the height)
  // The backdrop over the whole screen (the paused game's own pause menu is under it), then the dark layer.
  dl->AddRectFilled(ImVec2(0, 0), io.DisplaySize, s.backdrop);
  const int shade = static_cast<int>(std::clamp(s.dim, 0.0f, 1.0f) * 255.0f + 0.5f);
  if (modern)
    dl->AddRectFilled(f.At(0, 0), f.At(640, 480), IM_COL32(12, 13, 8, shade));
  else
    dl->AddRectFilled(f.At(100, 76), f.At(548, 420), kPanel);
  for (const menukit::DrawItem& it : s.items) {
    const menukit::Box& b = it.box;
    const float h = b.y1 - b.y0;
    switch (it.what) {
      case menukit::What::kTitle:
        BoxText(dl, f, b, h * 0.78f * k, modern ? kGoldLight : kKhaki, it.text);
        break;
      case menukit::What::kRule:
        dl->AddLine(f.At(b.x0, b.y0), f.At(b.x1, b.y0), modern ? kHair : kRuleLine, std::max(1.0f, 0.5f * k));
        break;
      case menukit::What::kHighlight:
        if (modern) {
          dl->AddRectFilled(f.At(b.x0, b.y0), f.At(b.x1, b.y1), kBand);
          if (it.category) dl->AddRectFilled(f.At(b.x0, b.y0 + 4), f.At(b.x0 + 1.2f, b.y1 - 4), kGold);
        } else {
          dl->AddRectFilled(f.At(b.x0, b.y0), f.At(b.x1, b.y1), kOliveBand);
        }
        break;
      case menukit::What::kCategory:
        if (modern && it.focused) dl->AddRectFilled(f.At(b.x0 - 8, b.y0 + 5), f.At(b.x0 - 6.8f, b.y1 - 5), kGold);
        BoxText(dl, f, b, h * 0.62f * k, modern ? (it.focused ? kGold : kDim) : kKhaki,
                modern ? it.text : "< " + it.text + " >");
        break;
      case menukit::What::kLabel:
        BoxText(dl, f, b, h * 0.6f * k, RowColor(modern, it.focused, it.locked, false), it.text);
        break;
      case menukit::What::kValue:
        BoxText(dl, f, b, h * 0.6f * k, RowColor(modern, it.focused, it.locked, true), it.text, /*right=*/modern);
        break;
      case menukit::What::kGauge: {
        const ImVec2 a = f.At(b.x0, b.y0), z = f.At(b.x1, b.y1);
        const float cy = (a.y + z.y) * 0.5f, kx = a.x + it.fill * (z.x - a.x);
        if (modern) {
          dl->AddRectFilled(ImVec2(a.x, cy - 1.0f), ImVec2(z.x, cy + 1.0f), kTrack);
          dl->AddRectFilled(ImVec2(a.x, cy - 1.0f), ImVec2(kx, cy + 1.0f), kGold);
          dl->AddCircleFilled(ImVec2(kx, cy), std::max(3.0f, 2.6f * k), it.focused ? kGoldLight : kText);
        } else {
          dl->AddRect(a, z, kKhakiDim);
          dl->AddRectFilled(ImVec2(a.x + 1.0f, a.y + 1.0f), ImVec2(std::max(a.x + 1.0f, kx - 1.0f), z.y - 1.0f),
                            it.focused ? kChosen : kKhaki);
        }
        break;
      }
      case menukit::What::kArrows: {
        const ImVec2 a = f.At(b.x0, b.y0), z = f.At(b.x1, b.y1);
        const float cy = (a.y + z.y) * 0.5f, size = (z.y - a.y) * 0.45f;
        const ImU32 col = it.focused ? kChosen : kKhakiDim;
        Triangle(dl, ImVec2(a.x, cy), size, -1, col);
        Triangle(dl, ImVec2(z.x, cy), size, 1, col);
        break;
      }
      case menukit::What::kNote: {
        const ImVec2 a = f.At(b.x0, b.y0), z = f.At(b.x1, b.y1);
        Text(dl, 11.0f * k, a, modern ? kDim : kKhakiDim, it.text, z.x - a.x);
        break;
      }
      case menukit::What::kScroll: {
        const ImVec2 a = f.At(b.x0, b.y0), z = f.At(b.x1, b.y1);
        const bool down = it.fill > 0.5f;
        const ImVec2 tip((a.x + z.x) * 0.5f, down ? z.y : a.y);
        Triangle(dl, tip, 6.0f * k, down ? 3 : 2, modern ? kDim : kKhakiDim);
        break;
      }
    }
  }
  // The buttons line.
  Text(dl, 11.0f * k, f.At(modern ? 48.0f : 118.0f, modern ? 446.0f : 400.0f), modern ? kDim : kKhakiDim, s.prompts);
}

}  // namespace bro::menus
