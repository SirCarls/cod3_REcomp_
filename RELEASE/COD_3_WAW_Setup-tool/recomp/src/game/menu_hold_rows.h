// cod3 - the Options rows of the buttons that are held or pressed: SPRINT BUTTON, USE ON CONTROLLER and USE ON
// KEYBOARD (menu_port_rows.h shows them with the others). [sens-1222] 2026-12-22, owner: "That option needs a complete
// audit. It really needs to be fleshed out, including the wording change."
//
// Each row says what the button does ("HOLD", "TAP OR HOLD", "PRESS", "HOLD 250 MS") and each label names its button,
// so sprint and Use can't be taken for one another. In split screen SPRINT BUTTON and USE ON CONTROLLER are the menu's
// player's own; USE ON KEYBOARD belongs to whoever has the keyboard and mouse.
#pragma once

#include <string>

namespace cod3::portrows {

// The Options pages' rows SPRINT BUTTON, USE ON CONTROLLER and USE ON KEYBOARD, for the player whose page it is.
class HoldRows {
 public:
  // `row` is one of kHoldRows (menu_port_rows.h), `player` 0 to 3.
  static std::string Value(int player, int row);
  static std::string Note(int player, int row);
  static bool Step(int player, int row, bool right);  // true when the setting changed

 private:
  static std::string Milliseconds(int ms);  // "PRESS" or "HOLD 250 MS"
  static bool StepController(int player, bool right);
  static bool StepKeyboard(bool right);
};

}  // namespace cod3::portrows
