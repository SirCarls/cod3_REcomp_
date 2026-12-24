// glyphkit - our own single-stroke (monoline) font: Canvas::Text and Canvas::TextWidth. [glyph-suite] 2026-12-01
//
// Every character is a few strokes on a grid 20 units tall (the cap height; y runs down, 0 at the top) and as wide as
// its own advance. A character's strokes are written as a short string, strokes separated by '|':
//   l x0 y0 x1 y1 ...   a polyline through the points (round ends and joints)
//   a cx cy r a0 a1     a circular arc, angles in degrees (0 = right, 90 = down), drawn from a0 up to a1 (a1 > a0)
//   d x y               a dot
// The grid is scaled to the cap height the caller asks for. The letters are simple geometric shapes of our own:
// round letters are built from half circles and straight sides, S from two stacked circles, A M V W straight.
// When a string is squeezed to fit, arcs are drawn as short straight pieces so they squeeze with the rest.

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>

#include "canvas.h"

namespace glyphkit {
namespace {

constexpr float kGrid = 20.0f;  // grid units in one cap height
constexpr float kGap = 0.15f;   // the space between letters in cap heights (the stroke width is added to it)
constexpr float kPi = 3.14159265358979f;

struct CharDef {
  char ch;
  float adv;            // the character's width in grid units
  const char* strokes;  // see the top of the file
};

// The characters. Widths: 12 for most letters, 6 for I and 1, 15 / 16 for M and W.
const CharDef kChars[] = {
    {' ', 7, ""},
    {'A', 12, "l 0 20 6 0 12 20|l 2.1 13 9.9 13"},
    {'B', 12, "l 7 20 0 20 0 0 6 0|a 6 5 5 270 450|l 0 10 7 10|a 7 15 5 270 450"},
    {'C', 12, "a 6 6 6 180 320|l 0 6 0 14|a 6 14 6 40 180"},
    {'D', 12, "l 6 0 0 0 0 20 6 20|a 6 6 6 270 360|l 12 6 12 14|a 6 14 6 0 90"},
    {'E', 11, "l 11 0 0 0 0 20 11 20|l 0 10 9 10"},
    {'F', 11, "l 11 0 0 0 0 20|l 0 10 9 10"},
    {'G', 12, "a 6 6 6 180 320|l 0 6 0 14|a 6 14 6 0 180|l 12 14 12 11 7 11"},
    {'H', 12, "l 0 0 0 20|l 12 0 12 20|l 0 10 12 10"},
    {'I', 6, "l 3 0 3 20|l 0 0 6 0|l 0 20 6 20"},
    {'J', 11, "l 11 0 11 14.5|a 5.5 14.5 5.5 0 160"},
    {'K', 12, "l 0 0 0 20|l 12 0 0 13|l 4.2 8.5 12 20"},
    {'L', 10, "l 0 0 0 20 10 20"},
    {'M', 15, "l 0 20 0 0 7.5 12 15 0 15 20"},
    {'N', 12, "l 0 20 0 0 12 20 12 0"},
    {'O', 12, "a 6 6 6 180 360|l 12 6 12 14|a 6 14 6 0 180|l 0 14 0 6"},
    {'P', 12, "l 0 20 0 0 6.5 0|a 6.5 5.5 5.5 270 450|l 6.5 11 0 11"},
    {'Q', 12, "a 6 6 6 180 360|l 12 6 12 14|a 6 14 6 0 180|l 0 14 0 6|l 7.5 14.5 12.5 20.5"},
    {'R', 12, "l 0 20 0 0 6.5 0|a 6.5 5.5 5.5 270 450|l 6.5 11 0 11|l 6 11 12 20"},
    {'S', 10, "a 5 5 5 90 330|a 5 15 5 270 510"},
    {'T', 12, "l 0 0 12 0|l 6 0 6 20"},
    {'U', 12, "l 0 0 0 14|a 6 14 6 0 180|l 12 14 12 0"},
    {'V', 12, "l 0 0 6 20 12 0"},
    {'W', 16, "l 0 0 4 20 8 6 12 20 16 0"},
    {'X', 12, "l 0 0 12 20|l 12 0 0 20"},
    {'Y', 12, "l 0 0 6 10 12 0|l 6 10 6 20"},
    {'Z', 12, "l 0 0 12 0 0 20 12 20"},
    {'0', 10, "a 5 5 5 180 360|l 10 5 10 15|a 5 15 5 0 180|l 0 15 0 5"},
    {'1', 6, "l 0 4 4 0 4 20"},
    {'2', 12, "a 6 6 6 180 385|l 11.44 8.54 0 20 12 20"},
    {'3', 12, "a 6 5 5 200 450|a 6 15 5 270 520"},
    {'4', 12, "l 9 20 9 0 0 14 12 14"},
    {'5', 12, "l 11 0 1.8 0 1.8 9.8|a 6 14 6 225 510"},
    {'6', 12, "a 6 14 6 0 360|a 13 14 13 180 240"},
    {'7', 12, "l 0 0 12 0 4 20"},
    {'8', 12, "a 6 4.5 4.5 0 360|a 6 14.5 5.5 0 360"},
    {'9', 12, "a 6 6 6 0 360|a -1 6 13 0 60"},
    {'+', 10, "l 5 5 5 15|l 0 10 10 10"},
    {'-', 8, "l 0 10 8 10"},
    {'.', 2, "d 1 20"},
    {'/', 10, "l 0 20 10 0"},
    {'^', 12, "l 0 10 6 0 12 10"},
    {'<', 10, "l 10 2 0 10 10 18"},
    {'>', 10, "l 0 2 10 10 0 18"},
    {'[', 6, "l 6 0 0 0 0 20 6 20"},
    {']', 6, "l 0 0 6 0 6 20 0 20"},
    {'(', 5, "a 13 10 13 130 230"},
    {')', 5, "a -8 10 13 310 410"},
    {'?', 10, "a 5 5 5 180 450|l 5 10 5 13.5|d 5 20"},
    {'!', 2, "l 1 0 1 13.5|d 1 20"},
    // A few more for key names (beyond the brief's list): , ; : = ' ` \ * _
    {',', 3, "l 2.5 17.5 1 22"},
    {';', 3, "d 2.5 8|l 2.5 17.5 1 22"},
    {':', 2, "d 1 8|d 1 20"},
    {'=', 10, "l 0 7 10 7|l 0 13 10 13"},
    {'\'', 2, "l 1 0 1 6"},
    {'`', 4, "l 0 0 4 4"},
    {'\\', 10, "l 0 0 10 20"},
    {'*', 10, "l 5 3 5 15|l 0.2 6 9.8 12|l 0.2 12 9.8 6"},
    {'_', 12, "l 0 20 12 20"},
};

// Any character the font doesn't have: a small box outline.
const CharDef kUnknown = {'\0', 10, "l 1 6 9 6 9 20 1 20 1 6"};

const CharDef& Find(char ch) {
  const char up = char(std::toupper(static_cast<unsigned char>(ch)));
  for (const CharDef& d : kChars) {
    if (d.ch == up) return d;
  }
  return kUnknown;
}

// Reads the next number of a stroke string at s[i] (spaces skipped). Returns false at a '|', a letter or the end,
// leaving i there; a stray character is stepped over (also returning false) so the reader always moves on.
bool NextNumber(const char* s, size_t& i, float& out) {
  while (s[i] == ' ') ++i;
  const char ch = s[i];
  if (ch == '\0' || ch == '|' || std::isalpha(static_cast<unsigned char>(ch))) return false;
  float sign = 1.0f;
  if (s[i] == '-') {
    sign = -1.0f;
    ++i;
  }
  bool any = false;
  float v = 0.0f;
  while (s[i] >= '0' && s[i] <= '9') {
    v = v * 10.0f + float(s[i] - '0');
    ++i;
    any = true;
  }
  if (s[i] == '.') {
    ++i;
    float f = 0.1f;
    while (s[i] >= '0' && s[i] <= '9') {
      v += f * float(s[i] - '0');
      f *= 0.1f;
      ++i;
      any = true;
    }
  }
  if (!any) {
    if (s[i] != '\0') ++i;
    return false;
  }
  out = sign * v;
  return true;
}

// An arc in design units (radians, a1 > a0). Unsqueezed it is one or two Canvas arcs with angles kept inside
// 0 .. 2 pi (a full turn is a ring); squeezed (sx < 1) it is a run of short lines, so it squeezes like the rest.
void ArcStroke(Canvas& c, float cx, float cy, float r, float a0, float a1, float sx, float thick, Paint p) {
  const float two_pi = 2.0f * kPi;
  if (a1 <= a0) return;
  if (sx < 0.999f) {
    const int n = std::max(3, int(std::ceil((a1 - a0) / (kPi / 12.0f))));
    float px = cx + std::cos(a0) * r * sx, py = cy + std::sin(a0) * r;
    for (int k = 1; k <= n; ++k) {
      const float t = a0 + (a1 - a0) * float(k) / float(n);
      const float qx = cx + std::cos(t) * r * sx, qy = cy + std::sin(t) * r;
      c.Line(px, py, qx, qy, thick, p);
      px = qx;
      py = qy;
    }
    return;
  }
  if (a1 - a0 >= two_pi - 0.001f) {
    c.Ring(cx, cy, r, thick, p);
    return;
  }
  while (a0 >= two_pi) {
    a0 -= two_pi;
    a1 -= two_pi;
  }
  while (a0 < 0.0f) {
    a0 += two_pi;
    a1 += two_pi;
  }
  if (a1 <= two_pi) {
    c.Arc(cx, cy, r, a0, a1, thick, p);
  } else {
    c.Arc(cx, cy, r, a0, two_pi, thick, p);
    c.Arc(cx, cy, r, 0.0f, a1 - two_pi, thick, p);
  }
}

// Draws one character with its grid's top left at (x, y): s design units per grid unit, x squeezed by sx.
void DrawChar(Canvas& c, const CharDef& d, float x, float y, float s, float sx, float thick, Paint p) {
  const char* str = d.strokes;
  size_t i = 0;
  while (str[i] != '\0') {
    const char op = str[i];
    if (op == ' ' || op == '|') {
      ++i;
      continue;
    }
    ++i;
    float v[32];
    int n = 0;
    float num = 0.0f;
    while (n < 32 && NextNumber(str, i, num)) v[n++] = num;
    if (op == 'l') {
      for (int k = 0; k + 3 < n; k += 2) {
        c.Line(x + v[k] * s * sx, y + v[k + 1] * s, x + v[k + 2] * s * sx, y + v[k + 3] * s, thick, p);
      }
    } else if (op == 'a' && n >= 5) {
      ArcStroke(c, x + v[0] * s * sx, y + v[1] * s, v[2] * s, v[3] * kPi / 180.0f, v[4] * kPi / 180.0f, sx, thick,
                p);
    } else if (op == 'd' && n >= 2) {
      c.Circle(x + v[0] * s * sx, y + v[1] * s, thick * 0.62f, p);
    }
  }
}

}  // namespace

float Canvas::TextWidth(float h, const std::string& text, float thick) {
  if (text.empty() || h <= 0.0f) return 0.0f;
  float w = 0.0f;
  for (char ch : text) w += Find(ch).adv * h / kGrid;
  w += float(text.size() - 1) * (kGap * h + thick);
  return w + thick;  // half a stroke beyond the first and the last centerline
}

void Canvas::Text(float cx, float cy, float h, const std::string& text, float thick, Paint p, float max_w) {
  if (text.empty() || h <= 0.0f) return;
  const float full = TextWidth(h, text, thick);
  const float span = full - thick;  // from the first stroke's centerline to the last's
  float sx = 1.0f;
  if (max_w > 0.0f && full > max_w && span > 0.0f) {
    const float room = max_w - thick;
    sx = room > 0.0f ? room / span : 0.05f;
    sx = std::max(sx, 0.05f);
  }
  const float s = h / kGrid;
  const float gap = kGap * h + thick;
  float x = cx - span * sx * 0.5f;
  const float y = cy - h * 0.5f;
  for (char ch : text) {
    const CharDef& d = Find(ch);
    DrawChar(*this, d, x, y, s, sx, thick, p);
    x += (d.adv * s + gap) * sx;
  }
}

}  // namespace glyphkit
