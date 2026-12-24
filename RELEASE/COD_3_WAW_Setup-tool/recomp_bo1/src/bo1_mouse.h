// bo1 / bo1mp - aim with the mouse through Black Ops' own PC mouse look. [bo1-mouse]
//
// Owner 2026-12-08 08:33 ("start bo1 and classic"): Black Ops' mouse only pushed the SDK's emulated right stick
// (mnk_mouse), so the shared cross-game sensitivity scale (F2 > CONTROLS > Mouse) couldn't reach it. The Xbox 360
// program kept the PC's mouse look, as World at War's did (read in dev/x360-family/bo1_360, decomp.zip):
//   campaign      CL_MouseMove 0x823E98A8 calls CL_GetMouseMovement 0x823E97B8 (r3 = clientActive_t, stride 0x1FFCD8,
//                 local client 0 at *(0x83637C88)); mouseDx[2] +0x1AD8, mouseDy[2] +0x1AE0, mouseIndex +0x1AE8;
//                 viewangles pitch +0x1B94, yaw +0x1B98; the cgame's FOV sensitivity scale +0x1B1C (CL 0x823E3488);
//                 sensitivity dvar pointer 0x8361CF68 (value +0x18), m_yaw 0x8361CF74, frame msec 0x83637658.
//   multiplayer   CL_MouseMove 0x82247F98 calls 0x82247EA8 (stride 0x1A9500, base word 0x82982A08); +0x2754, +0x275C,
//                 +0x2764; pitch +0x27FC, yaw +0x2800; scale +0x2784; sensitivity 0x829666F8, m_yaw 0x8296670C,
//                 frame msec 0x8297E828.
// On the 360 nothing fills those counts. Here the window's raw mouse counts go into the slot being filled just before
// the game reads it, so the game's own code turns the view: count x sensitivity x m_yaw (0.022) degrees, with its own
// zoom scale, m_filter, cl_mouseAccel and turret limits, at any frame rate (the counts are a sum, not a rate). The same
// way as World at War's (waw_mouse.cpp) and Call of Duty 4's (cod4_mouse.cpp); the motion queue and the pointer hold
// are the shared inputkit's.

#pragma once

#include <cstdint>

#include <rex/ui/ui_event.h>
#include <rex/ui/window.h>
#include <rex/ui/window_listener.h>

#include "inputkit/rex/pointer_capture.h"

namespace bo1::mouse {

// bo1_mouse_look and the keyboard pad (mnk_mode) both on.
bool Enabled();

// The game read mouse counts in the last 1.5 s: gameplay (a menu or a load stops the reads).
bool InGameplay();

// The window's mouse: holds the pointer (relative mode, else re-centering) while the game reads mouse counts, the
// window has focus and the F2 window isn't using the input, and hands the motion to the game. Added in
// Bo1App::OnPostSetup above the SDK's keyboard/mouse driver, which then doesn't see the motion (so mnk_mouse can't
// turn the view a second time).
class Listener : public rex::ui::WindowInputListener {
 public:
  rex::ui::Window* window = nullptr;

  void OnMouseMove(rex::ui::MouseEvent& e) override;
  void OnMouseDown(rex::ui::MouseEvent& e) override;

 private:
  void UpdateCapture();

  inputkit::rexui::PointerCapture capture_;
};

}  // namespace bo1::mouse
