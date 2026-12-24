// glyphkit - the drawing surface the glyph sets are written against. [glyph-suite] 2026-12-01
//
// A glyph is built as a list of shapes in design units: the glyph is 1.0 tall, x runs right, y runs DOWN, (0, 0) is
// the top left, and the builder sets the width (Canvas::width) before or while drawing. Each shape is a signed
// distance (negative inside) evaluated per output pixel, so edges are anti-aliased exactly at any size and nothing
// is ever scaled from a bitmap. Shapes are painted in the order they are added. Consecutive shapes with the same
// paint are joined first (their union), then painted once, so the parts of a letter or a D-pad don't darken where
// they overlap; call Break() to paint the next shape of the same paint on its own.
//
// Paints are roles, not colors: the palette (palette.cpp) turns them into colors for the player's color mode and
// filled/outline choice, so a builder never picks a color.

#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "glyphkit/glyphkit.h"

namespace glyphkit {

enum class Paint : uint8_t {
  kShadow,     // the drop shadow (draw the silhouette offset by Canvas::ShadowOffset first)
  kBody,       // a button's face
  kRim,        // a button's edge
  kInk,        // the writing or symbol on a button
  kHighlight,  // a soft glint on domed buttons (PS2) and the keys' top edge
  kDetail,     // secondary marks: a stick's arrows, a lit D-pad arm, the pressed part of a mouse
  kBase,       // what sits behind a button: a stick's well, the generic diamond's unlit dots
  kCount
};

enum class Op : uint8_t { kCircle, kBox, kCapsule, kPolygon, kRingCircle, kRingBox, kRingPolygon, kArc };

struct Shape {
  Op op;
  Paint paint;
  bool brk;       // painted on its own, not joined with the shape before
  float a[8];     // the op's numbers (see Canvas)
  std::vector<float> pts;  // polygon points x0 y0 x1 y1 ...
};

// Facts a builder may use.
struct Context {
  gk_family family;
  gk_button button;
  std::string label;     // GK_BTN_KEY's name, upper case as the game gave it
  float px;              // pixels per design unit (= the glyph's height in pixels)
  bool outline;          // the player's shape choice (palette handles colors; a builder may thin strokes)
};

class Canvas {
 public:
  explicit Canvas(const Context& ctx) : ctx_(ctx) {}

  const Context& ctx() const { return ctx_; }
  float width = 1.0f;  // the glyph's width in design units (its height is 1.0)

  // n output pixels in design units: for strokes and edges that must stay at least a pixel wide.
  float Px(float n) const { return n / ctx_.px; }
  // A stroke width: `units` of the glyph's height, never thinner than `min_px` pixels.
  float Stroke(float units, float min_px = 1.0f) const;
  // The drop shadow's offset (down and right): 4 % of the height, at least 1 pixel.
  float ShadowOffset() const;

  void Circle(float cx, float cy, float r, Paint p);
  void Ring(float cx, float cy, float r, float thick, Paint p);  // a circle's edge, centered on r
  void Box(float x0, float y0, float x1, float y1, float round, Paint p);          // round: corner radius
  void BoxRing(float x0, float y0, float x1, float y1, float round, float thick, Paint p);  // its edge, inside
  void Line(float ax, float ay, float bx, float by, float thick, Paint p);         // round ends
  void Polygon(const std::vector<float>& xy, Paint p);                             // any simple polygon, filled
  void PolygonRing(const std::vector<float>& xy, float thick, Paint p);            // its edge, centered
  void Arc(float cx, float cy, float r, float a0, float a1, float thick, Paint p);  // radians, 0 = right, y down
  void Triangle(float ax, float ay, float bx, float by, float cx, float cy, Paint p);
  // Text in our stroke font (font.cpp): centered on (cx, cy), cap height `h`, stroke `thick`, squeezed to fit
  // max_w when wider (0: no limit). Upper-case letters, digits and + - . / ^ < > [ ] ( ) and space.
  void Text(float cx, float cy, float h, const std::string& text, float thick, Paint p, float max_w = 0.0f);
  // The width Text would use before any squeeze.
  static float TextWidth(float h, const std::string& text, float thick);

  void Break() { break_next_ = true; }

  const std::vector<Shape>& shapes() const { return shapes_; }

 private:
  void Add(Shape s);
  const Context& ctx_;
  std::vector<Shape> shapes_;
  bool break_next_ = false;
};

// The builder for each family (sets_*.cpp): draws `ctx.button` and sets canvas.width.
// Each returns false when it has no picture of its own for that button (the generic set then draws it).
bool BuildXbox(Canvas& c);         // GK_FAMILY_XBOX, XBOX360, XBOXONE, XBOXSERIES
bool BuildPlayStation(Canvas& c);  // GK_FAMILY_PS2, PS3, PS4, PS5
bool BuildNintendo(Canvas& c);     // GK_FAMILY_SWITCH, JOYCON, GAMECUBE
bool BuildSteamDeck(Canvas& c);    // GK_FAMILY_STEAMDECK
bool BuildGeneric(Canvas& c);      // GK_FAMILY_GENERIC, and every button another set leaves out
bool BuildKeyboard(Canvas& c);     // GK_FAMILY_KEYBOARD: keys and mouse buttons

// Shared pieces every set may use (sets_common.cpp).
namespace parts {
void RoundButton(Canvas& c, float cx, float cy, float r);                  // shadow, body, rim
void DomedButton(Canvas& c, float cx, float cy, float r);                  // as RoundButton plus a highlight
void Cap(Canvas& c, float x0, float y0, float x1, float y1, float round);  // shadow, body, rim
void DPad(Canvas& c, float cx, float cy, float s, const char* lit);       // lit: "", "^", "v", "<", ">", "^v", "<>"
void Stick(Canvas& c, float cx, float cy, float r, const char* arrows, const char* letter);  // well, top, arrows
void Arrow(Canvas& c, float cx, float cy, float size, char dir, Paint p);  // a filled arrow head: ^ v < >
}  // namespace parts

}  // namespace glyphkit
