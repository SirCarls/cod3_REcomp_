/* glyphkit's tests through its C interface (the one the C games use). [glyph-suite] 2026-12-01
 * - every family draws every button at small and large sizes: the right height, a width, some ink, no stray pixel
 *   outside its picture (premultiplied: no channel above alpha);
 * - sizes follow the text: twice the text gives twice the height and about twice the width (drawn, not scaled);
 * - the same inputs give the same bytes, and the picture key tells pictures apart;
 * - the style's text reads back what it wrote; bad words are counted and leave the default;
 * - devices by id and by name; the family a player gets. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "glyphkit/glyphkit.h"

static int g_fail = 0;
#define CHECK(c, ...)                                   \
  do {                                                  \
    if (!(c)) {                                         \
      ++g_fail;                                         \
      printf("FAIL %s:%d: ", __FILE__, __LINE__);       \
      printf(__VA_ARGS__);                              \
      printf("\n");                                     \
    }                                                   \
  } while (0)

static const char* const kKeys[] = {"F", "SPACE", "ENTER", "LSHIFT", "ESCAPE", "TAB", "1", "UPARROW", "BACKSPACE",
                                    "KP_5", "PGDN", "/"};

/* Draws one glyph and checks it; returns its width. */
static int Draw(const gk_style* s, gk_family f, gk_button b, const char* label, float text_px, uint8_t** out) {
  int w = 0, h = 0;
  gk_measure(s, f, b, label, text_px, &w, &h);
  const int want_h = (int)lroundf(text_px * s->size) < 4 ? 4 : (int)lroundf(text_px * s->size);
  CHECK(h == want_h, "%s %s %.1f: height %d, want %d", gk_family_key(f), gk_button_key(b), text_px, h, want_h);
  CHECK(w > 0 && w <= h * 6, "%s %s %.1f: width %d", gk_family_key(f), gk_button_key(b), text_px, w);
  if (w <= 0 || h <= 0) return 0;
  uint8_t* px = (uint8_t*)malloc((size_t)w * (size_t)h * 4);
  memset(px, 0xCD, (size_t)w * (size_t)h * 4);
  CHECK(gk_render(s, f, b, label, text_px, 1234, px, w * 4, w, h) == 0, "render failed");
  long ink = 0, solid = 0, bad = 0;
  for (int i = 0; i < w * h; ++i) {
    const uint8_t* p = px + i * 4;
    if (p[3] > 0) ++ink;
    if (p[3] > 200) ++solid;
    if (p[0] > p[3] + 1 || p[1] > p[3] + 1 || p[2] > p[3] + 1) ++bad;
  }
  CHECK(ink > (long)w * h / 40, "%s %s %.1f: almost empty (%ld of %d)", gk_family_key(f), gk_button_key(b), text_px,
        ink, w * h);
  CHECK(solid > 0, "%s %s %.1f: nothing solid", gk_family_key(f), gk_button_key(b), text_px);
  CHECK(bad == 0, "%s %s %.1f: %ld pixels not premultiplied", gk_family_key(f), gk_button_key(b), text_px, bad);
  if (out)
    *out = px;
  else
    free(px);
  return w;
}

static void TestEverySet(void) {
  static const float kSizes[] = {9.0f, 16.0f, 23.5f, 48.0f, 120.0f};
  gk_style s;
  gk_style_default(&s);
  for (int look = 0; look < GK_COLOR_COUNT * GK_SHAPE_COUNT; ++look) {
    s.color = (gk_color_mode)(look % GK_COLOR_COUNT);
    s.shape = (gk_shape)(look / GK_COLOR_COUNT);
    for (int f = GK_FAMILY_XBOX; f < GK_FAMILY_COUNT; ++f) {
      for (int b = 0; b < GK_BTN_COUNT; ++b) {
        for (size_t k = 0; k < sizeof kSizes / sizeof kSizes[0]; ++k) {
          if (look > 0 && k != 2) continue;  /* every size once, every look at one size */
          if (b == GK_BTN_KEY) {
            for (size_t n = 0; n < sizeof kKeys / sizeof kKeys[0]; ++n)
              Draw(&s, (gk_family)f, (gk_button)b, kKeys[n], kSizes[k], NULL);
          } else {
            Draw(&s, (gk_family)f, (gk_button)b, NULL, kSizes[k], NULL);
          }
        }
      }
    }
  }
}

