// glyphkit - the C interface: styles and their text, the menu choices, which family to draw, the buttons' names,
// measuring and drawing a glyph, and the picture cache. [glyph-suite] 2026-12-01

#include "glyphkit/glyphkit.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>  // std::strtof (mingw needs it named) [glyph-suite] 2026-12-01
#include <cstring>
#include <string>
#include <vector>

#include "raster.h"

namespace {

using namespace glyphkit;

// ---- Menu words. ----------------------------------------------------------------------------------------------
struct Choice {
  const char* key;
  const char* label;
};

const Choice kFamilies[GK_FAMILY_COUNT] = {
    {"auto", "Automatic (your controller)"},
    {"xbox", "Xbox (original)"},
    {"xbox360", "Xbox 360"},
    {"xboxone", "Xbox One"},
    {"xboxseries", "Xbox Series X|S"},
    {"ps2", "PlayStation 2"},
    {"ps3", "PlayStation 3"},
    {"ps4", "PlayStation 4"},
    {"ps5", "PlayStation 5"},
    {"switch", "Nintendo Switch Pro"},
    {"joycon", "Nintendo Joy-Con"},
    {"gamecube", "GameCube"},
    {"steamdeck", "Steam Deck"},
    {"generic", "Generic (positions)"},
    {"keyboard", "Keyboard and mouse"},
};
const Choice kColors[GK_COLOR_COUNT] = {
    {"original", "Original (the controller's colors)"},
    {"mono", "One color"},
    {"theme", "Game theme"},
    {"custom", "Custom colors"},
    {"rainbow", "Rainbow"},
};
const Choice kShapes[GK_SHAPE_COUNT] = {
    {"filled", "Filled"},
    {"outline", "Outline"},
};
const char* const kButtonKeys[GK_BTN_COUNT] = {
    "south", "east", "west", "north", "lb", "rb", "lt", "rt", "l3", "r3", "lstick", "rstick",
    "lstick_up", "lstick_down", "lstick_left", "lstick_right", "lstick_updown", "lstick_leftright",
    "rstick_up", "rstick_down", "rstick_left", "rstick_right", "rstick_updown", "rstick_leftright",
    "dpad", "dpad_up", "dpad_down", "dpad_left", "dpad_right", "dpad_updown", "dpad_leftright",
    "start", "back", "guide", "touchpad", "capture", "black", "white",
    "paddle1", "paddle2", "paddle3", "paddle4",
    "mouse_left", "mouse_right", "mouse_middle", "mouse_4", "mouse_5", "wheel_up", "wheel_down", "mouse_move",
    "key",
};

bool SameWord(const char* a, const char* b) {
  for (; *a && *b; ++a, ++b)
    if (std::tolower(static_cast<unsigned char>(*a)) != std::tolower(static_cast<unsigned char>(*b))) return false;
  return *a == *b;
}

// ---- Style text. -----------------------------------------------------------------------------------------------
bool ParseColor(const std::string& text, uint32_t* out) {
  std::string t = text;
  if (!t.empty() && t[0] == '#') t.erase(0, 1);
  if (t.size() != 6 && t.size() != 8) return false;
  uint32_t v = 0;
  for (char ch : t) {
    const int d = std::isdigit(static_cast<unsigned char>(ch)) ? ch - '0'
                  : (ch >= 'a' && ch <= 'f')                    ? ch - 'a' + 10
                  : (ch >= 'A' && ch <= 'F')                    ? ch - 'A' + 10
                                                                : -1;
    if (d < 0) return false;
    v = (v << 4) | uint32_t(d);
  }
  *out = t.size() == 6 ? (v << 8) | 0xFFu : v;
  return true;
}

void PutColor(std::string* s, uint32_t v) {
  char buf[12];
  if ((v & 0xFF) == 0xFF)
    std::snprintf(buf, sizeof buf, "%06X", unsigned(v >> 8));
  else
    std::snprintf(buf, sizeof buf, "%08X", unsigned(v));
  *s += buf;
}

// ---- Device ids. -----------------------------------------------------------------------------------------------
// USB vendor and product ids are public facts (each pad reports them); the table is our own.
struct DeviceId {
  uint16_t vendor, product;
  gk_family family;
};
const DeviceId kDevices[] = {
    // Microsoft
    {0x045e, 0x0202, GK_FAMILY_XBOX}, {0x045e, 0x0285, GK_FAMILY_XBOX}, {0x045e, 0x0287, GK_FAMILY_XBOX},
    {0x045e, 0x0288, GK_FAMILY_XBOX}, {0x045e, 0x0289, GK_FAMILY_XBOX},
    {0x045e, 0x028e, GK_FAMILY_XBOX360}, {0x045e, 0x028f, GK_FAMILY_XBOX360}, {0x045e, 0x0291, GK_FAMILY_XBOX360},
    {0x045e, 0x02a1, GK_FAMILY_XBOX360}, {0x045e, 0x0719, GK_FAMILY_XBOX360},
    {0x045e, 0x02d1, GK_FAMILY_XBOXONE}, {0x045e, 0x02dd, GK_FAMILY_XBOXONE}, {0x045e, 0x02e0, GK_FAMILY_XBOXONE},
    {0x045e, 0x02e3, GK_FAMILY_XBOXONE}, {0x045e, 0x02ea, GK_FAMILY_XBOXONE}, {0x045e, 0x02fd, GK_FAMILY_XBOXONE},
    {0x045e, 0x0b00, GK_FAMILY_XBOXONE}, {0x045e, 0x0b05, GK_FAMILY_XBOXONE},
    {0x045e, 0x0b12, GK_FAMILY_XBOXSERIES}, {0x045e, 0x0b13, GK_FAMILY_XBOXSERIES},
    {0x045e, 0x0b20, GK_FAMILY_XBOXSERIES}, {0x045e, 0x0b21, GK_FAMILY_XBOXSERIES},
    {0x045e, 0x0b22, GK_FAMILY_XBOXSERIES},
    // Sony
    {0x054c, 0x0268, GK_FAMILY_PS3},
    {0x054c, 0x05c4, GK_FAMILY_PS4}, {0x054c, 0x09cc, GK_FAMILY_PS4}, {0x054c, 0x0ba0, GK_FAMILY_PS4},
    {0x054c, 0x0ce6, GK_FAMILY_PS5}, {0x054c, 0x0df2, GK_FAMILY_PS5},
    // Nintendo
    {0x057e, 0x2009, GK_FAMILY_SWITCH}, {0x057e, 0x2006, GK_FAMILY_JOYCON}, {0x057e, 0x2007, GK_FAMILY_JOYCON},
    {0x057e, 0x2008, GK_FAMILY_JOYCON}, {0x057e, 0x0337, GK_FAMILY_GAMECUBE},
    // Valve
    {0x28de, 0x1205, GK_FAMILY_STEAMDECK},
};

bool NameHas(const std::string& lower, const char* word) { return lower.find(word) != std::string::npos; }

// ---- Building. -------------------------------------------------------------------------------------------------
bool IsKeyboardButton(gk_button b) { return b >= GK_BTN_MOUSE_LEFT && b <= GK_BTN_KEY; }

bool ValidStyle(const gk_style* s) {
  return s != nullptr && s->family >= 0 && s->family < GK_FAMILY_COUNT && s->color >= 0 &&
         s->color < GK_COLOR_COUNT && s->shape >= 0 && s->shape < GK_SHAPE_COUNT;
}

float SizeOf(const gk_style& s) { return std::isfinite(s.size) ? std::clamp(s.size, 0.6f, 2.0f) : 1.0f; }

int HeightPx(const gk_style& s, float text_px) {
  if (!std::isfinite(text_px) || text_px <= 0.0f) return 0;
  return std::max(4, int(std::lround(text_px * SizeOf(s))));
}

// A last resort: a cap with the button's name (never reached by a complete set; kept so nothing draws empty).
void NamedCap(Canvas& c, const char* name) {
  const float h = 0.48f, thick = c.Stroke(0.07f, 1.0f);
  c.width = std::max(1.0f, Canvas::TextWidth(h, name, thick) + 0.4f);
  parts::Cap(c, 0.04f, 0.06f, c.width - 0.08f, 0.90f, 0.18f);
  c.Text((c.width - 0.04f) * 0.5f, 0.48f, h, name, thick, Paint::kInk, c.width - 0.3f);
}

uint64_t Fnv(uint64_t h, const void* data, size_t n) {
  const auto* p = static_cast<const uint8_t*>(data);
  for (size_t i = 0; i < n; ++i) h = (h ^ p[i]) * 0x100000001b3ull;
  return h;
}
template <typename T>
uint64_t FnvOf(uint64_t h, const T& v) {
  return Fnv(h, &v, sizeof v);
}

}  // namespace

