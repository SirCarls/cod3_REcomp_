// glyphkit_sheet - every glyph set on preview pictures (PNG), to look at the art. [glyph-suite] 2026-12-01
//   glyphkit_sheet OUT_DIR [TEXT_PX]
// Writes OUT_DIR/glyphkit-sets.png (every family, every button, original colors), glyphkit-looks.png (each color
// mode and shape for a few families), glyphkit-sizes.png (the same glyphs drawn at text sizes 10 to 112 px: each
// one drawn at its size, none scaled). The PNG writer is our own (stored deflate blocks; no library).

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "glyphkit/glyphkit.h"

namespace {

// ---- A minimal PNG writer. ---------------------------------------------------------------------------------------
uint32_t Crc(const uint8_t* p, size_t n, uint32_t c = 0xFFFFFFFFu) {
  for (size_t i = 0; i < n; ++i) {
    c ^= p[i];
    for (int k = 0; k < 8; ++k) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
  }
  return c;
}
void Be32(std::vector<uint8_t>* v, uint32_t x) {
  for (int s = 24; s >= 0; s -= 8) v->push_back(uint8_t(x >> s));
}
void Chunk(std::vector<uint8_t>* out, const char* type, const std::vector<uint8_t>& data) {
  Be32(out, uint32_t(data.size()));
  std::vector<uint8_t> body(type, type + 4);
  body.insert(body.end(), data.begin(), data.end());
  out->insert(out->end(), body.begin(), body.end());
  Be32(out, Crc(body.data(), body.size()) ^ 0xFFFFFFFFu);
}
bool WritePng(const std::string& path, int w, int h, const std::vector<uint8_t>& rgb) {
  std::vector<uint8_t> raw;
  raw.reserve(size_t(h) * (size_t(w) * 3 + 1));
  for (int y = 0; y < h; ++y) {
    raw.push_back(0);
    raw.insert(raw.end(), rgb.begin() + long(y) * w * 3, rgb.begin() + long(y + 1) * w * 3);
  }
  std::vector<uint8_t> z = {0x78, 0x01};
  uint32_t a = 1, b = 0;
  for (uint8_t c : raw) a = (a + c) % 65521u, b = (b + a) % 65521u;
  for (size_t i = 0; i < raw.size() || i == 0; i += 65535) {
    const size_t n = std::min<size_t>(65535, raw.size() - i);
    z.push_back(i + n >= raw.size() ? 1 : 0);
    z.push_back(uint8_t(n)), z.push_back(uint8_t(n >> 8));
    z.push_back(uint8_t(~n)), z.push_back(uint8_t(~n >> 8));
    z.insert(z.end(), raw.begin() + long(i), raw.begin() + long(i + n));
    if (n == 0) break;
  }
  Be32(&z, (b << 16) | a);
  std::vector<uint8_t> png = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
  std::vector<uint8_t> ihdr;
  Be32(&ihdr, uint32_t(w)), Be32(&ihdr, uint32_t(h));
  ihdr.insert(ihdr.end(), {8, 2, 0, 0, 0});
  Chunk(&png, "IHDR", ihdr);
  Chunk(&png, "IDAT", z);
  Chunk(&png, "IEND", {});
  FILE* f = std::fopen(path.c_str(), "wb");
  if (!f) return false;
  const bool ok = std::fwrite(png.data(), 1, png.size(), f) == png.size();
  return std::fclose(f) == 0 && ok;
}

// ---- A page to place glyphs on. -----------------------------------------------------------------------------------
struct Page {
  int w, h;
  std::vector<uint8_t> rgb;
  Page(int w_, int h_) : w(w_), h(h_), rgb(size_t(w_) * size_t(h_) * 3) {
    for (int y = 0; y < h; ++y)  // a soft vertical gradient: the shadow and the edges show on light and dark
      for (int x = 0; x < w; ++x) {
        const int v = 70 - y * 40 / std::max(1, h);
        uint8_t* p = &rgb[(size_t(y) * size_t(w) + size_t(x)) * 3];
        p[0] = uint8_t(v), p[1] = uint8_t(v + 6), p[2] = uint8_t(v + 4);
      }
  }
  void Band(int y0, int y1, int r, int g, int b) {  // a background band (a light one to check the glyphs on)
    for (int y = std::max(0, y0); y < std::min(h, y1); ++y)
      for (int x = 0; x < w; ++x) {
        uint8_t* p = &rgb[(size_t(y) * size_t(w) + size_t(x)) * 3];
        p[0] = uint8_t(r), p[1] = uint8_t(g), p[2] = uint8_t(b);
      }
  }
  // Places a premultiplied picture with its top left at (x, y), over the page.
  void Put(int x, int y, int pw, int ph, const uint8_t* px) {
    for (int j = 0; j < ph; ++j)
      for (int i = 0; i < pw; ++i) {
        const int X = x + i, Y = y + j;
        if (X < 0 || Y < 0 || X >= w || Y >= h) continue;
        const uint8_t* s = px + (size_t(j) * size_t(pw) + size_t(i)) * 4;
        uint8_t* d = &rgb[(size_t(Y) * size_t(w) + size_t(X)) * 3];
        for (int c = 0; c < 3; ++c) d[c] = uint8_t(std::min(255, s[c] + d[c] * (255 - s[3]) / 255));
      }
  }
};

// Draws a glyph at (x, y) (y: the top of the text line) and returns its width.
int Glyph(Page* page, const gk_style& s, gk_family f, gk_button b, const char* label, float text_px, int x, int y,
          int64_t ms = 1500) {
  int w = 0, h = 0;
  gk_measure(&s, f, b, label, text_px, &w, &h);
  if (w <= 0 || h <= 0) return 0;
  std::vector<uint8_t> px(size_t(w) * size_t(h) * 4);
  if (gk_render(&s, f, b, label, text_px, ms, px.data(), w * 4, w, h) != 0) return 0;
  page->Put(x, y + int(std::lround((text_px - float(h)) * 0.5f)), w, h, px.data());
  return w;
}

// A caption: our own key-cap glyph with the words, in the theme look.
int Caption(Page* page, const char* words, float text_px, int x, int y) {
  gk_style s;
  gk_style_default(&s);
  s.color = GK_COLOR_THEME;
  s.shadow = 0;
  return Glyph(page, s, GK_FAMILY_KEYBOARD, GK_BTN_KEY, words, text_px, x, y);
}

const char* const kKeyLabels[] = {"SPACE", "F", "ENTER", "SHIFT", "ESC", "UPARROW"};

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::fprintf(stderr, "usage: glyphkit_sheet OUT_DIR [TEXT_PX]\n");
    return 2;
  }
  const std::string dir = argv[1];
  const float tp = argc > 2 ? float(std::atof(argv[2])) : 40.0f;
  const int gap = int(tp * 0.3f), row = int(tp * 1.7f), cap_w = int(tp * 9.0f);
  int fails = 0;

  {  // Every family, every button.
    const int rows = GK_FAMILY_COUNT - 1;
    Page page(cap_w + int(tp * 1.4f) * (GK_BTN_COUNT + 8), row * rows + row);
    gk_style s;
    gk_style_default(&s);
    for (int f = GK_FAMILY_XBOX; f < GK_FAMILY_COUNT; ++f) {
      const int y = row / 2 + row * (f - 1);
      Caption(&page, gk_family_key(gk_family(f)), tp * 0.6f, gap, y + int(tp * 0.2f));
      int x = cap_w;
      for (int b = 0; b < GK_BTN_COUNT; ++b) {
        if (b == GK_BTN_KEY) {
          for (const char* k : kKeyLabels) x += Glyph(&page, s, gk_family(f), gk_button(b), k, tp, x, y) + gap;
        } else {
          x += Glyph(&page, s, gk_family(f), gk_button(b), nullptr, tp, x, y) + gap;
        }
      }
    }
    fails += !WritePng(dir + "/glyphkit-sets.png", page.w, page.h, page.rgb);
  }

  {  // Each look on a few families; the lower half again on a light band.
    const gk_family fams[] = {GK_FAMILY_XBOX360, GK_FAMILY_XBOXSERIES, GK_FAMILY_PS5, GK_FAMILY_SWITCH,
                              GK_FAMILY_GAMECUBE, GK_FAMILY_GENERIC, GK_FAMILY_KEYBOARD};
    const gk_button btns[] = {GK_BTN_SOUTH, GK_BTN_EAST, GK_BTN_WEST, GK_BTN_NORTH, GK_BTN_LT, GK_BTN_RB,
                              GK_BTN_DPAD_UP, GK_BTN_LSTICK_UPDOWN, GK_BTN_START, GK_BTN_MOUSE_RIGHT, GK_BTN_KEY};
    const int looks = GK_COLOR_COUNT * GK_SHAPE_COUNT;
    const int per = int(sizeof btns / sizeof btns[0]);
    Page page(cap_w + int(tp * 1.6f) * per * 2, row * (looks * 2) + row);
    page.Band(row / 2 + row * looks - row / 4, page.h, 205, 205, 198);
    for (int pass = 0; pass < 2; ++pass) {
      for (int l = 0; l < looks; ++l) {
        gk_style s;
        gk_style_default(&s);
        s.color = gk_color_mode(l % GK_COLOR_COUNT);
        s.shape = gk_shape(l / GK_COLOR_COUNT);
        s.mono = 0xE8E2D0FFu;
        s.face[0] = 0x40C0FFFFu, s.face[1] = 0xFF7040FFu, s.face[2] = 0xC060FFFFu, s.face[3] = 0x70E070FFu;
        const int y = row / 2 + row * (l + pass * looks);
        const std::string name = std::string(gk_color_key(s.color)) + " " + gk_shape_key(s.shape);
        Caption(&page, name.c_str(), tp * 0.5f, gap, y + int(tp * 0.25f));
        int x = cap_w;
        for (gk_family f : fams) {
          if (f == GK_FAMILY_KEYBOARD) {
            x += Glyph(&page, s, f, GK_BTN_MOUSE_RIGHT, nullptr, tp, x, y) + gap / 2;
            x += Glyph(&page, s, f, GK_BTN_KEY, "SPACE", tp, x, y) + gap / 2;
            continue;
          }
          for (int k = 0; k < 4; ++k) x += Glyph(&page, s, f, btns[k], nullptr, tp, x, y, 700 * l) + gap / 2;
          if (f == GK_FAMILY_XBOX360 || f == GK_FAMILY_PS5)
            for (int k = 4; k < 9; ++k) x += Glyph(&page, s, f, btns[k], nullptr, tp, x, y) + gap / 2;
          x += gap * 2;
        }
      }
    }
    fails += !WritePng(dir + "/glyphkit-looks.png", page.w, page.h, page.rgb);
  }

  {  // Sizes: each glyph drawn at each text height (none scaled from another).
    const float sizes[] = {10, 14, 20, 28, 40, 56, 80, 112};
    Page page(int(112 * 14), int(112 * 1.4f) * 8);
    gk_style s;
    gk_style_default(&s);
    struct Item {
      gk_family f;
      gk_button b;
      const char* label;
    } items[] = {{GK_FAMILY_PS4, GK_BTN_SOUTH, nullptr},    {GK_FAMILY_XBOXSERIES, GK_BTN_RT, nullptr},
                 {GK_FAMILY_XBOX360, GK_BTN_NORTH, nullptr}, {GK_FAMILY_SWITCH, GK_BTN_GUIDE, nullptr},
                 {GK_FAMILY_GAMECUBE, GK_BTN_SOUTH, nullptr}, {GK_FAMILY_STEAMDECK, GK_BTN_PADDLE3, nullptr},
                 {GK_FAMILY_KEYBOARD, GK_BTN_KEY, "SPACE"},  {GK_FAMILY_KEYBOARD, GK_BTN_MOUSE_LEFT, nullptr}};
    int y = 10;
    for (const Item& it : items) {
      int x = 10;
      for (float sz : sizes) x += Glyph(&page, s, it.f, it.b, it.label, sz, x, y + int((112 - sz) / 2)) + 16;
      y += int(112 * 1.4f);
    }
    fails += !WritePng(dir + "/glyphkit-sizes.png", page.w, page.h, page.rgb);
  }
  std::printf("glyphkit_sheet: %s (%s)\n", fails ? "FAILED to write" : "written", dir.c_str());
  return fails ? 1 : 0;
}
