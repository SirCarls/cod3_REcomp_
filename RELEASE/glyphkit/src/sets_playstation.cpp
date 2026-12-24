// glyphkit - the PlayStation sets: PS2, PS3, PS4 and PS5. [glyph-suite] 2026-12-01
//
// Our own simple geometry only: the four face shapes (a cross, a circle, a square, a triangle) stroked on round
// buttons, labeled caps (L1 R1 L2 R2), word pills (SELECT / START, SHARE / OPTIONS, CREATE / OPTIONS), the PS
// button as a round button with a ring and "PS" in our own font (no maker's logo), the touch pad as a wide rounded
// rectangle. PS2: domed buttons, bold strokes; PS3: domed, medium; PS4: flat, medium; PS5: flat, thin.
// Swapping the confirm button (ps_swap) is not this set's job.

#include <algorithm>
#include <cmath>
#include <vector>

#include "canvas.h"

namespace glyphkit {
namespace {

constexpr float kPi = 3.14159265358979f;
constexpr float kCx = 0.48f, kCy = 0.48f, kR = 0.46f;  // a full-size round button in a 1.0-wide glyph

enum class Gen { kPS2, kPS3, kPS4, kPS5 };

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

// L2 / R2: a cap with a rounded top. The PS5's is a little rounder.
void Trigger(Canvas& c, Gen g, const char* name) {
  const float x0 = 0.02f, y0 = 0.04f, x1 = 1.14f, y1 = 0.92f;
  const float top = g == Gen::kPS5 ? 0.40f : 0.32f;
  const float r[4] = {top, top, 0.12f, 0.12f};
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

// L3 / R3: a stick top with its name and a ring around the top for the press.
void StickClick(Canvas& c, const char* name) {
  c.width = 1.0f;
  parts::Stick(c, kCx, kCy, kR, "", name);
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

// A face button with its shape stroked in ink.
void Face(Canvas& c, Gen g, gk_button b) {
  c.width = 1.0f;
  if (g == Gen::kPS2 || g == Gen::kPS3) {
    parts::DomedButton(c, kCx, kCy, kR);
  } else {
    parts::RoundButton(c, kCx, kCy, kR);
  }
  float units = 0.09f;
  switch (g) {
    case Gen::kPS2: units = 0.12f; break;
    case Gen::kPS3: units = 0.105f; break;
    case Gen::kPS4: units = 0.09f; break;
    case Gen::kPS5: units = 0.075f; break;
  }
  const float t = c.Stroke(units, 1.2f), r = kR, x = kCx, y = kCy;
  switch (b) {
    case GK_BTN_SOUTH: {  // cross
      const float d = r * 0.40f;
      c.Line(x - d, y - d, x + d, y + d, t, Paint::kInk);
      c.Line(x - d, y + d, x + d, y - d, t, Paint::kInk);
      break;
    }
    case GK_BTN_EAST:  // circle
      c.Ring(x, y, r * 0.42f, t, Paint::kInk);
      break;
    case GK_BTN_WEST: {  // square
      const float d = r * 0.37f;
      c.PolygonRing({x - d, y - d, x + d, y - d, x + d, y + d, x - d, y + d}, t, Paint::kInk);
      break;
    }
    default: {  // triangle, its weight a little below the middle
      const float top = y - r * 0.47f, base = y + r * 0.35f, half = r * 0.48f;
      c.PolygonRing({x, top, x + half, base, x - half, base}, t, Paint::kInk);
      break;
    }
  }
}

// The PS button: a round button with an ink ring and "PS" in our own font.
void PsButton(Canvas& c) {
  c.width = 1.0f;
  parts::RoundButton(c, kCx, kCy, kR);
  c.Ring(kCx, kCy, 0.33f, c.Stroke(0.045f, 1.0f), Paint::kInk);
  c.Text(kCx, kCy, 0.26f, "PS", c.Stroke(0.06f, 1.0f), Paint::kInk, 0.48f);
}

// The touch pad: a wide rounded rectangle.
void TouchPad(Canvas& c) {
  c.width = 1.7f;
  parts::Cap(c, 0.02f, 0.18f, 1.62f, 0.82f, 0.14f);
}

}  // namespace

bool BuildPlayStation(Canvas& c) {
  Gen g = Gen::kPS4;
  switch (c.ctx().family) {
    case GK_FAMILY_PS2: g = Gen::kPS2; break;
    case GK_FAMILY_PS3: g = Gen::kPS3; break;
    case GK_FAMILY_PS4: g = Gen::kPS4; break;
    case GK_FAMILY_PS5: g = Gen::kPS5; break;
    default: return false;
  }
  const gk_button b = c.ctx().button;
  if (DPadOrStick(c, b)) return true;
  const bool old = g == Gen::kPS2 || g == Gen::kPS3;
  switch (b) {
    case GK_BTN_SOUTH:
    case GK_BTN_EAST:
    case GK_BTN_WEST:
    case GK_BTN_NORTH:
      Face(c, g, b);
      return true;
    case GK_BTN_LB: Bumper(c, "L1"); return true;
    case GK_BTN_RB: Bumper(c, "R1"); return true;
    case GK_BTN_LT: Trigger(c, g, "L2"); return true;
    case GK_BTN_RT: Trigger(c, g, "R2"); return true;
    case GK_BTN_L3: StickClick(c, "L3"); return true;
    case GK_BTN_R3: StickClick(c, "R3"); return true;
    case GK_BTN_START: WordPill(c, old ? "START" : "OPTIONS"); return true;
    case GK_BTN_BACK:
      WordPill(c, old ? "SELECT" : (g == Gen::kPS4 ? "SHARE" : "CREATE"));
      return true;
    case GK_BTN_GUIDE:
      if (g == Gen::kPS2) return false;  // the DualShock 2 has no PS button
      PsButton(c);
      return true;
    case GK_BTN_TOUCHPAD:
      if (old) return false;
      TouchPad(c);
      return true;
    default: return false;  // capture, BLACK / WHITE, paddles: the generic set
  }
}

}  // namespace glyphkit
