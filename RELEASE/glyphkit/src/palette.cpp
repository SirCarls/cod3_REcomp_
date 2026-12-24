// glyphkit - the colors of each paint for the player's color mode and shape. [glyph-suite] 2026-12-01
//
// Original: dark buttons with light writing, and each family's face buttons in colors close to its own, either as
// the button (Xbox, Xbox 360, GameCube: a colored button with white writing) or as the mark (Xbox One / Series and
// PlayStation: a dark button with a colored letter or shape). Keys and mouse buttons use the theme (CoD3's gold
// caps). The color values are our own picks that only hint at the controller's; CoD3's existing defaults
// (cod3_glyph_color_ps_*, _gc_*) are kept so its pictures look the same as before.
// Theme: the game's accent for edge and writing on its fill. Custom: the theme with the face buttons in the
// player's four colors. Mono: one color. Rainbow: the theme's fill with edge and writing going round the color wheel,
// each button a step further round (CoD3's rainbow).
// Outline: no body and no well; the edge and the writing keep their colors (a colored button's color goes to its
// edge and writing; mono's dark writing becomes the mono color).

#include <cmath>

#include "raster.h"

namespace glyphkit {
namespace {

Rgba Hex(uint32_t v) {
  return {float(v >> 24) / 255.0f, float((v >> 16) & 0xFF) / 255.0f, float((v >> 8) & 0xFF) / 255.0f,
          float(v & 0xFF) / 255.0f};
}
Rgba Scale(Rgba c, float k) { return {c.r * k, c.g * k, c.b * k, c.a}; }
Rgba Alpha(Rgba c, float a) { return {c.r, c.g, c.b, c.a * a}; }
Rgba Opaque(Rgba c) { return {c.r, c.g, c.b, 1.0f}; }

Rgba Hue(float h) {  // full saturation, a little below full value, as CoD3's rainbow
  h = h - std::floor(h);
  const float v = 0.95f, s = 0.75f;
  const float k[3] = {std::fmod(5.0f + h * 6.0f, 6.0f), std::fmod(3.0f + h * 6.0f, 6.0f),
                      std::fmod(1.0f + h * 6.0f, 6.0f)};
  float out[3];
  for (int i = 0; i < 3; ++i) out[i] = v - v * s * std::fmax(0.0f, std::fmin(std::fmin(k[i], 4.0f - k[i]), 1.0f));
  return {out[0], out[1], out[2], 1.0f};
}

enum class Accent { kNone, kBody, kInk };

// Where a family's face colors go, and the colors (south, east, west, north).
struct FaceColors {
  Accent where;
  uint32_t rgba[4];
};

FaceColors FaceOf(gk_family f) {
  switch (f) {
    case GK_FAMILY_XBOX:
    case GK_FAMILY_XBOX360: return {Accent::kBody, {0x3FA34DFF, 0xCF3B36FF, 0x2F6FD0FF, 0xE2B22CFF}};
    case GK_FAMILY_XBOXONE:
    case GK_FAMILY_XBOXSERIES: return {Accent::kInk, {0x5BC46AFF, 0xEE5A55FF, 0x5A93EEFF, 0xF0C640FF}};
    case GK_FAMILY_PS2:
    case GK_FAMILY_PS3:
    case GK_FAMILY_PS4:
    case GK_FAMILY_PS5: return {Accent::kInk, {0x7CACEAFF, 0xEE6060FF, 0xEC84D6FF, 0x48CEA0FF}};  // CoD3's
    case GK_FAMILY_GAMECUBE: return {Accent::kBody, {0x2EA860FF, 0x96969EFF, 0xCC3A3AFF, 0x96969EFF}};
    default: return {Accent::kNone, {0, 0, 0, 0}};
  }
}

int FaceIndex(gk_button b) {
  switch (b) {
    case GK_BTN_SOUTH: return 0;
    case GK_BTN_EAST: return 1;
    case GK_BTN_WEST: return 2;
    case GK_BTN_NORTH: return 3;
    default: return -1;
  }
}

// The dark controller look every family shares.
void DarkButtons(PaintColors* p) {
  p->of[int(Paint::kBody)] = Hex(0x303034EBu);
  p->of[int(Paint::kRim)] = Hex(0x6A6A74FFu);
  p->of[int(Paint::kInk)] = Hex(0xF0F0F0FFu);
  p->of[int(Paint::kHighlight)] = Hex(0xFFFFFF48u);
  p->of[int(Paint::kDetail)] = Hex(0xF0F0F0FFu);
  p->of[int(Paint::kBase)] = Hex(0x1A1A1EE0u);
}

void Theme(PaintColors* p, Rgba accent, Rgba fill) {
  p->of[int(Paint::kBody)] = fill;
  p->of[int(Paint::kRim)] = accent;
  p->of[int(Paint::kInk)] = accent;
  p->of[int(Paint::kHighlight)] = Alpha(accent, 0.35f);
  p->of[int(Paint::kDetail)] = accent;
  p->of[int(Paint::kBase)] = Alpha(Scale(fill, 0.7f), fill.a);
}

// A colored button: `c` as its body, a darker edge, white writing.
void ColoredBody(PaintColors* p, Rgba c, bool dark_ink = false) {
  p->of[int(Paint::kBody)] = Opaque(c);
  p->of[int(Paint::kRim)] = Opaque(Scale(c, 0.72f));
  p->of[int(Paint::kInk)] = dark_ink ? Hex(0x1C1C20FFu) : Hex(0xF8F8F8FFu);
}

bool IsKeyboardButton(gk_button b) { return b >= GK_BTN_MOUSE_LEFT && b <= GK_BTN_KEY; }

}  // namespace

int64_t RainbowStep(int64_t time_ms) {
  // floor(time_ms * steps / period), also before 0, then round the wheel.
  const int64_t num = time_ms * kRainbowSteps;
  const int64_t n = num / kRainbowPeriodMs - (num % kRainbowPeriodMs < 0 ? 1 : 0);
  return ((n % kRainbowSteps) + kRainbowSteps) % kRainbowSteps;
}

PaintColors PaletteFor(const gk_style& s, gk_family family, gk_button button, int64_t rainbow_step) {
  PaintColors p;
  const Rgba accent = Hex(s.accent), fill = Hex(s.fill);
  const bool keys = family == GK_FAMILY_KEYBOARD || IsKeyboardButton(button);
  const int face = FaceIndex(button);
  const FaceColors fc = FaceOf(family);
  Accent where = Accent::kNone;  // where an accent color went (for the outline rule)
  switch (s.color) {
    case GK_COLOR_ORIGINAL:
    case GK_COLOR_CUSTOM: {
      const bool custom = s.color == GK_COLOR_CUSTOM;
      if (keys || custom) {
        Theme(&p, accent, fill);
      } else {
        DarkButtons(&p);
      }
      if (!keys && face >= 0) {
        const Accent at = custom ? (fc.where == Accent::kNone ? Accent::kBody : fc.where) : fc.where;
        const Rgba c = Hex(custom ? s.face[face] : fc.rgba[face]);
        if (at == Accent::kBody) ColoredBody(&p, c);
        if (at == Accent::kInk) p.of[int(Paint::kInk)] = c;
        where = at;
      }
      if (!keys && !custom) {
        const bool c_stick =
            button == GK_BTN_RSTICK || (button >= GK_BTN_RSTICK_UP && button <= GK_BTN_RSTICK_LEFTRIGHT);
        if (family == GK_FAMILY_GAMECUBE && button == GK_BTN_RB) {
          ColoredBody(&p, Hex(0x7850B0FFu));  // Z
          where = Accent::kBody;
        }
        if (family == GK_FAMILY_GAMECUBE && c_stick) {
          p.of[int(Paint::kBody)] = Hex(0xE6BE2EFFu);
          p.of[int(Paint::kInk)] = Hex(0x1C1C20FFu);
        }
        if (family == GK_FAMILY_XBOX && button == GK_BTN_BLACK) {
          ColoredBody(&p, Hex(0x141416FFu));
          where = Accent::kBody;
        }
        if (family == GK_FAMILY_XBOX && button == GK_BTN_WHITE) {
          ColoredBody(&p, Hex(0xE8E8E8FFu), true);
          where = Accent::kBody;
        }
      }
      break;
    }
    case GK_COLOR_MONO: {
      const Rgba m = Hex(s.mono);
      p.of[int(Paint::kBody)] = m;
      p.of[int(Paint::kRim)] = Alpha(Scale(m, 0.7f), m.a);
      p.of[int(Paint::kInk)] = Alpha(Hex(0x18181CFFu), m.a);
      p.of[int(Paint::kHighlight)] = Alpha(Hex(0xFFFFFFFFu), 0.3f * m.a);
      p.of[int(Paint::kDetail)] = Alpha(Hex(0x18181CFFu), m.a);
      p.of[int(Paint::kBase)] = Alpha(Scale(m, 0.45f), m.a * 0.85f);
      where = Accent::kBody;  // in outline, the writing takes the mono color
      break;
    }
    case GK_COLOR_THEME: Theme(&p, accent, fill); break;
    case GK_COLOR_RAINBOW: {
      Theme(&p, accent, fill);
      const int n = int(button);  // each button a step further round, as CoD3's (it steps by its own ids)
      const Rgba h = Hue(float(rainbow_step) / float(kRainbowSteps) + float(n) * 0.137f);
      p.of[int(Paint::kRim)] = h;
      p.of[int(Paint::kInk)] = h;
      p.of[int(Paint::kDetail)] = h;
      p.of[int(Paint::kHighlight)] = Alpha(h, 0.35f);
      break;
    }
    default: DarkButtons(&p); break;
  }
  if (s.shape == GK_SHAPE_OUTLINE) {
    if (where == Accent::kBody) {  // the button's color would vanish with its body: give it to the edge and writing
      const Rgba c = Opaque(p.of[int(Paint::kBody)]);
      p.of[int(Paint::kRim)] = c;
      p.of[int(Paint::kInk)] = c;
      p.of[int(Paint::kDetail)] = c;
    }
    p.of[int(Paint::kBody)].a = 0.0f;
    p.of[int(Paint::kBase)].a = 0.0f;
    p.of[int(Paint::kHighlight)].a = 0.0f;
  }
  // The shadow: soft black, lighter under outlines; none when the player turned it off.
  p.of[int(Paint::kShadow)] = s.shadow ? Hex(s.shape == GK_SHAPE_OUTLINE ? 0x00000060u : 0x000000A8u) : Rgba{};
  return p;
}

}  // namespace glyphkit
