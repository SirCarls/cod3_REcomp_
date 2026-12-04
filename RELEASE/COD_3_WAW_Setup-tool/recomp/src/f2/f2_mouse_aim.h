// f2 - CONTROLS > Mouse's "Mouse aim": one choice for the two switches that decide what the mouse does in play.
// [acct2-main] 2026-11-28
//
// Owner 2026-11-28 09:01: "REALLY go over the control options for edge cases ... really get the cod3 controls ported
// to the others". Call of Duty 3's Mouse tab (ui/hud_overlay.cpp DrawControlsMouse) has one "Mouse aim" choice: raw
// input, right-stick emulation or off. The ports had two separate boxes instead: "The mouse turns the view" (the
// SDK's mnk_mouse) and "Aim with the game's own mouse look" (<game>_mouse_look). Those read as if both had to be on,
// and the first one's help ("Off: the mouse is for the menus only") was wrong while the game's own mouse look was on.
//
// What the two switches do in each port (read 2026-11-28):
// - The game's own mouse look (waw_mouse.cpp, cod4_mouse.cpp, cod2_pc_input.cpp): while the game holds the pointer,
//   the motion is the game's alone, so the SDK's driver never turns the right stick as well.
// - mnk_mouse (the SDK's mnk_input_driver.cpp, off by default; World at War, Call of Duty 4 and Black Ops start it on):
//   the mouse moves the right stick. With the game's own mouse look that is only in the menus.
//
// So: the game's own mouse look decides, and mnk_mouse is left as it is under it (the menus keep what the port gave
// them). Right-stick emulation is the mouse look off and mnk_mouse on; Off is both off. Call of Duty 3 has the other
// rule (its raw input never takes the motion from the driver, so there raw input turns mnk_mouse off) and keeps its
// own row.
//
// Header only, no ImGui, so the rule can be checked by itself (dev/agents/acct2-main/f2-controls-test.cpp).
#pragma once

namespace f2::mouse_aim {

enum Mode : int {
  kGameLook = 0,  // the game's own mouse look (Call of Duty 3: raw input)
  kStick = 1,     // the SDK's mouse-to-right-stick emulation
  kOff = 2,       // the mouse aims nothing (the menus may still use it)
};

// The mode the two switches are in. `has_look`: the game has its own mouse look setting.
constexpr Mode ModeOf(bool has_look, bool look, bool stick) {
  if (has_look && look) return kGameLook;
  return stick ? kStick : kOff;
}

struct Switches {
  bool look;   // the game's own mouse look (ignored without one)
  bool stick;  // mnk_mouse
};

// The switches for `mode`, from the ones now. kGameLook keeps mnk_mouse (the menus' stick) as it is.
constexpr Switches SwitchesFor(Mode mode, bool has_look, Switches now) {
  switch (mode) {
    case kGameLook:
      return has_look ? Switches{true, now.stick} : Switches{false, true};  // no own look: the stick is the aim
    case kStick:
      return {false, true};
    case kOff:
    default:
      return {false, false};
  }
}

// The choices a game shows: all three with its own mouse look, else the last two. `first` is the first one shown.
constexpr int FirstShown(bool has_look) { return has_look ? kGameLook : kStick; }

}  // namespace f2::mouse_aim
