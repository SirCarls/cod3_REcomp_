// glyphkit - the keyboard set: key caps with their names and mouse buttons. [glyph-suite] 2026-12-01
//
// A key is a cap (shadow, body, rim, a thin highlight along the inside of its top edge) with its name in our own
// font; it grows with the name (max(1.0, text width + 0.5), at most 4.0, longer names squeezed). Common names are
// shortened first (ESCAPE -> ESC, LCTRL -> CTRL, KP_5 -> NUM 5 ...) and the arrow keys get an arrow instead of a word.
// A mouse button is a square cap with a small mouse in ink outline (a rounded upright box, its split line and the
// wheel), the pressed part filled: the left or right half of the top, the wheel, a side button; the wheel's turns
// get an arrow beside the wheel, and moving the mouse four arrows around it. This extends CoD3's prompt_glyph::Mouse
// look, redrawn in design units.

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>
#include <vector>

#include "canvas.h"

namespace glyphkit {
namespace {

constexpr float kPi = 3.14159265358979f;
constexpr float kTop = 0.02f, kBottom = 0.94f, kMid = 0.48f;  // a key cap's top, bottom and middle
constexpr float kRound = 0.14f;                               // a key cap's corners

float Rim(const Canvas& c) { return c.Stroke(0.05f, 1.0f); }

// A rounded box as a polygon with its own radius at each corner (top left, top right, bottom right, bottom left).
std::vector<float> RoundRectPoly(float x0, float y0, float x1, float y1, const float r[4]) {
  const float px[4] = {x0, x1, x1, x0}, py[4] = {y0, y0, y1, y1};
  const float sx[4] = {1.0f, -1.0f, -1.0f, 1.0f}, sy[4] = {1.0f, 1.0f, -1.0f, -1.0f};  // from a corner inward
  const float start[4] = {kPi, kPi * 1.5f, 0.0f, kPi * 0.5f};
  std::vector<float> pts;
  for (int k = 0; k < 4; ++k) {
    const float rr = std::max(0.0f, r[k]);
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

// A key cap from x0 to x1: shadow, body, rim, and the highlight line inside its top edge.
void KeyCap(Canvas& c, float x0, float x1) {
  parts::Cap(c, x0, kTop, x1, kBottom, kRound);
  const float hl = c.Stroke(0.03f, 1.0f), y = kTop + Rim(c) + hl * 0.5f + c.Px(0.5f);
  c.Line(x0 + kRound, y, x1 - kRound, y, hl, Paint::kHighlight);
}

// What a key shows: a (shortened) name, or an arrow ('^' 'v' '<' '>') for the arrow keys.
struct KeyFace {
  std::string text;
  char arrow = '\0';
};

KeyFace MapKey(const std::string& label) {
  std::string k;
  for (char ch : label) k += char(std::toupper(static_cast<unsigned char>(ch)));
  // Trim spaces at both ends.
  const size_t first = k.find_first_not_of(' ');
  if (first == std::string::npos) return KeyFace{};
  k = k.substr(first, k.find_last_not_of(' ') - first + 1);

  struct ArrowKey {
    const char* name;
    char dir;
  };
  static const ArrowKey kArrows[] = {
      {"UP", '^'},      {"UPARROW", '^'},   {"ARROWUP", '^'},   {"DOWN", 'v'},    {"DOWNARROW", 'v'},
      {"ARROWDOWN", 'v'}, {"LEFT", '<'},    {"LEFTARROW", '<'}, {"ARROWLEFT", '<'}, {"RIGHT", '>'},
      {"RIGHTARROW", '>'}, {"ARROWRIGHT", '>'},
  };
  for (const ArrowKey& a : kArrows) {
    if (k == a.name) {
      KeyFace f;
      f.arrow = a.dir;
      return f;
    }
  }

  struct Alias {
    const char* from;
    const char* to;
  };
  static const Alias kAliases[] = {
      {"ESCAPE", "ESC"},      {"CONTROL", "CTRL"},   {"LCTRL", "CTRL"},     {"RCTRL", "CTRL"},
      {"LCONTROL", "CTRL"},   {"RCONTROL", "CTRL"},  {"LSHIFT", "SHIFT"},   {"RSHIFT", "SHIFT"},
      {"LALT", "ALT"},        {"RALT", "ALT"},       {"RETURN", "ENTER"},   {"CAPSLOCK", "CAPS"},
      {"PAGEUP", "PGUP"},     {"PAGEDOWN", "PGDN"},  {"INSERT", "INS"},     {"DELETE", "DEL"},
      {"SPACEBAR", "SPACE"},
  };
  for (const Alias& a : kAliases) {
    if (k == a.from) return KeyFace{a.to};
  }

  // The number pad: KP_5 -> NUM 5, KP_PLUS -> NUM + ...
  std::string pad;
  if (k.size() > 3 && k.compare(0, 3, "KP_") == 0) {
    pad = k.substr(3);
  } else if (k.size() == 3 && k[0] == 'K' && k[1] == 'P' && std::isdigit(static_cast<unsigned char>(k[2]))) {
    pad = k.substr(2);
  }
  if (!pad.empty()) {
    static const Alias kPad[] = {{"PLUS", "+"},     {"ADD", "+"},     {"MINUS", "-"},  {"SUBTRACT", "-"},
                                 {"MULTIPLY", "*"}, {"STAR", "*"},    {"DIVIDE", "/"}, {"SLASH", "/"},
                                 {"PERIOD", "."},   {"DECIMAL", "."}, {"RETURN", "ENTER"}};
    for (const Alias& a : kPad) {
      if (pad == a.from) {
        pad = a.to;
        break;
      }
    }
    return KeyFace{"NUM " + pad};
  }
  return KeyFace{k};
}

// A key with its name (or arrow), as wide as the name needs.
void Key(Canvas& c) {
  const KeyFace f = MapKey(c.ctx().label);
  const float h = 0.44f, t = c.Stroke(0.075f, 1.0f);
  if (f.arrow != '\0') {
    c.width = 1.0f;
    KeyCap(c, 0.02f, 0.94f);
    float ux = 0.0f, uy = 0.0f;  // the arrow's direction
    switch (f.arrow) {
      case '^': uy = -1.0f; break;
      case 'v': uy = 1.0f; break;
      case '<': ux = -1.0f; break;
      default: ux = 1.0f; break;
    }
    const float x = 0.48f, y = kMid;
    c.Line(x - ux * 0.2f, y - uy * 0.2f, x + ux * 0.02f, y + uy * 0.02f, t, Paint::kInk);  // the shaft
    parts::Arrow(c, x + ux * 0.1f, y + uy * 0.1f, 0.32f, f.arrow, Paint::kInk);
    return;
  }
  const float tw = Canvas::TextWidth(h, f.text, t);
  const float w = std::min(std::max(1.0f, tw + 0.5f), 4.0f);
  const float x0 = 0.02f, x1 = w - 0.06f;
  c.width = w;
  KeyCap(c, x0, x1);
  c.Text((x0 + x1) * 0.5f, kMid, h, f.text, t, Paint::kInk, (x1 - x0) - 0.3f);
}

// A small mouse (a rounded upright box bw x bh centered on cx, cy, its split line and wheel) in ink outline; the
// pressed part filled: 'L' / 'R' the top's left / right half, 'W' the wheel, '4' / '5' a side button (4 back, the
// lower; 5 forward, the upper), 0 nothing. Returns the wheel's middle height in *wheel_y.
void Mouse(Canvas& c, float cx, float cy, float bw, float bh, char pressed, float* wheel_y) {
  const float x0 = cx - bw * 0.5f, y0 = cy - bh * 0.5f, x1 = cx + bw * 0.5f, y1 = cy + bh * 0.5f;
  const float round = bw * 0.48f;
  const float t = c.Stroke(0.04f, 1.0f), thin = c.Stroke(0.03f, 1.0f);
  const float split = y0 + bh * 0.42f;  // the buttons' lower edge
  const float ww = bw * 0.24f, wy0 = y0 + bh * 0.11f, wy1 = wy0 + bh * 0.22f;
  const float sx0 = x0 - bw * 0.28f, sx1 = x0 - bw * 0.04f, sh = bh * 0.14f;  // the side buttons
  const float s5 = y0 + bh * 0.50f, s4 = y0 + bh * 0.70f;
  *wheel_y = (wy0 + wy1) * 0.5f;
  // The pressed part.
  if (pressed == 'L') {
    const float r[4] = {round, 0.0f, 0.0f, 0.0f};
    c.Polygon(RoundRectPoly(x0, y0, cx, split, r), Paint::kDetail);
  } else if (pressed == 'R') {
    const float r[4] = {0.0f, round, 0.0f, 0.0f};
    c.Polygon(RoundRectPoly(cx, y0, x1, split, r), Paint::kDetail);
  } else if (pressed == 'W') {
    c.Box(cx - ww * 0.5f, wy0, cx + ww * 0.5f, wy1, ww * 0.5f, Paint::kDetail);
  } else if (pressed == '5') {
    c.Box(sx0, s5, sx1, s5 + sh, sh * 0.25f, Paint::kDetail);
  } else if (pressed == '4') {
    c.Box(sx0, s4, sx1, s4 + sh, sh * 0.25f, Paint::kDetail);
  }
  // The outline.
  c.BoxRing(x0, y0, x1, y1, round, t, Paint::kInk);
  c.Line(x0 + t * 0.5f, split, x1 - t * 0.5f, split, t, Paint::kInk);
  c.Line(cx, y0 + t * 0.5f, cx, wy0, t, Paint::kInk);
  c.Line(cx, wy1, cx, split, t, Paint::kInk);
  c.BoxRing(cx - ww * 0.5f, wy0, cx + ww * 0.5f, wy1, ww * 0.5f, thin, Paint::kInk);
  if (pressed == '4' || pressed == '5') {
    c.BoxRing(sx0, s5, sx1, s5 + sh, sh * 0.25f, thin, Paint::kInk);
    c.BoxRing(sx0, s4, sx1, s4 + sh, sh * 0.25f, thin, Paint::kInk);
  }
}

// A mouse button on a square key cap.
void MouseButton(Canvas& c, gk_button b) {
  const float x0 = 0.02f, x1 = 0.94f, side = x1 - x0, cx = (x0 + x1) * 0.5f;
  c.width = 1.0f;
  KeyCap(c, x0, x1);
  float wheel_y = kMid;
  if (b == GK_BTN_MOUSE_MOVE) {  // a smaller mouse with four small arrows around it
    Mouse(c, cx, kMid, side * 0.28f, side * 0.46f, '\0', &wheel_y);
    const float a = 0.13f, dy = 0.32f, dx = 0.30f;
    parts::Arrow(c, cx, kMid - dy, a, '^', Paint::kInk);
    parts::Arrow(c, cx, kMid + dy, a, 'v', Paint::kInk);
    parts::Arrow(c, cx - dx, kMid, a, '<', Paint::kInk);
    parts::Arrow(c, cx + dx, kMid, a, '>', Paint::kInk);
    return;
  }
  char pressed = '\0';
  switch (b) {
    case GK_BTN_MOUSE_LEFT: pressed = 'L'; break;
    case GK_BTN_MOUSE_RIGHT: pressed = 'R'; break;
    case GK_BTN_MOUSE_4: pressed = '4'; break;
    case GK_BTN_MOUSE_5: pressed = '5'; break;
    default: pressed = 'W'; break;  // the middle button and the wheel's turns
  }
  const float bw = side * 0.42f, bh = side * 0.70f;
  Mouse(c, cx, kMid, bw, bh, pressed, &wheel_y);
  if (b == GK_BTN_WHEEL_UP || b == GK_BTN_WHEEL_DOWN) {  // an arrow beside the wheel
    const float inner = x1 - Rim(c), mx = cx + bw * 0.5f;
    parts::Arrow(c, mx + (inner - mx) * 0.5f, wheel_y, 0.18f, b == GK_BTN_WHEEL_UP ? '^' : 'v', Paint::kInk);
  }
}

}  // namespace

bool BuildKeyboard(Canvas& c) {
  const gk_button b = c.ctx().button;
  switch (b) {
    case GK_BTN_KEY: Key(c); return true;
    case GK_BTN_MOUSE_LEFT:
    case GK_BTN_MOUSE_RIGHT:
    case GK_BTN_MOUSE_MIDDLE:
    case GK_BTN_MOUSE_4:
    case GK_BTN_MOUSE_5:
    case GK_BTN_WHEEL_UP:
    case GK_BTN_WHEEL_DOWN:
    case GK_BTN_MOUSE_MOVE:
      MouseButton(c, b);
      return true;
    default: return false;  // controller buttons: the controller sets
  }
}

}  // namespace glyphkit
