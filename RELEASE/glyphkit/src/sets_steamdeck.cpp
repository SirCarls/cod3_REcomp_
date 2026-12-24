// glyphkit - the Steam Deck set. [glyph-suite] 2026-12-01
//
// Our own simple geometry only: A B X Y on flat round buttons, L1 R1 L2 R2 caps, the back buttons L4 R4 L5 R5 as
// small caps, the view button (two small rounded rectangles) and the menu button (three lines) on small rounded caps,
// the guide button as a rounded box with "STEAM" in our own font (no maker's logo), the quick access button as a
// rounded box with three dots, and a trackpad as a rounded square pad.

#include <algorithm>
#include <cmath>
#include <vector>

#include "canvas.h"

namespace glyphkit {
namespace {

constexpr float kPi = 3.14159265358979f;
constexpr float kCx = 0.48f, kCy = 0.48f, kR = 0.46f;  // a full-size round button in a 1.0-wide glyph

float Rim(const Canvas& c) { return c.Stroke(0.05f, 1.0f); }

// A rounded box as a polygon with its own radius at each corner (top left, top right, bottom right, bottom left),
// shrunk by `in` on every side (its radii with it).
std::vector<float> RoundRectPoly(float x0, float y0, float x1, float y1, const float r[4], float in) {
  x0 += in;
  y0 += in;
  x1 -= in;
  y1 -= in;
  const float px[4] = {x0, x1, x1, x0}, py[4] = {y0, y0, y1, y1};
  const float sx[4] = {1.0f, -1.0f, -1.0f, 1.0f}, sy[4] = {1.0f, 1.0f, -1.0f, -1.0f};  // from a corner inward
  const float start[4] = {kPi, kPi * 1.5f, 0.0f, kPi * 0.5f};
  std::vector<float> pts;
  for (int k = 0; k < 4; ++k) {
    const float rr = std::max(0.0f, r[k] - in);
    if (rr <= 0.0f) {
      pts.push_back(px[k]);
      pts.push_back(py[k]);
      continue;
    }
    const float ox = px[k] + sx[k] * rr, oy = py[k] + sy[k] * rr;
    for (int i = 0; i <= 6; ++i) {
      const float t = start[k] + kPi * 0.5f * float(i) / 6.0f;
      pts.push_back(ox + std::cos(t) * rr);
      pts.push_back(oy + std::sin(t) * rr);
    }
  }
  return pts;
}

// A cap with its own radius at each corner: shadow, body, rim.
void ShapedCap(Canvas& c, float x0, float y0, float x1, float y1, const float r[4]) {
  const float d = c.ShadowOffset(), rim = Rim(c);
  c.Polygon(RoundRectPoly(x0 + d, y0 + d, x1 + d, y1 + d, r, 0.0f), Paint::kShadow);
  c.Polygon(RoundRectPoly(x0, y0, x1, y1, r, 0.0f), Paint::kBody);
  c.PolygonRing(RoundRectPoly(x0, y0, x1, y1, r, rim * 0.5f), rim, Paint::kRim);
}

// A name centered on a cap, cap height h, squeezed to the cap's width less a margin.
void CapText(Canvas& c, float x0, float y0, float x1, float y1, const char* text, float h) {
  c.Text((x0 + x1) * 0.5f, (y0 + y1) * 0.5f, h, text, c.Stroke(h * 0.2f, 1.0f), Paint::kInk, (x1 - x0) - 0.2f);
}

// L1 / R1: a wide flat cap with its name.
void Bumper(Canvas& c, const char* name) {
  const float x0 = 0.02f, y0 = 0.18f, x1 = 1.44f, y1 = 0.80f;
  c.width = 1.5f;
  parts::Cap(c, x0, y0, x1, y1, 0.16f);
  CapText(c, x0, y0, x1, y1, name, 0.34f);
}

// L2 / R2: a cap with a rounded top.
void Trigger(Canvas& c, const char* name) {
  const float x0 = 0.02f, y0 = 0.04f, x1 = 1.14f, y1 = 0.92f;
  const float r[4] = {0.32f, 0.32f, 0.12f, 0.12f};
  c.width = 1.2f;
  ShapedCap(c, x0, y0, x1, y1, r);
  CapText(c, x0, y0 + 0.06f, x1, y1, name, 0.36f);
}

// A small cap with a short name (the back buttons L4 R4 L5 R5).
void SmallCap(Canvas& c, const char* name) {
  const float x0 = 0.02f, y0 = 0.16f, x1 = 0.94f, y1 = 0.80f;
  c.width = 1.0f;
  parts::Cap(c, x0, y0, x1, y1, 0.14f);
  CapText(c, x0, y0, x1, y1, name, 0.32f);
}

// L3 / R3: a stick top with its letter and a ring around the top for the press.
void StickClick(Canvas& c, const char* letter) {
  c.width = 1.0f;
  parts::Stick(c, kCx, kCy, kR, "", letter);
  c.Ring(kCx, kCy, kR * 0.79f, c.Stroke(0.04f, 1.0f), Paint::kDetail);
}

// The D-pad's lit arms for a D-pad button, or nullptr.
const char* DPadArms(gk_button b) {
  switch (b) {
    case GK_BTN_DPAD: return "";
    case GK_BTN_DPAD_UP: return "^";
    case GK_BTN_DPAD_DOWN: return "v";
    case GK_BTN_DPAD_LEFT: return "<";
    case GK_BTN_DPAD_RIGHT: return ">";
    case GK_BTN_DPAD_UPDOWN: return "^v";
    case GK_BTN_DPAD_LEFTRIGHT: return "<>";
    default: return nullptr;
  }
}

// The arrows for a stick button and which stick it is, or nullptr.
const char* StickArrows(gk_button b, bool* right) {
  *right = false;
  switch (b) {
    case GK_BTN_LSTICK: return "^v<>";
    case GK_BTN_LSTICK_UP: return "^";
    case GK_BTN_LSTICK_DOWN: return "v";
    case GK_BTN_LSTICK_LEFT: return "<";
    case GK_BTN_LSTICK_RIGHT: return ">";
    case GK_BTN_LSTICK_UPDOWN: return "^v";
    case GK_BTN_LSTICK_LEFTRIGHT: return "<>";
    default: break;
  }
  *right = true;
  switch (b) {
    case GK_BTN_RSTICK: return "^v<>";
    case GK_BTN_RSTICK_UP: return "^";
    case GK_BTN_RSTICK_DOWN: return "v";
    case GK_BTN_RSTICK_LEFT: return "<";
    case GK_BTN_RSTICK_RIGHT: return ">";
    case GK_BTN_RSTICK_UPDOWN: return "^v";
    case GK_BTN_RSTICK_LEFTRIGHT: return "<>";
    default: return nullptr;
  }
}

// The D-pad or a stick (letters L / R); false when b is neither.
bool DPadOrStick(Canvas& c, gk_button b) {
  if (const char* arms = DPadArms(b)) {
    c.width = 1.0f;
    parts::DPad(c, kCx, kCy, 0.92f, arms);
    return true;
  }
  bool right = false;
  if (const char* arrows = StickArrows(b, &right)) {
    c.width = 1.0f;
    parts::Stick(c, kCx, kCy, kR, arrows, right ? "R" : "L");
    return true;
  }
  return false;
}

// A lettered flat round face button.
void Face(Canvas& c, const char* letter) {
  c.width = 1.0f;
  parts::RoundButton(c, kCx, kCy, kR);
  c.Text(kCx, kCy, 0.5f, letter, c.Stroke(0.085f, 1.2f), Paint::kInk);
}

// The small rounded cap the view and menu buttons sit on; returns its middle.
void SmallSquare(Canvas& c, float* x, float* y) {
  const float x0 = 0.02f, y0 = 0.14f, x1 = 0.74f, y1 = 0.82f;
  c.width = 0.8f;
  parts::Cap(c, x0, y0, x1, y1, 0.16f);
  *x = (x0 + x1) * 0.5f;
  *y = (y0 + y1) * 0.5f;
}

// The view button: two overlapping small rounded rectangles, outlined.
void ViewButton(Canvas& c) {
  float x = 0.0f, y = 0.0f;
  SmallSquare(c, &x, &y);
  const float t = c.Stroke(0.045f, 1.0f);
  c.BoxRing(x - 0.15f, y - 0.13f, x + 0.05f, y + 0.03f, 0.03f, t, Paint::kInk);
  c.BoxRing(x - 0.05f, y - 0.03f, x + 0.15f, y + 0.13f, 0.03f, t, Paint::kInk);
}

// The menu button: three short lines.
void MenuButton(Canvas& c) {
  float x = 0.0f, y = 0.0f;
  SmallSquare(c, &x, &y);
  const float t = c.Stroke(0.05f, 1.0f), half = 0.14f;
  for (int i = -1; i <= 1; ++i) {
    const float ly = y + 0.1f * float(i);
    c.Line(x - half, ly, x + half, ly, t, Paint::kInk);
  }
}

// The guide button: a rounded box with "STEAM", squeezed to fit.
void SteamButton(Canvas& c) {
  const float x0 = 0.02f, y0 = 0.18f, x1 = 1.44f, y1 = 0.80f;
  c.width = 1.5f;
  parts::Cap(c, x0, y0, x1, y1, 0.16f);
  c.Text((x0 + x1) * 0.5f, (y0 + y1) * 0.5f, 0.30f, "STEAM", c.Stroke(0.06f, 1.0f), Paint::kInk, (x1 - x0) - 0.24f);
}

// The quick access button: a rounded box with three dots.
void QuickAccessButton(Canvas& c) {
  const float x0 = 0.02f, y0 = 0.2f, x1 = 0.94f, y1 = 0.76f;
  c.width = 1.0f;
  parts::Cap(c, x0, y0, x1, y1, 0.16f);
  const float y = (y0 + y1) * 0.5f, x = (x0 + x1) * 0.5f, r = std::max(0.055f, c.Px(1.0f));
  for (int i = -1; i <= 1; ++i) c.Circle(x + 0.18f * float(i), y, r, Paint::kInk);
}

// A trackpad: a rounded square pad with a small ring where the thumb goes.
void TrackPad(Canvas& c) {
  const float x0 = 0.02f, y0 = 0.02f, x1 = 0.94f, y1 = 0.94f;
  c.width = 1.0f;
  parts::Cap(c, x0, y0, x1, y1, 0.18f);
  c.Ring((x0 + x1) * 0.5f, (y0 + y1) * 0.5f, 0.12f, c.Stroke(0.04f, 1.0f), Paint::kInk);
}

}  // namespace

bool BuildSteamDeck(Canvas& c) {
  if (c.ctx().family != GK_FAMILY_STEAMDECK) return false;
  const gk_button b = c.ctx().button;
  if (DPadOrStick(c, b)) return true;
  switch (b) {
    case GK_BTN_SOUTH: Face(c, "A"); return true;
    case GK_BTN_EAST: Face(c, "B"); return true;
    case GK_BTN_WEST: Face(c, "X"); return true;
    case GK_BTN_NORTH: Face(c, "Y"); return true;
    case GK_BTN_LB: Bumper(c, "L1"); return true;
    case GK_BTN_RB: Bumper(c, "R1"); return true;
    case GK_BTN_LT: Trigger(c, "L2"); return true;
    case GK_BTN_RT: Trigger(c, "R2"); return true;
    case GK_BTN_L3: StickClick(c, "L"); return true;
    case GK_BTN_R3: StickClick(c, "R"); return true;
    case GK_BTN_PADDLE1: SmallCap(c, "L4"); return true;
    case GK_BTN_PADDLE2: SmallCap(c, "R4"); return true;
    case GK_BTN_PADDLE3: SmallCap(c, "L5"); return true;
    case GK_BTN_PADDLE4: SmallCap(c, "R5"); return true;
    case GK_BTN_BACK: ViewButton(c); return true;
    case GK_BTN_START: MenuButton(c); return true;
    case GK_BTN_GUIDE: SteamButton(c); return true;
    case GK_BTN_CAPTURE: QuickAccessButton(c); return true;
    case GK_BTN_TOUCHPAD: TrackPad(c); return true;
    default: return false;  // BLACK / WHITE: the generic set
  }
}

}  // namespace glyphkit