static void TestSizes(void) {
  gk_style s;
  gk_style_default(&s);
  const gk_button bs[] = {GK_BTN_SOUTH, GK_BTN_LT, GK_BTN_DPAD_UP, GK_BTN_KEY, GK_BTN_MOUSE_LEFT};
  for (int f = GK_FAMILY_XBOX; f < GK_FAMILY_COUNT; ++f) {
    for (size_t i = 0; i < sizeof bs / sizeof bs[0]; ++i) {
      const char* label = bs[i] == GK_BTN_KEY ? "SPACE" : NULL;
      int w1, h1, w2, h2;
      gk_measure(&s, (gk_family)f, bs[i], label, 30.0f, &w1, &h1);
      gk_measure(&s, (gk_family)f, bs[i], label, 60.0f, &w2, &h2);
      CHECK(h2 == 2 * h1, "%s %s: heights %d %d", gk_family_key((gk_family)f), gk_button_key(bs[i]), h1, h2);
      CHECK(abs(w2 - 2 * w1) <= 2, "%s %s: widths %d %d", gk_family_key((gk_family)f), gk_button_key(bs[i]), w1, w2);
    }
  }
  s.size = 1.5f;
  int w, h;
  gk_measure(&s, GK_FAMILY_PS5, GK_BTN_SOUTH, NULL, 20.0f, &w, &h);
  CHECK(h == 30, "size 1.5 at 20 px: %d", h);
  gk_measure(&s, GK_FAMILY_PS5, GK_BTN_SOUTH, NULL, 0.0f, &w, &h);
  CHECK(w == 0 && h == 0, "no text, no glyph: %d x %d", w, h);
}

static void TestSameBytes(void) {
  gk_style s;
  gk_style_default(&s);
  uint8_t *a = NULL, *b = NULL;
  const int w = Draw(&s, GK_FAMILY_XBOXSERIES, GK_BTN_RT, NULL, 37.0f, &a);
  Draw(&s, GK_FAMILY_XBOXSERIES, GK_BTN_RT, NULL, 37.0f, &b);
  int h = 0;
  gk_measure(&s, GK_FAMILY_XBOXSERIES, GK_BTN_RT, NULL, 37.0f, NULL, &h);
  CHECK(a && b && memcmp(a, b, (size_t)w * (size_t)h * 4) == 0, "two draws differ");
  free(a);
  free(b);
  const uint64_t k1 = gk_picture_key(&s, GK_FAMILY_PS4, GK_BTN_SOUTH, NULL, 30.0f, 0);
  const uint64_t k2 = gk_picture_key(&s, GK_FAMILY_PS5, GK_BTN_SOUTH, NULL, 30.0f, 0);
  const uint64_t k3 = gk_picture_key(&s, GK_FAMILY_PS4, GK_BTN_SOUTH, NULL, 31.0f, 0);
  const uint64_t k4 = gk_picture_key(&s, GK_FAMILY_PS4, GK_BTN_SOUTH, NULL, 30.0f, 99999);
  CHECK(k1 != k2 && k1 != k3, "keys should differ");
  CHECK(k1 == k4, "the clock matters only to the rainbow");
  CHECK(gk_picture_key(&s, GK_FAMILY_KEYBOARD, GK_BTN_KEY, "F", 30.0f, 0) !=
            gk_picture_key(&s, GK_FAMILY_KEYBOARD, GK_BTN_KEY, "G", 30.0f, 0),
        "keys F and G share a key");
}

static void TestText(void) {
  gk_style s, t;
  gk_style_default(&s);
  s.family = GK_FAMILY_GAMECUBE;
  s.color = GK_COLOR_CUSTOM;
  s.shape = GK_SHAPE_OUTLINE;
  s.size = 1.25f;
  s.accent = 0x11223344u;
  s.face[2] = 0xABCDEFFFu;
  s.shadow = 0;
  char buf[256];
  const size_t n = gk_style_format(&s, buf, sizeof buf);
  CHECK(n == strlen(buf), "length %zu vs %zu", n, strlen(buf));
  gk_style_default(&t);
  CHECK(gk_style_parse(&t, buf) == 0, "own text not read whole: %s", buf);
  CHECK(t.family == s.family && t.color == s.color && t.shape == s.shape && fabsf(t.size - s.size) < 0.001f &&
            t.accent == s.accent && t.face[2] == s.face[2] && t.shadow == 0,
        "round trip: %s", buf);
  gk_style_default(&t);
  CHECK(gk_style_parse(&t, "family=ps5;color=rainbow  bogus=1 size=abc accent=#00FF00") == 2, "two bad fields");
  CHECK(t.family == GK_FAMILY_PS5 && t.color == GK_COLOR_RAINBOW && t.size == 1.0f && t.accent == 0x00FF00FFu,
        "parse values");
  gk_style_default(&t);
  CHECK(gk_style_parse(&t, "family=playstation2") == 0 && t.family == GK_FAMILY_PS2, "CoD3's old word");
  CHECK(gk_style_format(&s, buf, 8) > 8 && strlen(buf) == 7, "cut short");
  for (int f = 0; f < GK_FAMILY_COUNT; ++f) {
    gk_family back;
    CHECK(gk_family_key((gk_family)f) && gk_family_label((gk_family)f), "names of family %d", f);
    CHECK(gk_family_from_key(gk_family_key((gk_family)f), &back) && back == f, "family key %d", f);
  }
  for (int b = 0; b < GK_BTN_COUNT; ++b) {
    gk_button back;
    CHECK(gk_button_from_key(gk_button_key((gk_button)b), &back) && back == b, "button key %d", b);
  }
  CHECK(gk_family_key(GK_FAMILY_COUNT) == NULL, "past the end");
}

