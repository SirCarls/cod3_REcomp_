// glyphkit - the Nintendo sets: Switch Pro, Joy-Con and GameCube. [glyph-suite] 2026-12-01
//
// Our own simple geometry only. Switch / Joy-Con: face letters by position (A east, B south, X north, Y west), L R
// ZL ZR caps, small round + and -, HOME as a round button with a small house made of a triangle and a box (not the
// maker's icon), capture as a rounded square with a dot. Joy-Con: smaller face buttons, the D-pad as four separate
// small round buttons, SL / SR. GameCube: a big round A, a smaller round B, X and Y as curved beans around A, Z, L / R
// wide caps, START, the C stick as a small stick top with "C"; no bumper, BACK or guide (the generic set draws those).

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

#include "canvas.h"

namespace glyphkit {
namespace {

constexpr float kPi = 3.14159265358979f;
constexpr float kCx = 0.48f, kCy = 0.48f, kR = 0.46f;  // a full-size round button in a 1.0-wide glyph
constexpr float kSmallCx = 0.38f, kSmallR = 0.34f;     // a small round button in a 0.8-wide glyph
constexpr float kMidCx = 0.40f, kMidR = 0.36f;         // a smaller face button in a 0.84-wide glyph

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

// A bean: a band along a circle (center ox, oy; radius R; half its width hw, less `in`) from angle a0 to a1
// (radians, a1 > a0), with round ends, as a polygon. The GameCube's X and Y.
std::vector<float> BeanPoly(float ox, float oy, float R, float hw, float a0, float a1, float in) {
  const float w = hw - in;
  const int n = 12, m = 8;  // pieces along each side, pieces around each end
  std::vector<float> pts;
  for (int i = 0; i <= n; ++i) {  // the outer side
    const float t = a0 + (a1 - a0) * float(i) / float(n);
    pts.push_back(ox + std::cos(t) * (R + w));
    pts.push_back(oy + std::sin(t) * (R + w));
  }
  const float ex = ox + std::cos(a1) * R, ey = oy + std::sin(a1) * R;
  for (int i = 1; i < m; ++i) {  // round the far end
    const float t = a1 + kPi * float(i) / float(m);
    pts.push_back(ex + std::cos(t) * w);
    pts.push_back(ey + std::sin(t) * w);
  }
  for (int i = 0; i <= n; ++i) {  // the inner side, back
    const float t = a1 - (a1 - a0) * float(i) / float(n);
    pts.push_back(ox + std::cos(t) * (R - w));
    pts.push_back(oy + std::sin(t) * (R - w));
  }
  const float sx = ox + std::cos(a0) * R, sy = oy + std::sin(a0) * R;
  for (int i = 1; i < m; ++i) {  // round the near end
    const float t = a0 + kPi + kPi * float(i) / float(m);
    pts.push_back(sx + std::cos(t) * w);
    pts.push_back(sy + std::sin(t) * w);
  }
  return pts;
}

// A name centered on a cap, cap height h, squeezed to the cap's width less a margin.
void CapText(Canvas& c, float x0, float y0, float x1, float y1, const char* text, float h) {
  c.Text((x0 + x1) * 0.5f, (y0 + y1) * 0.5f, h, text, c.Stroke(h * 0.2f, 1.0f), Paint::kInk, (x1 - x0) - 0.2f);
}

// L / R (and the GameCube's Z): a wide flat cap with its name.
void Bumper(Canvas& c, const char* name, float x1) {
  const float x0 = 0.02f, y0 = 0.18f, y1 = 0.80f;
  c.width = x1 + 0.06f;
  parts::Cap(c, x0, y0, x1, y1, 0.16f);
  CapText(c, x0, y0, x1, y1, name, 0.34f);
}

// ZL / ZR (and the GameCube's L / R): a cap with a rounded top.
void Trigger(Canvas& c, const char* name, float x1, float top) {
  const float x0 = 0.02f, y0 = 0.04f, y1 = 0.92f;
  const float r[4] = {top, top, 0.12f, 0.12f};
  c.width = x1 + 0.06f;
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

// A small cap with a short name (SL / SR).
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

// A lettered round face button.
void Face(Canvas& c, float cx, float r, const char* letter) {
  c.width = cx + r + 0.06f;
  parts::RoundButton(c, cx, kCy, r);
  c.Text(cx, kCy, r * 1.09f, letter, c.Stroke(r * 0.2f, 1.2f), Paint::kInk);
}

void SmallButton(Canvas& c) {
  c.width = 0.8f;
  parts::RoundButton(c, kSmallCx, kCy, kSmallR);
}

// + and -: small round buttons with the sign drawn as lines.
void SignButton(Canvas& c, bool plus) {
  SmallButton(c);
  const float t = c.Stroke(0.075f, 1.2f), d = 0.15f;
  c.Line(kSmallCx - d, kCy, kSmallCx + d, kCy, t, Paint::kInk);
  if (plus) c.Line(kSmallCx, kCy - d, kSmallCx, kCy + d, t, Paint::kInk);
}

// HOME: a round button with a small house made of a triangle (the roof) and a box.
void HomeButton(Canvas& c) {
  c.width = 1.0f;
  parts::RoundButton(c, kCx, kCy, kR);
  c.Triangle(kCx - 0.21f, kCy - 0.01f, kCx, kCy - 0.21f, kCx + 0.21f, kCy - 0.01f, Paint::kInk);
  c.Box(kCx - 0.13f, kCy - 0.04f, kCx + 0.13f, kCy + 0.18f, 0.02f, Paint::kInk);
}

// Capture: a rounded square with a dot.
void CaptureButton(Canvas& c) {
  const float x0 = 0.02f, y0 = 0.12f, x1 = 0.74f, y1 = 0.84f;
  c.width = 0.8f;
  parts::Cap(c, x0, y0, x1, y1, 0.12f);
  c.Circle((x0 + x1) * 0.5f, (y0 + y1) * 0.5f, 0.13f, Paint::kInk);
}

// The Joy-Con's D-pad: four separate small round buttons with arrow heads; the pressed ones lit.
void JoyConArrows(Canvas& c, const char* lit) {
  c.width = 1.0f;
  const float off = 0.29f, r = 0.165f, d = c.ShadowOffset(), rim = Rim(c);
  const float px[4] = {kCx, kCx, kCx - off, kCx + off}, py[4] = {kCy - off, kCy + off, kCy, kCy};
  const char dir[4] = {'^', 'v', '<', '>'};
  for (int i = 0; i < 4; ++i) c.Circle(px[i] + d, py[i] + d, r, Paint::kShadow);
  for (int i = 0; i < 4; ++i) c.Circle(px[i], py[i], r, Paint::kBody);
  for (int i = 0; i < 4; ++i) {
    if (std::strchr(lit, dir[i]) != nullptr) c.Circle(px[i], py[i], r - rim, Paint::kDetail);
  }
  for (int i = 0; i < 4; ++i) c.Ring(px[i], py[i], r - rim * 0.5f, rim, Paint::kRim);
  for (int i = 0; i < 4; ++i) parts::Arrow(c, px[i], py[i], r * 0.95f, dir[i], Paint::kInk);
}

// A GameCube bean (X or Y) with its letter at the middle of the band.
void Bean(Canvas& c, float ox, float oy, float a0, float a1, const char* letter) {
  const float R = 0.75f, hw = 0.16f, d = c.ShadowOffset(), rim = Rim(c);
  c.Polygon(BeanPoly(ox + d, oy + d, R, hw, a0, a1, 0.0f), Paint::kShadow);
  c.Polygon(BeanPoly(ox, oy, R, hw, a0, a1, 0.0f), Paint::kBody);
  c.PolygonRing(BeanPoly(ox, oy, R, hw, a0, a1, rim * 0.5f), rim, Paint::kRim);
  const float mid = (a0 + a1) * 0.5f;
  c.Text(ox + std::cos(mid) * R, oy + std::sin(mid) * R, 0.28f, letter, c.Stroke(0.065f, 1.0f), Paint::kInk);
}

bool BuildGameCube(Canvas& c, gk_button b) {
  const float spread = 24.0f * kPi / 180.0f;  // half the angle a bean covers
  bool right = false;
  if (const char* arrows = StickArrows(b, &right)) {
    if (right) {  // the C stick: a small stick top with "C"
      c.width = 0.9f;
      parts::Stick(c, 0.42f, kCy, 0.38f, arrows, "C");
    } else {  // the control stick: no letter, a small grip ring on its top
      c.width = 1.0f;
      parts::Stick(c, kCx, kCy, kR, arrows, nullptr);
      c.Ring(kCx, kCy, kR * 0.28f, c.Stroke(0.04f, 1.0f), Paint::kInk);
    }
    return true;
  }
  if (const char* arms = DPadArms(b)) {  // a small D-pad
    c.width = 1.0f;
    parts::DPad(c, kCx, kCy, 0.80f, arms);
    return true;
  }
  switch (b) {
    case GK_BTN_SOUTH: Face(c, kCx, kR, "A"); return true;
    case GK_BTN_WEST: Face(c, kMidCx, kMidR, "B"); return true;
    case GK_BTN_EAST:  // X: a tall bean right of A, curving round it
      c.width = 0.48f;
      Bean(c, -0.505f, kCy, -spread, spread, "X");
      return true;
    case GK_BTN_NORTH:  // Y: a wide bean above A, curving round it
      c.width = 1.0f;
      Bean(c, kCx, 1.21f, kPi * 1.5f - spread, kPi * 1.5f + spread, "Y");
      return true;
    case GK_BTN_RB: Bumper(c, "Z", 1.14f); return true;
    case GK_BTN_LT: Trigger(c, "L", 1.44f, 0.30f); return true;
    case GK_BTN_RT: Trigger(c, "R", 1.44f, 0.30f); return true;
    case GK_BTN_START: WordPill(c, "START"); return true;
    default: return false;  // LB, BACK, GUIDE, stick clicks and the rest: the generic set
  }
}

bool BuildSwitch(Canvas& c, gk_button b, bool joycon) {
  if (const char* arms = DPadArms(b)) {
    if (joycon) {
      JoyConArrows(c, arms);
    } else {
      c.width = 1.0f;
      parts::DPad(c, kCx, kCy, 0.92f, arms);
    }
    return true;
  }
  bool right = false;
  if (const char* arrows = StickArrows(b, &right)) {
    c.width = 1.0f;
    parts::Stick(c, kCx, kCy, kR, arrows, right ? "R" : "L");
    return true;
  }
  const float fx = joycon ? kMidCx : kCx, fr = joycon ? kMidR : kR;
  switch (b) {
    case GK_BTN_EAST: Face(c, fx, fr, "A"); return true;
    case GK_BTN_SOUTH: Face(c, fx, fr, "B"); return true;
    case GK_BTN_NORTH: Face(c, fx, fr, "X"); return true;
    case GK_BTN_WEST: Face(c, fx, fr, "Y"); return true;
    case GK_BTN_LB: Bumper(c, "L", 1.44f); return true;
    case GK_BTN_RB: Bumper(c, "R", 1.44f); return true;
    case GK_BTN_LT: Trigger(c, "ZL", 1.14f, 0.32f); return true;
    case GK_BTN_RT: Trigger(c, "ZR", 1.14f, 0.32f); return true;
    case GK_BTN_L3: StickClick(c, "L"); return true;
    case GK_BTN_R3: StickClick(c, "R"); return true;
    case GK_BTN_START: SignButton(c, true); return true;
    case GK_BTN_BACK: SignButton(c, false); return true;
    case GK_BTN_GUIDE: HomeButton(c); return true;
    case GK_BTN_CAPTURE: CaptureButton(c); return true;
    case GK_BTN_PADDLE1:
      if (!joycon) return false;
      SmallCap(c, "SL");
      return true;
    case GK_BTN_PADDLE2:
      if (!joycon) return false;
      SmallCap(c, "SR");
      return true;
    default: return false;  // touch pad, BLACK / WHITE, PADDLE3 / 4: the generic set
  }
}

}  // namespace

bool BuildNintendo(Canvas& c) {
  const gk_button b = c.ctx().button;
  switch (c.ctx().family) {
    case GK_FAMILY_SWITCH: return BuildSwitch(c, b, false);
    case GK_FAMILY_JOYCON: return BuildSwitch(c, b, true);
    case GK_FAMILY_GAMECUBE: return BuildGameCube(c, b);
    default: return false;
  }
}

}  // namespace glyphkit
