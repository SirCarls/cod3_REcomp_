/* glyphkit at any frame rate (project rule). [glyph-suite] 2026-12-01
 * A game draws a prompt every frame with its real-time clock. At 5, 20, 30, 60, 144 and 1000 fps (and an uneven
 * rate), over 12 s of that clock:
 * - the picture shown at a given moment is the same at every frame rate (same key, same bytes);
 * - the rainbow goes round exactly twice (once every 6 s): each frame shows the step its clock time falls in
 *   (72 steps of 6000/72 ms), so a fast rate visits every step and a slow one (5 fps) skips the ones it never sees;
 * - a still look never changes picture however many frames go by (no flicker, no frame counting). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "glyphkit/glyphkit.h"

static int g_fail = 0;
#define CHECK(c, ...)                             \
  do {                                            \
    if (!(c)) {                                   \
      ++g_fail;                                   \
      printf("FAIL %s:%d: ", __FILE__, __LINE__); \
      printf(__VA_ARGS__);                        \
      printf("\n");                               \
    }                                             \
  } while (0)

#define kMarks 25 /* every 500 ms from 0 to 12 s */

typedef struct {
  uint64_t key[kMarks];
  uint32_t sum[kMarks];
  int changes;    /* how often the picture changed from one frame to the next */
  int distinct;   /* distinct pictures seen in the first 6 s */
  int want_changes, want_distinct; /* the same counts worked out from the clock alone */
} Run;

static uint32_t Sum(const gk_image* im) {
  uint32_t h = 2166136261u;
  for (int i = 0; i < im->width * im->height * 4; ++i) h = (h ^ im->rgba[i]) * 16777619u;
  return h;
}

/* frame_us: the time between frames; jitter: an uneven rate (every other frame 1.5x as long). */
static void Play(const gk_style* s, int64_t frame_us, int jitter, Run* r) {
  memset(r, 0, sizeof *r);
  gk_cache* c = gk_cache_create(256);
  uint64_t last = 0, seen[200];
  int nseen = 0, mark = 0, last_step = -1;
  unsigned char step_seen[72] = {0};
  int64_t t_us = 0;
  /* Frames come until every mark up to 12 s has been looked at (a rate that does not land on 12 s exactly takes
   * one frame past it). */
  for (int frame = 0; mark < kMarks; ++frame) {
    const int64_t ms = t_us / 1000;
    /* The game draws whenever a frame comes; the test also looks at each 500 ms mark the moment it passes. */
    const gk_image* im = gk_cache_get(c, s, GK_FAMILY_PS5, GK_BTN_SOUTH, NULL, 27.0f, ms);
    if (im == NULL) {
      CHECK(0, "no picture");
      break;
    }
    if (frame > 0 && im->key != last) ++r->changes;
    const int step = (int)((ms * 72 / 6000) % 72); /* the rainbow step this moment falls in */
    if (frame > 0 && step != last_step) ++r->want_changes;
    if (ms < 6000 && !step_seen[step]) {
      step_seen[step] = 1;
      ++r->want_distinct;
    }
    last_step = step;
    last = im->key;
    if (ms < 6000) {
      int known = 0;
      for (int i = 0; i < nseen; ++i) known |= seen[i] == im->key;
      if (!known && nseen < 200) seen[nseen++] = im->key;
    }
    while (mark < kMarks && (int64_t)mark * 500 <= ms) {
      const gk_image* at = gk_cache_get(c, s, GK_FAMILY_PS5, GK_BTN_SOUTH, NULL, 27.0f, (int64_t)mark * 500);
      r->key[mark] = at->key;
      r->sum[mark] = Sum(at);
      ++mark;
    }
    t_us += jitter && (frame & 1) ? frame_us * 3 / 2 : frame_us;
  }
  r->distinct = nseen;
  gk_cache_destroy(c);
}

int main(void) {
  static const int64_t kFrameUs[] = {50000, 200000, 33333, 16667, 6944, 1000};
  static const char* const kNames[] = {"20", "5", "30", "60", "144", "1000"};
  enum { kRates = 6 };
  gk_style s;
  gk_style_default(&s);
  for (int look = 0; look < 2; ++look) {
    s.color = look == 0 ? GK_COLOR_RAINBOW : GK_COLOR_ORIGINAL;
    Run ref, r;
    Play(&s, kFrameUs[0], 0, &ref);
    for (int k = 0; k <= kRates; ++k) {
      Play(&s, k < kRates ? kFrameUs[k] : 9000, k == kRates, &r);
      const char* name = k < kRates ? kNames[k] : "uneven";
      for (int m = 0; m < kMarks; ++m)
        CHECK(r.key[m] == ref.key[m] && r.sum[m] == ref.sum[m], "%s fps, %s: the picture at %d ms differs", name,
              look == 0 ? "rainbow" : "original", m * 500);
      if (look == 0) {
        CHECK(r.distinct == r.want_distinct, "%s fps: %d rainbow steps in 6 s, want %d", name, r.distinct,
              r.want_distinct);
        CHECK(r.changes == r.want_changes, "%s fps: %d changes in 12 s, want %d", name, r.changes, r.want_changes);
        /* Every frame comes at least once per step at 20 fps and up: the whole rainbow, 144 changes in 12 s. */
        if (kFrameUs[k < kRates ? k : 0] <= 50000)
          CHECK(r.distinct == 72 && (r.changes == 143 || r.changes == 144), "%s fps: %d steps, %d changes", name,
                r.distinct, r.changes);
      } else {
        CHECK(r.changes == 0 && r.distinct == 1, "%s fps: a still look changed %d times", name, r.changes);
      }
    }
  }
  printf("glyphkit_test_frame_rate: %s (%d failures)\n", g_fail ? "FAILED" : "passed", g_fail);
  return g_fail ? 1 : 0;
}
