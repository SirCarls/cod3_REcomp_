// cod3 - F2 > CONTROLS > Controller > "Hold or press": the Sprint button and how long Use is held, for each player.
// [sens-1222] 2026-12-22 The same settings and words as the game's own Options rows (game/menu_hold_rows.h).
#pragma once

#include <span>

namespace cod3::ui {

// The F2 menu's section "Hold or press": the sprint button and the two Use times.
class HoldOrPress {
 public:
  static bool Draw();  // the section; true when a setting changed
  // Every setting of the section, for the tab's reset.
  static std::span<const char* const> Settings();

 private:
  static bool DrawSprint(int player);
  static bool DrawUseOnController(int player);
  static bool DrawUseOnKeyboard();
  static bool DrawOtherPlayers();
};

}  // namespace cod3::ui
