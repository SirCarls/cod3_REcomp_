// glyphkit - the shared pieces every glyph set draws with (parts:: in canvas.h): round and domed buttons, caps,
// the D-pad, a stick top and arrow heads. [glyph-suite] 2026-12-01
//
// All of it is plain geometry of our own in design units (the glyph is 1.0 tall, y down). Each piece draws its
// shadow first (its silhouette moved by Canvas::ShadowOffset), then the body, then the rim, then what sits on it, so
// every set shares one look: the same shadow, the same rim weight.

#include <algorithm>
#include <cstring>
#include <vector>

#include "canvas.h"

namespace glyphkit {
namespace parts {
namespace {

constexpr float kPi = 3.14159265358979f;

// The rim of every button: 5 % of the glyph's height, at least a pixel.
float Rim(const Canvas& c) { return c.Stroke(0.05f, 1.0f); }

bool Has(const char* s, char ch) { return s != nullptr && ch != '\0' && std::strchr(s, ch) != nullptr; }

}  // namespace

void RoundButton(Canvas& c, float cx, float cy, float r) {
  const float d = c.ShadowOffset(), rim = Rim(c);
  c.Circle(cx + d, cy + d, r, Paint::kShadow);
  c.Circle(cx, cy, r, Paint::kBody);
  c.Ring(cx, cy, r - rim * 0.5f, rim, Paint::kRim);  // the ring sits inside the body's edge
}

void DomedButton(Canvas& c, float cx, float cy, float r) {
  RoundButton(c, cx, cy, r);
  // A soft glint at the top left, as on a domed button.
  const float glint = std::max(c.Px(1.0f), r * 0.12f);
  c.Arc(cx, cy, r * 0.70f, kPi * 1.05f, kPi * 1.55f, glint, Paint::kHighlight);
}

void Cap(Canvas& c, float x0, float y0, float x1, float y1, float round) {
  const float d = c.ShadowOffset(), rim = Rim(c);
  c.Box(x0 + d, y0 + d, x1 + d, y1 + d, round, Paint::kShadow);
  c.Box(x0, y0, x1, y1, round, Paint::kBody);
  c.BoxRing(x0, y0, x1, y1, round, rim, Paint::kRim);
}

void DPad(Canvas& c, float cx, float cy, float s, const char* lit) {
  const float d = c.ShadowOffset(), rim = Rim(c);
  const float h = s * 0.5f, w = s * 0.17f;  // half the plus's length, half an arm's width
  const float round = rim * 0.5f;           // matches the rim's rounded outer corners
  c.Box(cx - w + d, cy - h + d, cx + w + d, cy + h + d, round, Paint::kShadow);
  c.Box(cx - h + d, cy - w + d, cx + h + d, cy + w + d, round, Paint::kShadow);
  c.Box(cx - w, cy - h, cx + w, cy + h, round, Paint::kBody);
  c.Box(cx - h, cy - w, cx + h, cy + w, round, Paint::kBody);
  // The pressed arms, lit inside the outline.
  const float in = rim + w * 0.15f, lr = w * 0.25f;
  if (Has(lit, '^')) c.Box(cx - w + in, cy - h + in, cx + w - in, cy - w, lr, Paint::kDetail);
  if (Has(lit, 'v')) c.Box(cx - w + in, cy + w, cx + w - in, cy + h - in, lr, Paint::kDetail);
  if (Has(lit, '<')) c.Box(cx - h + in, cy - w + in, cx - w, cy + w - in, lr, Paint::kDetail);
  if (Has(lit, '>')) c.Box(cx + w, cy - w + in, cx + h - in, cy + w - in, lr, Paint::kDetail);
  // The outline of the plus, its stroke centered half a rim inside the body's edge.
  const float H = h - rim * 0.5f, W = w - rim * 0.5f;
  const std::vector<float> plus = {cx - W, cy - H, cx + W, cy - H, cx + W, cy - W, cx + H, cy - W,
                                   cx + H, cy + W, cx + W, cy + W, cx + W, cy + H, cx - W, cy + H,
                                   cx - W, cy + W, cx - H, cy + W, cx - H, cy - W, cx - W, cy - W};
  c.PolygonRing(plus, rim, Paint::kRim);
}

void Stick(Canvas& c, float cx, float cy, float r, const char* arrows, const char* letter) {
  const float d = c.ShadowOffset(), rim = Rim(c);
  const float top = r * 0.58f;  // the stick's top; the ring between it and the well's edge holds the arrows
  // The well.
  c.Circle(cx + d, cy + d, r, Paint::kShadow);
  c.Circle(cx, cy, r, Paint::kBase);
  c.Ring(cx, cy, r - rim * 0.5f, rim, Paint::kRim);
  // The top, with a small shadow of its own on the well.
  c.Circle(cx + d * 0.6f, cy + d * 0.6f, top, Paint::kShadow);
  c.Circle(cx, cy, top, Paint::kBody);
  c.Ring(cx, cy, top - rim * 0.5f, rim, Paint::kRim);
  if (letter != nullptr && letter[0] != '\0') {
    const bool one = letter[1] == '\0';
    const float h = top * (one ? 0.95f : 0.78f);
    c.Text(cx, cy, h, letter, c.Stroke(r * 0.16f, 1.0f), Paint::kInk, (top - rim) * 1.8f);
  }
  // The arrows, in the middle of the well's ring.
  const float room = r - rim - top;
  const float mid = top + room * 0.5f, size = room * 1.05f;
  if (Has(arrows, '^')) Arrow(c, cx, cy - mid, size, '^', Paint::kDetail);
  if (Has(arrows, 'v')) Arrow(c, cx, cy + mid, size, 'v', Paint::kDetail);
  if (Has(arrows, '<')) Arrow(c, cx - mid, cy, size, '<', Paint::kDetail);
  if (Has(arrows, '>')) Arrow(c, cx + mid, cy, size, '>', Paint::kDetail);
}

void Arrow(Canvas& c, float cx, float cy, float size, char dir, Paint p) {
  const float l = size * 0.375f, w = size * 0.5f;  // half the length along the arrow, half its width
  switch (dir) {
    case '^': c.Triangle(cx, cy - l, cx + w, cy + l, cx - w, cy + l, p); break;
    case 'v': c.Triangle(cx, cy + l, cx - w, cy - l, cx + w, cy - l, p); break;
    case '<': c.Triangle(cx - l, cy, cx + l, cy - w, cx + l, cy + w, p); break;
    case '>': c.Triangle(cx + l, cy, cx - l, cy + w, cx - l, cy - w, p); break;
    default: break;
  }
}

}  // namespace parts
}  // namespace glyphkit