static void TestDevices(void) {
  CHECK(gk_family_from_device(0x045e, 0x028e, NULL) == GK_FAMILY_XBOX360, "360 pad");
  CHECK(gk_family_from_device(0x045e, 0x0b12, NULL) == GK_FAMILY_XBOXSERIES, "Series pad");
  CHECK(gk_family_from_device(0x054c, 0x0ce6, NULL) == GK_FAMILY_PS5, "DualSense");
  CHECK(gk_family_from_device(0x054c, 0x09cc, NULL) == GK_FAMILY_PS4, "DualShock 4");
  CHECK(gk_family_from_device(0x057e, 0x2009, NULL) == GK_FAMILY_SWITCH, "Pro");
  CHECK(gk_family_from_device(0x28de, 0x1205, NULL) == GK_FAMILY_STEAMDECK, "Deck");
  CHECK(gk_family_from_device(0, 0, "Sony Interactive Entertainment DualSense Wireless Controller") == GK_FAMILY_PS5,
        "by name");
  CHECK(gk_family_from_device(0, 0, "Some Arcade Stick") == GK_FAMILY_GENERIC, "unknown");
  gk_style s;
  gk_style_default(&s);
  CHECK(gk_resolve_family(&s, GK_FAMILY_PS5, 0, GK_FAMILY_XBOX360) == GK_FAMILY_PS5, "auto follows the pad");
  CHECK(gk_resolve_family(&s, GK_FAMILY_PS5, 1, GK_FAMILY_XBOX360) == GK_FAMILY_KEYBOARD, "keys in use");
  CHECK(gk_resolve_family(&s, GK_FAMILY_GENERIC, 0, GK_FAMILY_XBOX) == GK_FAMILY_XBOX, "unknown pad: the console's");
  s.family = GK_FAMILY_SWITCH;
  CHECK(gk_resolve_family(&s, GK_FAMILY_PS5, 0, GK_FAMILY_XBOX360) == GK_FAMILY_SWITCH, "the player's choice");
  CHECK(gk_family_for_button(GK_FAMILY_PS5, GK_BTN_MOUSE_LEFT) == GK_FAMILY_KEYBOARD, "mouse on a pad family");
  CHECK(strcmp(gk_button_name(GK_FAMILY_SWITCH, GK_BTN_EAST), "A") == 0, "Switch east is A");
  CHECK(strcmp(gk_button_name(GK_FAMILY_PS5, GK_BTN_BACK), "CREATE") == 0, "PS5 back");
}

static void TestCache(void) {
  gk_style s;
  gk_style_default(&s);
  gk_cache* c = gk_cache_create(4);
  const gk_image* a = gk_cache_get(c, &s, GK_FAMILY_PS4, GK_BTN_NORTH, NULL, 30.0f, 0);
  const gk_image* b = gk_cache_get(c, &s, GK_FAMILY_PS4, GK_BTN_NORTH, NULL, 30.0f, 0);
  CHECK(a && a == b, "cached");
  for (int i = 0; i < 3; ++i) gk_cache_get(c, &s, GK_FAMILY_PS4, (gk_button)i, NULL, 30.0f, 0);
  CHECK(a->key == gk_picture_key(&s, GK_FAMILY_PS4, GK_BTN_NORTH, NULL, 30.0f, 0), "still there after 3 more");
  gk_cache_destroy(c);
}

/* gk_write_png: a file that starts with the PNG signature and is at least the raw size (stored blocks). */
static void TestPng(void) {
  gk_style s;
  gk_style_default(&s);
  gk_cache* c = gk_cache_create(4);
  const gk_image* im = gk_cache_get(c, &s, GK_FAMILY_XBOX360, GK_BTN_SOUTH, NULL, 40.0f, 0);
  CHECK(im != NULL, "a picture to write");
  if (im != NULL) {
    CHECK(gk_write_png("glyphkit_test.png", im->rgba, im->width * 4, im->width, im->height) == 1, "written");
    FILE* f = fopen("glyphkit_test.png", "rb");
    unsigned char sig[8] = {0};
    long n = 0;
    if (f != NULL) {
      n = (long)fread(sig, 1, 8, f);
      fseek(f, 0, SEEK_END);
      n = ftell(f);
      fclose(f);
    }
    CHECK(sig[0] == 0x89 && sig[1] == 'P' && sig[2] == 'N' && sig[3] == 'G', "PNG signature");
    CHECK(n > (long)im->width * im->height * 4, "%ld bytes", n);
  }
  CHECK(gk_write_png("x.png", NULL, 0, 1, 1) == 0, "refuses no pixels");
  gk_cache_destroy(c);
}

int main(void) {
  TestEverySet();
  TestSizes();
  TestSameBytes();
  TestText();
  TestDevices();
  TestCache();
  TestPng();
  printf("glyphkit_test: %s (%d failures)\n", g_fail ? "FAILED" : "passed", g_fail);
  return g_fail ? 1 : 0;
}
