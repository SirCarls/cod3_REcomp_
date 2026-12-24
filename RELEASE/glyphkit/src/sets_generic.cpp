// glyphkit - the generic set: any pad, and every controller button another set leaves out. [glyph-suite] 2026-12-01
//
// Our own simple geometry only. The face buttons are a diamond of four small dots with the one to press lit and a
// little larger; shoulders are L1 R1 L2 R2 caps, START / SELECT pills, the guide button a ring with a dot, the touch
// pad a wide rounded rectangle, the paddles P1..P4, BLACK / WHITE as BK / WH caps, capture a rounded square with a
// dot. This set draws every controller button; keys and mouse buttons belong to the keyboard set (false here).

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

// A small pill with a word, as wide as the word needs (squeezed past 1.8).
void WordPill(Canvas& c, const char* word) {
  const float h = 0.28f, t = c.Stroke(0.06f, 1.0f);
  const float w = std::min(std::max(Canvas::TextWidth(h, word, t) + 0.36f, 0.9f), 1.8f);
  const float x0 = 0.02f, y0 = 0.2f, x1 = x0 + w, y1 = 0.76f;
  c.width = x1 + 0.06f;
  parts::Cap(c, x0, y0, x1, y1, (y1 - y0) * 0.5f);
  c.Text((x0 + x1) * 0.5f, (y0 + y1) * 0.5f, h, word, t, Paint::kInk, w - 0.3f);
}

// A small cap with a short name (P1..P4, BK / WH).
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

// The face buttons: a diamond of four small dots (south, east, west, north), the one to press lit and larger.
void Diamond(Canvas& c, int lit) {
  c.width = 1.0f;
  const float off = 0.30f, small = 0.11f, big = 0.15f, d = c.ShadowOffset();
  const float px[4] = {kCx, kCx + off, kCx - off, kCx}, py[4] = {kCy + off, kCy, kCy, kCy - off};
  for (int i = 0; i < 4; ++i) c.Circle(px[i] + d, py[i] + d, i == lit ? big : small, Paint::kShadow);
  for (int i = 0; i < 4; ++i) {
    if (i != lit) c.Circle(px[i], py[i], small, Paint::kBase);
  }
  c.Circle(px[lit], py[lit], big, Paint::kInk);
}

// The guide button: a ring with a dot.
void GuideButton(Canvas& c) {
  c.width = 1.0f;
  parts::RoundButton(c, kCx, kCy, kR);
  c.Ring(kCx, kCy, 0.24f, c.Stroke(0.07f, 1.2f), Paint::kInk);
  c.Circle(kCx, kCy, 0.085f, Paint::kInk);
}

// The touch pad: a wide rounded rectangle.
void TouchPad(Canvas& c) {
  c.width = 1.7f;
  parts::Cap(c, 0.02f, 0.18f, 1.62f, 0.82f, 0.14f);
}

// Capture: a rounded square with a dot.
void CaptureButton(Canvas& c) {
  const float x0 = 0.02f, y0 = 0.12f, x1 = 0.74f, y1 = 0.84f;
  c.width = 0.8f;
  parts::Cap(c, x0, y0, x1, y1, 0.12f);
  c.Circle((x0 + x1) * 0.5f, (y0 + y1) * 0.5f, 0.13f, Paint::kInk);
}

}  // namespace

bool BuildGeneric(Canvas& c) {
  const gk_button b = c.ctx().button;
  if (DPadOrStick(c, b)) return true;
  switch (b) {
    case GK_BTN_SOUTH: Diamond(c, 0); return true;
    case GK_BTN_EAST: Diamond(c, 1); return true;
    case GK_BTN_WEST: Diamond(c, 2); return true;
    case GK_BTN_NORTH: Diamond(c, 3); return true;
    case GK_BTN_LB: Bumper(c, "L1"); return true;
    case GK_BTN_RB: Bumper(c, "R1"); return true;
    case GK_BTN_LT: Trigger(c, "L2"); return true;
    case GK_BTN_RT: Trigger(c, "R2"); return true;
    case GK_BTN_L3: StickClick(c, "L"); return true;
    case GK_BTN_R3: StickClick(c, "R"); return true;
    case GK_BTN_START: WordPill(c, "START"); return true;
    case GK_BTN_BACK: WordPill(c, "SELECT"); return true;
    case GK_BTN_GUIDE: GuideButton(c); return true;
    case GK_BTN_TOUCHPAD: TouchPad(c); return true;
    case GK_BTN_CAPTURE: CaptureButton(c); return true;
    case GK_BTN_BLACK: SmallCap(c, "BK"); return true;
    case GK_BTN_WHITE: SmallCap(c, "WH"); return true;
    case GK_BTN_PADDLE1: SmallCap(c, "P1"); return true;
    case GK_BTN_PADDLE2: SmallCap(c, "P2"); return true;
    case GK_BTN_PADDLE3: SmallCap(c, "P3"); return true;
    case GK_BTN_PADDLE4: SmallCap(c, "P4"); return true;
    default: return false;  // keys and mouse buttons: the keyboard set
  }
}

}  // namespace glyphkit
