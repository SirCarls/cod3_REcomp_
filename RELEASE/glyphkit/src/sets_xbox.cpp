// glyphkit - the Xbox sets: the original pad, the 360, the One and the Series. [glyph-suite] 2026-12-01
//
// Our own simple geometry only: round lettered face buttons, labeled caps, a ring with a dot for the guide button
// (no maker's logo or exact outline), plain marks for VIEW (two rectangles), MENU (three lines) and SHARE (an arrow
// out of a tray). The original pad: domed face buttons, BLACK / WHITE, BACK / START words, L / R triggers, no
// bumpers. The 360: tall round triggers, arrow BACK / START. One / Series: flatter triggers with one round corner,
// slightly thinner letters, VIEW / MENU; Series adds SHARE. One / Series draw the Elite pads' paddles P1..P4.

#include <algorithm>
#include <cmath>
#include <vector>

#include "canvas.h"

namespace glyphkit {
namespace {

constexpr float kPi = 3.14159265358979f;
constexpr float kCx = 0.48f, kCy = 0.48f, kR = 0.46f;  // a full-size round button in a 1.0-wide glyph
constexpr float kSmallCx = 0.38f, kSmallR = 0.34f;     // a small round button in a 0.8-wide glyph

enum class Gen { kOriginal, k360, kOne, kSeries };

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

// A shoulder bumper: a wide flat cap with its name.
void Bumper(Canvas& c, const char* name) {
  const float x0 = 0.02f, y0 = 0.18f, x1 = 1.44f, y1 = 0.80f;
  c.width = 1.5f;
  parts::Cap(c, x0, y0, x1, y1, 0.16f);
  CapText(c, x0, y0, x1, y1, name, 0.34f);
}

// A trigger. Original / 360: tall with a round top. One / Series: flatter, one round outer corner.
void Trigger(Canvas& c, Gen g, bool right, const char* name) {
  if (g == Gen::kOriginal || g == Gen::k360) {
    const float x0 = 0.02f, y0 = 0.02f, x1 = 1.04f, y1 = 0.94f;
    const float r[4] = {0.40f, 0.40f, 0.14f, 0.14f};
    c.width = 1.1f;
    ShapedCap(c, x0, y0, x1, y1, r);
    CapText(c, x0, y0 + 0.08f, x1, y1, name, 0.38f);
    return;
  }
  const float x0 = 0.02f, y0 = 0.14f, x1 = 1.24f, y1 = 0.84f;
  const float big = 0.32f, small = 0.08f;
  const float r[4] = {right ? small : big, right ? big : small, small, small};
  c.width = 1.3f;
  ShapedCap(c, x0, y0, x1, y1, r);
  CapText(c, x0, y0, x1, y1, name, 0.34f);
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

// A small cap with a short name (the Elite paddles).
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

// A face button with its letter: domed on the original pad, thinner letters on One / Series.
void Face(Canvas& c, Gen g, const char* letter) {
  c.width = 1.0f;
  if (g == Gen::kOriginal) {
    parts::DomedButton(c, kCx, kCy, kR);
  } else {
    parts::RoundButton(c, kCx, kCy, kR);
  }
  const float units = (g == Gen::kOriginal || g == Gen::k360) ? 0.10f : 0.08f;
  c.Text(kCx, kCy, 0.5f, letter, c.Stroke(units, 1.2f), Paint::kInk);
}

void SmallButton(Canvas& c) {
  c.width = 0.8f;
  parts::RoundButton(c, kSmallCx, kCy, kSmallR);
}

// 360 BACK / START: a small round button with an arrow head left or right.
void ArrowButton(Canvas& c, char dir) {
  SmallButton(c);
  parts::Arrow(c, kSmallCx, kCy, 0.30f, dir, Paint::kInk);
}

// VIEW: two overlapping small rounded rectangles, outlined.
void ViewButton(Canvas& c) {
  SmallButton(c);
  const float t = c.Stroke(0.045f, 1.0f), x = kSmallCx, y = kCy;
  c.BoxRing(x - 0.15f, y - 0.13f, x + 0.05f, y + 0.03f, 0.03f, t, Paint::kInk);
  c.BoxRing(x - 0.05f, y - 0.03f, x + 0.15f, y + 0.13f, 0.03f, t, Paint::kInk);
}

// MENU: three short lines.
void MenuButton(Canvas& c) {
  SmallButton(c);
  const float t = c.Stroke(0.05f, 1.0f), x = kSmallCx, y = kCy, half = 0.13f;
  for (int i = -1; i <= 1; ++i) {
    const float ly = y + 0.09f * float(i);
    c.Line(x - half, ly, x + half, ly, t, Paint::kInk);
  }
}

// The guide button: a ring with a dot.
void GuideButton(Canvas& c) {
  c.width = 1.0f;
  parts::RoundButton(c, kCx, kCy, kR);
  c.Ring(kCx, kCy, 0.24f, c.Stroke(0.07f, 1.2f), Paint::kInk);
  c.Circle(kCx, kCy, 0.085f, Paint::kInk);
}

// Series SHARE: a pill with an arrow rising out of a tray.
void ShareButton(Canvas& c) {
  const float x0 = 0.02f, y0 = 0.2f, x1 = 0.94f, y1 = 0.76f;
  c.width = 1.0f;
  parts::Cap(c, x0, y0, x1, y1, (y1 - y0) * 0.5f);
  const float t = c.Stroke(0.055f, 1.0f), x = (x0 + x1) * 0.5f, y = (y0 + y1) * 0.5f + 0.01f;
  c.Line(x - 0.15f, y + 0.01f, x - 0.15f, y + 0.14f, t, Paint::kInk);  // the tray
  c.Line(x - 0.15f, y + 0.14f, x + 0.15f, y + 0.14f, t, Paint::kInk);
  c.Line(x + 0.15f, y + 0.14f, x + 0.15f, y + 0.01f, t, Paint::kInk);
  c.Line(x, y + 0.07f, x, y - 0.09f, t, Paint::kInk);  // the arrow
  parts::Arrow(c, x, y - 0.13f, 0.17f, '^', Paint::kInk);
}

// The original pad's BLACK (a filled dot) and WHITE (a ring) buttons.
void ColorButton(Canvas& c, bool black) {
  SmallButton(c);
  if (black) {
    c.Circle(kSmallCx, kCy, 0.13f, Paint::kInk);
  } else {
    c.Ring(kSmallCx, kCy, 0.12f, c.Stroke(0.065f, 1.0f), Paint::kInk);
  }
}

}  // namespace

bool BuildXbox(Canvas& c) {
  Gen g = Gen::k360;
  switch (c.ctx().family) {
    case GK_FAMILY_XBOX: g = Gen::kOriginal; break;
    case GK_FAMILY_XBOX360: g = Gen::k360; break;
    case GK_FAMILY_XBOXONE: g = Gen::kOne; break;
    case GK_FAMILY_XBOXSERIES: g = Gen::kSeries; break;
    default: return false;
  }
  const gk_button b = c.ctx().button;
  if (DPadOrStick(c, b)) return true;
  const bool modern = g == Gen::kOne || g == Gen::kSeries;
  switch (b) {
    case GK_BTN_SOUTH: Face(c, g, "A"); return true;
    case GK_BTN_EAST: Face(c, g, "B"); return true;
    case GK_BTN_WEST: Face(c, g, "X"); return true;
    case GK_BTN_NORTH: Face(c, g, "Y"); return true;
    case GK_BTN_LB:
    case GK_BTN_RB:
      // The original pad has no bumpers: the bumper inputs are its WHITE (left) and BLACK (right) buttons, the way
      // later pads and PC drivers map that pad. [glyph-suite] 2026-12-01
      if (g == Gen::kOriginal) {
        ColorButton(c, b == GK_BTN_RB);
        return true;
      }
      Bumper(c, b == GK_BTN_LB ? "LB" : "RB");
      return true;
    case GK_BTN_LT:
    case GK_BTN_RT: {
      const bool right = b == GK_BTN_RT;
      const char* name = g == Gen::kOriginal ? (right ? "R" : "L") : (right ? "RT" : "LT");
      Trigger(c, g, right, name);
      return true;
    }
    case GK_BTN_L3: StickClick(c, "L"); return true;
    case GK_BTN_R3: StickClick(c, "R"); return true;
    case GK_BTN_START:
      if (g == Gen::kOriginal) {
        WordPill(c, "START");
      } else if (g == Gen::k360) {
        ArrowButton(c, '>');
      } else {
        MenuButton(c);
      }
      return true;
    case GK_BTN_BACK:
      if (g == Gen::kOriginal) {
        WordPill(c, "BACK");
      } else if (g == Gen::k360) {
        ArrowButton(c, '<');
      } else {
        ViewButton(c);
      }
      return true;
    case GK_BTN_GUIDE:
      if (g == Gen::kOriginal) return false;  // no guide button on the original pad
      GuideButton(c);
      return true;
    case GK_BTN_CAPTURE:
      if (g != Gen::kSeries) return false;
      ShareButton(c);
      return true;
    case GK_BTN_BLACK:
    case GK_BTN_WHITE:
      if (g != Gen::kOriginal) return false;
      ColorButton(c, b == GK_BTN_BLACK);
      return true;
    case GK_BTN_PADDLE1: if (!modern) return false; SmallCap(c, "P1"); return true;
    case GK_BTN_PADDLE2: if (!modern) return false; SmallCap(c, "P2"); return true;
    case GK_BTN_PADDLE3: if (!modern) return false; SmallCap(c, "P3"); return true;
    case GK_BTN_PADDLE4: if (!modern) return false; SmallCap(c, "P4"); return true;
    default: return false;
  }
}

}  // namespace glyphkit
