// codclassic / codclassicmp - aim with the mouse through Call of Duty Classic's own PC mouse look. [bo1-mouse]
//
// Owner 2026-12-08 08:33 ("start bo1 and classic"). The Xbox Live Arcade program kept Call of Duty 1's PC mouse look
// (Quake III's CL_MouseMove; read in dev/x360-family/codclassic_360, x360-family's names):
//   campaign      CL_MouseMove 0x8205B048 (called once a command by 0x8205BF10); mouseDx[2] 0x834C4FF0,
//                 mouseDy[2] 0x834C4FF8, mouseIndex 0x834C5000; viewangles pitch 0x834C506C, yaw 0x834C5070; the
//                 cgame's sensitivity scale (zoom) 0x834C5028; cvar pointers sensitivity 0x834CEFC4, m_yaw 0x834CEFCC,
//                 m_pitch 0x834CEFD0, cl_mouseAccel 0x834CF210, m_filter 0x835533A4 (cvar value +0x1C, integer
//                 +0x20); frame msec 0x835564C0.
//   multiplayer   CL_MouseMove 0x8205CAD0 (caller 0x8205DBA0); 0x8353402C, 0x83534034, 0x8353403C; pitch 0x835340A8,
//                 yaw 0x835340AC; scale 0x83534060; sensitivity 0x83659360, m_yaw 0x8365936C, m_pitch 0x83659370,
//                 cl_mouseAccel 0x83912DEC, m_filter 0x8395BE4C; frame msec 0x8395F0E8.
// The game turns yaw by m_yaw x (sensitivity + cl_mouseAccel x rate) x the zoom scale x the counts in the slot it
// reads (or the two slots' mean with m_filter), then clears the other slot. On the 360 nothing fills the slots. Here
// the window's raw counts go into the slot about to be read, just before CL_MouseMove, so the game's own code turns
// the view at any frame rate: the counts are a sum, not a rate. As Black Ops' (bo1_mouse.cpp), World at War's
// (waw_mouse.cpp) and Call of Duty 4's (cod4_mouse.cpp); the motion queue and the pointer hold are inputkit's.
//
// Until this port has the F2 window (f2-function/codclassic-f2window), the sensitivity is set with
// codclassic_mouse_sens_own and codclassic_mouse_sensitivity; with the window the shared f2_mouse_sens row takes over.

#pragma once

#include <cstdint>

#include <rex/ui/ui_event.h>
#include <rex/ui/window.h>
#include <rex/ui/window_listener.h>

#include "inputkit/rex/pointer_capture.h"

namespace codclassic::mouse {

// codclassic_mouse_look and the keyboard pad (mnk_mode) both on.
bool Enabled();

// The game ran CL_MouseMove in the last 1.5 s: a level is playing (the front end and loads don't build commands).
bool InGameplay();

// The window's mouse: holds the pointer while a level plays and the window has focus, and hands the motion to the
// game. Added in CodClassicApp::OnPostSetup above the SDK's keyboard/mouse driver (z 0), which then doesn't see the
// motion.
class Listener : public rex::ui::WindowInputListener {
 public:
  rex::ui::Window* window = nullptr;

  void OnMouseMove(rex::ui::MouseEvent& e) override;
  void OnMouseDown(rex::ui::MouseEvent& e) override;

 private:
  void UpdateCapture();

  inputkit::rexui::PointerCapture capture_;
};

}  // namespace codclassic::mouse