namespace glyphkit {

float Build(const gk_style& style, gk_family family, gk_button button, const char* label, float px,
            std::vector<Shape>* shapes) {
  Context ctx;
  ctx.family = gk_family_for_button(family, button);
  // The original pad's WHITE and BLACK on any other controller are its left and right bumpers, as later Xbox pads
  // and PC drivers map them (an original-Xbox game such as Big Red One asks for them). [glyph-suite] 2026-12-01
  if (ctx.family != GK_FAMILY_XBOX && ctx.family != GK_FAMILY_KEYBOARD) {
    if (button == GK_BTN_WHITE) button = GK_BTN_LB;
    if (button == GK_BTN_BLACK) button = GK_BTN_RB;
  }
  ctx.button = button;
  ctx.label = label != nullptr ? label : "";
  for (char& ch : ctx.label) ch = char(std::toupper(static_cast<unsigned char>(ch)));
  ctx.px = px;
  ctx.outline = style.shape == GK_SHAPE_OUTLINE;
  Canvas c(ctx);
  bool done = false;
  switch (ctx.family) {
    case GK_FAMILY_XBOX:
    case GK_FAMILY_XBOX360:
    case GK_FAMILY_XBOXONE:
    case GK_FAMILY_XBOXSERIES: done = BuildXbox(c); break;
    case GK_FAMILY_PS2:
    case GK_FAMILY_PS3:
    case GK_FAMILY_PS4:
    case GK_FAMILY_PS5: done = BuildPlayStation(c); break;
    case GK_FAMILY_SWITCH:
    case GK_FAMILY_JOYCON:
    case GK_FAMILY_GAMECUBE: done = BuildNintendo(c); break;
    case GK_FAMILY_STEAMDECK: done = BuildSteamDeck(c); break;
    case GK_FAMILY_KEYBOARD: done = BuildKeyboard(c); break;
    default: break;
  }
  if (!done) {
    // The generic set draws what a family lacks; it shows the button the game asked for by position.
    Context gen = ctx;
    gen.family = GK_FAMILY_GENERIC;
    Canvas g(gen);
    if (BuildGeneric(g)) {
      *shapes = g.shapes();
      return g.width;
    }
    Canvas n(ctx);
    NamedCap(n, gk_button_name(ctx.family, button));
    *shapes = n.shapes();
    return n.width;
  }
  *shapes = c.shapes();
  return c.width;
}

}  // namespace glyphkit

extern "C" {

void gk_style_default(gk_style* s) {
  if (s == nullptr) return;
  s->family = GK_FAMILY_AUTO;
  s->color = GK_COLOR_ORIGINAL;
  s->shape = GK_SHAPE_FILLED;
  s->size = 1.0f;
  s->accent = 0xD6AC68FFu;
  s->fill = 0x14100ACCu;
  s->mono = 0xF0F0F0FFu;
  s->face[0] = 0x7CACEAFFu;  // CoD3's custom defaults (its PlayStation colors)
  s->face[1] = 0xEE6060FFu;
  s->face[2] = 0xEC84D6FFu;
  s->face[3] = 0x48CEA0FFu;
  s->shadow = 1;
  s->ps_swap = 0;
}

int gk_style_parse(gk_style* s, const char* text) {
  if (s == nullptr || text == nullptr) return 0;
  int bad = 0;
  const std::string all(text);
  size_t i = 0;
  while (i < all.size()) {
    while (i < all.size() && (std::isspace(static_cast<unsigned char>(all[i])) || all[i] == ';')) ++i;
    size_t j = i;
    while (j < all.size() && !std::isspace(static_cast<unsigned char>(all[j])) && all[j] != ';') ++j;
    if (j == i) break;
    const std::string tok = all.substr(i, j - i);
    i = j;
    const size_t eq = tok.find('=');
    if (eq == std::string::npos) {
      ++bad;
      continue;
    }
    std::string key = tok.substr(0, eq);
    const std::string val = tok.substr(eq + 1);
    for (char& ch : key) ch = char(std::tolower(static_cast<unsigned char>(ch)));
    bool ok = false;
    if (key == "family") {
      gk_family f;
      if ((ok = gk_family_from_key(val.c_str(), &f) != 0)) s->family = f;
    } else if (key == "color") {
      for (int k = 0; k < GK_COLOR_COUNT && !ok; ++k)
        if (SameWord(val.c_str(), kColors[k].key)) s->color = gk_color_mode(k), ok = true;
    } else if (key == "shape") {
      for (int k = 0; k < GK_SHAPE_COUNT && !ok; ++k)
        if (SameWord(val.c_str(), kShapes[k].key)) s->shape = gk_shape(k), ok = true;
    } else if (key == "size") {
      char* end = nullptr;
      const float v = std::strtof(val.c_str(), &end);
      if (end != val.c_str() && *end == '\0' && std::isfinite(v)) s->size = std::clamp(v, 0.6f, 2.0f), ok = true;
    } else if (key == "accent") {
      ok = ParseColor(val, &s->accent);
    } else if (key == "fill") {
      ok = ParseColor(val, &s->fill);
    } else if (key == "mono") {
      ok = ParseColor(val, &s->mono);
    } else if (key == "face") {
      uint32_t f[4];
      size_t a = 0;
      int n = 0;
      ok = true;
      while (ok && n < 4) {
        const size_t b = val.find(',', a);
        ok = ParseColor(val.substr(a, b == std::string::npos ? std::string::npos : b - a), &f[n++]);
        if (b == std::string::npos) break;
        a = b + 1;
      }
      ok = ok && n == 4;
      if (ok) std::memcpy(s->face, f, sizeof f);
    } else if (key == "shadow" || key == "ps_swap") {
      if (val == "0" || val == "1") {
        (key == "shadow" ? s->shadow : s->ps_swap) = val[0] - '0';
        ok = true;
      }
    }
    if (!ok) ++bad;
  }
  return bad;
}

size_t gk_style_format(const gk_style* s, char* out, size_t size) {
  if (s == nullptr) return 0;
  gk_style d;
  gk_style_default(&d);
  const gk_style& v = ValidStyle(s) ? *s : d;
  std::string t = "family=";
  t += kFamilies[v.family].key;
  t += " color=";
  t += kColors[v.color].key;
  t += " shape=";
  t += kShapes[v.shape].key;
  char buf[32];
  std::snprintf(buf, sizeof buf, " size=%.2f", double(SizeOf(v)));
  t += buf;
  t += " accent=";
  PutColor(&t, v.accent);
  t += " fill=";
  PutColor(&t, v.fill);
  t += " mono=";
  PutColor(&t, v.mono);
  t += " face=";
  for (int k = 0; k < 4; ++k) {
    if (k) t += ',';
    PutColor(&t, v.face[k]);
  }
  t += v.shadow ? " shadow=1" : " shadow=0";
  if (v.ps_swap) t += " ps_swap=1";
  if (out != nullptr && size > 0) {
    const size_t n = std::min(size - 1, t.size());
    std::memcpy(out, t.data(), n);
    out[n] = '\0';
  }
  return t.size();
}

const char* gk_family_key(gk_family f) { return f >= 0 && f < GK_FAMILY_COUNT ? kFamilies[f].key : nullptr; }
const char* gk_family_label(gk_family f) { return f >= 0 && f < GK_FAMILY_COUNT ? kFamilies[f].label : nullptr; }
const char* gk_color_key(gk_color_mode c) { return c >= 0 && c < GK_COLOR_COUNT ? kColors[c].key : nullptr; }
const char* gk_color_label(gk_color_mode c) { return c >= 0 && c < GK_COLOR_COUNT ? kColors[c].label : nullptr; }
const char* gk_shape_key(gk_shape s) { return s >= 0 && s < GK_SHAPE_COUNT ? kShapes[s].key : nullptr; }
const char* gk_shape_label(gk_shape s) { return s >= 0 && s < GK_SHAPE_COUNT ? kShapes[s].label : nullptr; }
const char* gk_button_key(gk_button b) { return b >= 0 && b < GK_BTN_COUNT ? kButtonKeys[b] : nullptr; }

int gk_family_from_key(const char* key, gk_family* out) {
  if (key == nullptr) return 0;
  for (int k = 0; k < GK_FAMILY_COUNT; ++k) {
    if (SameWord(key, kFamilies[k].key)) {
      if (out) *out = gk_family(k);
      return 1;
    }
  }
  // CoD3's older cod3_glyph_style words.
  struct Old {
    const char* key;
    gk_family f;
  };
  static const Old kOld[] = {{"playstation", GK_FAMILY_PS4}, {"playstation2", GK_FAMILY_PS2},
                             {"nintendo", GK_FAMILY_SWITCH}, {"xbox_one", GK_FAMILY_XBOXONE},
                             {"series", GK_FAMILY_XBOXSERIES}, {"deck", GK_FAMILY_STEAMDECK},
                             {"kbm", GK_FAMILY_KEYBOARD}};
  for (const Old& o : kOld) {
    if (SameWord(key, o.key)) {
      if (out) *out = o.f;
      return 1;
    }
  }
  return 0;
}

int gk_button_from_key(const char* key, gk_button* out) {
  if (key == nullptr) return 0;
  for (int k = 0; k < GK_BTN_COUNT; ++k) {
    if (SameWord(key, kButtonKeys[k])) {
      if (out) *out = gk_button(k);
      return 1;
    }
  }
  return 0;
}

gk_family gk_family_from_device(uint16_t vendor, uint16_t product, const char* name) {
  for (const DeviceId& d : kDevices)
    if (d.vendor == vendor && d.product == product) return d.family;
  std::string n = name != nullptr ? name : "";
  for (char& ch : n) ch = char(std::tolower(static_cast<unsigned char>(ch)));
  if (NameHas(n, "steam deck")) return GK_FAMILY_STEAMDECK;
  if (NameHas(n, "dualsense") || NameHas(n, "ps5")) return GK_FAMILY_PS5;
  if (NameHas(n, "dualshock 4") || NameHas(n, "ps4")) return GK_FAMILY_PS4;
  if (NameHas(n, "dualshock 3") || NameHas(n, "ps3") || NameHas(n, "playstation(r)3")) return GK_FAMILY_PS3;
  if (NameHas(n, "ps2") || NameHas(n, "playstation 2") || NameHas(n, "dualshock 2")) return GK_FAMILY_PS2;
  if (NameHas(n, "joy-con") || NameHas(n, "joycon")) return GK_FAMILY_JOYCON;
  if (NameHas(n, "gamecube")) return GK_FAMILY_GAMECUBE;
  if (NameHas(n, "pro controller") || NameHas(n, "switch")) return GK_FAMILY_SWITCH;
  if (NameHas(n, "xbox series")) return GK_FAMILY_XBOXSERIES;
  if (NameHas(n, "xbox one") || NameHas(n, "xbox wireless")) return GK_FAMILY_XBOXONE;
  if (NameHas(n, "xbox 360") || NameHas(n, "x360")) return GK_FAMILY_XBOX360;
  if (NameHas(n, "xbox")) return GK_FAMILY_XBOX360;
  if (vendor == 0x054c) return GK_FAMILY_PS4;  // another Sony pad
  if (vendor == 0x045e) return GK_FAMILY_XBOXONE;
  if (vendor == 0x057e) return GK_FAMILY_SWITCH;
  return GK_FAMILY_GENERIC;
}

gk_family gk_resolve_family(const gk_style* style, gk_family device, int keyboard_mouse, gk_family fallback) {
  if (keyboard_mouse) return GK_FAMILY_KEYBOARD;
  if (style != nullptr && style->family > GK_FAMILY_AUTO && style->family < GK_FAMILY_COUNT) return style->family;
  if (device > GK_FAMILY_AUTO && device < GK_FAMILY_COUNT && device != GK_FAMILY_GENERIC) return device;
  if (fallback > GK_FAMILY_AUTO && fallback < GK_FAMILY_COUNT) return fallback;
  return device == GK_FAMILY_GENERIC ? GK_FAMILY_GENERIC : GK_FAMILY_XBOX360;
}

gk_family gk_family_for_button(gk_family family, gk_button button) {
  if (IsKeyboardButton(button)) return GK_FAMILY_KEYBOARD;
  if (family <= GK_FAMILY_AUTO || family >= GK_FAMILY_COUNT) return GK_FAMILY_XBOX360;
  if (family == GK_FAMILY_KEYBOARD) return GK_FAMILY_GENERIC;  // a pad button while on keys: by position
  return family;
}

const char* gk_button_name(gk_family family, gk_button b) {
  if (b < 0 || b >= GK_BTN_COUNT) return "";
  const bool xb = family >= GK_FAMILY_XBOX && family <= GK_FAMILY_XBOXSERIES;
  const bool ps = family >= GK_FAMILY_PS2 && family <= GK_FAMILY_PS5;
  const bool nx = family == GK_FAMILY_SWITCH || family == GK_FAMILY_JOYCON;
  const bool gc = family == GK_FAMILY_GAMECUBE;
  const bool deck = family == GK_FAMILY_STEAMDECK;
  switch (b) {
    case GK_BTN_SOUTH: return ps ? "CROSS" : nx ? "B" : gc ? "A" : xb || deck ? "A" : "SOUTH";
    case GK_BTN_EAST: return ps ? "CIRCLE" : nx ? "A" : gc ? "X" : xb || deck ? "B" : "EAST";
    case GK_BTN_WEST: return ps ? "SQUARE" : nx ? "Y" : gc ? "B" : xb || deck ? "X" : "WEST";
    case GK_BTN_NORTH: return ps ? "TRIANGLE" : nx ? "X" : gc ? "Y" : xb || deck ? "Y" : "NORTH";
    case GK_BTN_LB: return ps || deck ? "L1" : nx || gc ? "L" : xb ? "LB" : "L1";
    case GK_BTN_RB: return ps || deck ? "R1" : nx ? "R" : gc ? "Z" : xb ? "RB" : "R1";
    case GK_BTN_LT: return ps || deck ? "L2" : nx ? "ZL" : gc ? "L" : xb ? "LT" : "L2";
    case GK_BTN_RT: return ps || deck ? "R2" : nx ? "ZR" : gc ? "R" : xb ? "RT" : "R2";
    case GK_BTN_L3: return ps ? "L3" : "Left Stick Click";
    case GK_BTN_R3: return ps ? "R3" : "Right Stick Click";
    case GK_BTN_LSTICK: return gc ? "Control Stick" : "Left Stick";
    case GK_BTN_RSTICK: return gc ? "C Stick" : "Right Stick";
    case GK_BTN_START:
      return family == GK_FAMILY_XBOXONE || family == GK_FAMILY_XBOXSERIES ? "MENU"
             : family == GK_FAMILY_PS4 || family == GK_FAMILY_PS5           ? "OPTIONS"
             : nx                                                            ? "+"
             : deck                                                          ? "MENU"
                                                                             : "START";
    case GK_BTN_BACK:
      return family == GK_FAMILY_XBOXONE || family == GK_FAMILY_XBOXSERIES ? "VIEW"
             : family == GK_FAMILY_PS4                                      ? "SHARE"
             : family == GK_FAMILY_PS5                                      ? "CREATE"
             : ps                                                           ? "SELECT"
             : nx                                                           ? "-"
             : deck                                                         ? "VIEW"
                                                                            : "BACK";
    case GK_BTN_GUIDE: return ps ? "PS" : nx ? "HOME" : deck ? "STEAM" : "GUIDE";
    case GK_BTN_TOUCHPAD: return deck ? "TRACKPAD" : "TOUCH PAD";
    case GK_BTN_CAPTURE: return family == GK_FAMILY_XBOXSERIES ? "SHARE" : deck ? "QUICK ACCESS" : "CAPTURE";
    case GK_BTN_BLACK: return "BLACK";
    case GK_BTN_WHITE: return "WHITE";
    case GK_BTN_PADDLE1: return deck ? "L4" : family == GK_FAMILY_JOYCON ? "SL" : "P1";
    case GK_BTN_PADDLE2: return deck ? "R4" : family == GK_FAMILY_JOYCON ? "SR" : "P2";
    case GK_BTN_PADDLE3: return deck ? "L5" : "P3";
    case GK_BTN_PADDLE4: return deck ? "R5" : "P4";
    case GK_BTN_MOUSE_LEFT: return "Left Mouse";
    case GK_BTN_MOUSE_RIGHT: return "Right Mouse";
    case GK_BTN_MOUSE_MIDDLE: return "Middle Mouse";
    case GK_BTN_MOUSE_4: return "Mouse 4";
    case GK_BTN_MOUSE_5: return "Mouse 5";
    case GK_BTN_WHEEL_UP: return "Wheel Up";
    case GK_BTN_WHEEL_DOWN: return "Wheel Down";
    case GK_BTN_MOUSE_MOVE: return "Mouse";
    case GK_BTN_KEY: return "KEY";
    default: break;
  }
  if (b >= GK_BTN_LSTICK_UP && b <= GK_BTN_LSTICK_LEFTRIGHT) return gc ? "Control Stick" : "Left Stick";
  if (b >= GK_BTN_RSTICK_UP && b <= GK_BTN_RSTICK_LEFTRIGHT) return gc ? "C Stick" : "Right Stick";
  return "D-Pad";
}

void gk_measure(const gk_style* style, gk_family family, gk_button button, const char* label, float text_px,
                int* width, int* height) {
  int w = 0, h = 0;
  if (ValidStyle(style) && button >= 0 && button < GK_BTN_COUNT) {
    h = HeightPx(*style, text_px);
    if (h > 0) {
      std::vector<Shape> shapes;
      const float dw = Build(*style, family, button, label, float(h), &shapes);
      w = std::max(1, int(std::lround(dw * float(h))));
    }
  }
  if (width) *width = w;
  if (height) *height = h;
}

int gk_render(const gk_style* style, gk_family family, gk_button button, const char* label, float text_px,
              int64_t time_ms, uint8_t* rgba, int stride, int width, int height) {
  if (!ValidStyle(style) || button < 0 || button >= GK_BTN_COUNT || rgba == nullptr || width <= 0 || height <= 0 ||
      stride < width * 4)
    return -1;
  (void)text_px;  // the picture's height is the glyph's: gk_measure already turned the text size into it
  std::vector<Shape> shapes;
  const float dw = Build(*style, family, button, label, float(height), &shapes);
  const gk_family drawn = gk_family_for_button(family, button);
  const PaintColors colors = PaletteFor(*style, drawn, button, RainbowStep(time_ms));
  Rasterize(shapes, dw, colors, width, height, rgba, stride);
  return 0;
}

uint64_t gk_picture_key(const gk_style* style, gk_family family, gk_button button, const char* label, float text_px,
                        int64_t time_ms) {
  if (!ValidStyle(style)) return 0;
  uint64_t h = 0xcbf29ce484222325ull;
  h = FnvOf(h, int(gk_family_for_button(family, button)));
  h = FnvOf(h, int(button));
  if (button == GK_BTN_KEY && label != nullptr) h = Fnv(h, label, std::strlen(label));
  h = FnvOf(h, HeightPx(*style, text_px));
  h = FnvOf(h, int(style->color));
  h = FnvOf(h, int(style->shape));
  h = FnvOf(h, style->shadow);
  if (style->color != GK_COLOR_ORIGINAL || button == GK_BTN_KEY || IsKeyboardButton(button)) {
    h = FnvOf(h, style->accent);
    h = FnvOf(h, style->fill);
  }
  if (style->color == GK_COLOR_MONO) h = FnvOf(h, style->mono);
  if (style->color == GK_COLOR_CUSTOM) h = Fnv(h, style->face, sizeof style->face);
  if (style->color == GK_COLOR_RAINBOW) h = FnvOf(h, RainbowStep(time_ms));
  return h | 1;  // never 0 (0 means "bad arguments")
}

struct gk_cache {
  struct Entry {
    gk_image image;
    std::vector<uint8_t> pixels;
    uint64_t used;
  };
  std::vector<Entry> entries;
  int max = 256;
  uint64_t clock = 0;
};

gk_cache* gk_cache_create(int max_pictures) {
  auto* c = new gk_cache;
  c->max = std::max(1, max_pictures);
  c->entries.reserve(size_t(c->max));  // entries never move: a returned picture stays where it is
  return c;
}

void gk_cache_destroy(gk_cache* cache) { delete cache; }

void gk_cache_clear(gk_cache* cache) {
  if (cache) cache->entries.clear();
}

const gk_image* gk_cache_get(gk_cache* cache, const gk_style* style, gk_family family, gk_button button,
                             const char* label, float text_px, int64_t time_ms) {
  if (cache == nullptr) return nullptr;
  const uint64_t key = gk_picture_key(style, family, button, label, text_px, time_ms);
  if (key == 0) return nullptr;
  ++cache->clock;
  for (auto& e : cache->entries) {
    if (e.image.key == key) {
      e.used = cache->clock;
      return &e.image;
    }
  }
  int w = 0, h = 0;
  gk_measure(style, family, button, label, text_px, &w, &h);
  if (w <= 0 || h <= 0) return nullptr;
  gk_cache::Entry* slot = nullptr;
  if (int(cache->entries.size()) < cache->max) {
    cache->entries.emplace_back();
    slot = &cache->entries.back();
  } else {
    slot = &*std::min_element(cache->entries.begin(), cache->entries.end(),
                              [](const gk_cache::Entry& a, const gk_cache::Entry& b) { return a.used < b.used; });
  }
  slot->pixels.assign(size_t(w) * size_t(h) * 4, 0);
  gk_render(style, family, button, label, text_px, time_ms, slot->pixels.data(), w * 4, w, h);
  slot->image.width = w;
  slot->image.height = h;
  slot->image.rgba = slot->pixels.data();
  slot->image.key = key;
  slot->used = cache->clock;
  return &slot->image;
}

}  // extern "C"
