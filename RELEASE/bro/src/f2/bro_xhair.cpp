// [waw-decomp/bro1] 2026-12-07 add23: Big Red One's hooks for the shared crosshair (f2/f2_crosshair_cs2.h, f2::xhair),
// [waw-decomp/bro1] 2026-12-07 used as it is. The storage: player 1's crosshair in bro.toml's crosshair.player1
// [waw-decomp/bro1] 2026-12-07 (BRO_CROSSHAIR), one line of the shared file's own text; empty (the default) is the
// [waw-decomp/bro1] 2026-12-07 shared defaults, the own crosshair off. One view (no split screen here). What the hooks
// [waw-decomp/bro1] 2026-12-07 give: the game's color with its fades, and the spread from the game's own spread ticks
// [waw-decomp/bro1] 2026-12-07 (ngl_present.c, xhair_draw). The pixels come from f2::xhair::Place and Rasterize, as the
// [waw-decomp/bro1] 2026-12-07 shared preview's do, and ngl_present.c draws them as untextured quads.
#include "bro_xhair.h"                                                              // [waw-decomp/bro1] 2026-12-07
#include <algorithm>                                                                // [waw-decomp/bro1] 2026-12-07
#include <array>                                                                    // [waw-decomp/bro1] 2026-12-07
#include <chrono>                                                                   // [waw-decomp/bro1] 2026-12-07
#include <cstdint>                                                                  // [waw-decomp/bro1] 2026-12-07
#include <cstdio>                                                                   // [waw-decomp/bro1] 2026-12-07
#include <vector>                                                                   // [waw-decomp/bro1] 2026-12-07
#include "f2/f2_crosshair_cs2.h"                                                    // [waw-decomp/bro1] 2026-12-07
namespace {                                                                         // [waw-decomp/bro1] 2026-12-07
bool g_bound = false;                                                               // [waw-decomp/bro1] 2026-12-07
// [waw-decomp/bro1] 2026-12-07 The least spread of the last ten seconds, in twenty half-second buckets: the weapon at
// [waw-decomp/bro1] 2026-12-07 rest, which the dynamic styles open and fade from (as the shared window's own drawing
// [waw-decomp/bro1] 2026-12-07 does when a game doesn't say).
struct Rest {                                                                       // [waw-decomp/bro1] 2026-12-07
  std::array<float, 20> least{};                                                    // [waw-decomp/bro1] 2026-12-07
  std::array<int64_t, 20> bucket{};  // [waw-decomp/bro1] 2026-12-07 its half second (+1), 0: unused
};                                                                                  // [waw-decomp/bro1] 2026-12-07
Rest g_rest;                                                                        // [waw-decomp/bro1] 2026-12-07
double Seconds() {                                                                  // [waw-decomp/bro1] 2026-12-07
  using Clock = std::chrono::steady_clock;                                          // [waw-decomp/bro1] 2026-12-07
  static const Clock::time_point start = Clock::now();                              // [waw-decomp/bro1] 2026-12-07
  return std::chrono::duration<double>(Clock::now() - start).count();               // [waw-decomp/bro1] 2026-12-07
}                                                                                   // [waw-decomp/bro1] 2026-12-07
float TrackRest(double now, float spread) {                                         // [waw-decomp/bro1] 2026-12-07
  const int64_t b = int64_t(now * 2.0) + 1;                                         // [waw-decomp/bro1] 2026-12-07
  const size_t at = size_t(b % 20);                                                 // [waw-decomp/bro1] 2026-12-07
  if (g_rest.bucket[at] != b) {                                                     // [waw-decomp/bro1] 2026-12-07
    g_rest.bucket[at] = b;                                                          // [waw-decomp/bro1] 2026-12-07
    g_rest.least[at] = spread;                                                      // [waw-decomp/bro1] 2026-12-07
  } else {                                                                          // [waw-decomp/bro1] 2026-12-07
    g_rest.least[at] = std::min(g_rest.least[at], spread);                          // [waw-decomp/bro1] 2026-12-07
  }                                                                                 // [waw-decomp/bro1] 2026-12-07
  float rest = spread;                                                              // [waw-decomp/bro1] 2026-12-07
  for (size_t i = 0; i < g_rest.least.size(); ++i)                                  // [waw-decomp/bro1] 2026-12-07
    if (g_rest.bucket[i] && b - g_rest.bucket[i] < 20)                              // [waw-decomp/bro1] 2026-12-07
      rest = std::min(rest, g_rest.least[i]);                                       // [waw-decomp/bro1] 2026-12-07
  return rest;                                                                      // [waw-decomp/bro1] 2026-12-07
}                                                                                   // [waw-decomp/bro1] 2026-12-07
void BindOnce() {                                                                   // [waw-decomp/bro1] 2026-12-07
  if (g_bound) return;                                                              // [waw-decomp/bro1] 2026-12-07
  g_bound = true;                                                                   // [waw-decomp/bro1] 2026-12-07
  // [waw-decomp/bro1] 2026-12-07 Player 1 only, and no older settings to follow: the shared defaults (off) until the
  // [waw-decomp/bro1] 2026-12-07 page or the file sets it.
  f2::xhair::Bind({"crosshair.player1", nullptr, nullptr, nullptr}, {});            // [waw-decomp/bro1] 2026-12-07
  f2::xhair::Caps caps;                                                             // [waw-decomp/bro1] 2026-12-07
  caps.players = 1;                                                                 // [waw-decomp/bro1] 2026-12-07
  caps.spread = true;  // [waw-decomp/bro1] 2026-12-07 from the game's spread ticks
  // [waw-decomp/bro1] 2026-12-07 The game's own for now (greyed rows): mounted guns, vehicles and scopes, not told
  // [waw-decomp/bro1] 2026-12-07 apart yet.
  caps.special_later = (1u << f2::xhair::kSpecialTurret) |                          // [waw-decomp/bro1] 2026-12-07
                       (1u << f2::xhair::kSpecialVehicle) |                         // [waw-decomp/bro1] 2026-12-07
                       (1u << f2::xhair::kSpecialScope);                            // [waw-decomp/bro1] 2026-12-07
  f2::xhair::SetCaps(caps);                                                         // [waw-decomp/bro1] 2026-12-07
  std::fprintf(stderr, "[xhair] the own crosshair: %s (crosshair.player1)\n",       // [waw-decomp/bro1] 2026-12-07
               f2::xhair::Enabled(0) ? "on" : "off");                               // [waw-decomp/bro1] 2026-12-07
}                                                                                   // [waw-decomp/bro1] 2026-12-07
}  // [waw-decomp/bro1] 2026-12-07 namespace
extern "C" void bro_xhair_frame(void) {                                             // [waw-decomp/bro1] 2026-12-07
  BindOnce();                                                                       // [waw-decomp/bro1] 2026-12-07
  f2::xhair::Sync();                                                                // [waw-decomp/bro1] 2026-12-07
}                                                                                   // [waw-decomp/bro1] 2026-12-07
extern "C" int bro_xhair_replaces_game(void) {                                      // [waw-decomp/bro1] 2026-12-07
  return f2::xhair::PlanFor(0, f2::xhair::kHipFire).game ? 0 : 1;                   // [waw-decomp/bro1] 2026-12-07
}                                                                                   // [waw-decomp/bro1] 2026-12-07
extern "C" unsigned bro_xhair_runs(const bro_xhair_view* view, bro_xhair_run* runs, // [waw-decomp/bro1] 2026-12-07
                                   unsigned most) {                                 // [waw-decomp/bro1] 2026-12-07
  if (!g_bound || !view || !runs || !most) return 0;                                // [waw-decomp/bro1] 2026-12-07
  if (!f2::xhair::PlanFor(0, f2::xhair::kHipFire).mine) return 0;                   // [waw-decomp/bro1] 2026-12-07
  const double now = Seconds();                                                     // [waw-decomp/bro1] 2026-12-07
  f2::xhair::View v;                                                                // [waw-decomp/bro1] 2026-12-07
  v.cx = view->cx;                                                                  // [waw-decomp/bro1] 2026-12-07
  v.cy = view->cy;                                                                  // [waw-decomp/bro1] 2026-12-07
  v.height = view->height;                                                          // [waw-decomp/bro1] 2026-12-07
  v.width = view->width;                                                            // [waw-decomp/bro1] 2026-12-07
  for (int i = 0; i < 4; ++i) v.rgba[i] = view->rgba[i];                            // [waw-decomp/bro1] 2026-12-07
  v.spread = view->spread;                                                          // [waw-decomp/bro1] 2026-12-07
  v.spread_rest = view->spread > 0.0f ? TrackRest(now, view->spread) : -1.0f;       // [waw-decomp/bro1] 2026-12-07
  v.shot_kick = 0.0f;  // [waw-decomp/bro1] 2026-12-07 the game's shots aren't told: shot feedback stays at rest
  static std::vector<f2::xhair::Run> made;                                          // [waw-decomp/bro1] 2026-12-07
  f2::xhair::Rasterize(f2::xhair::Place(f2::xhair::Player(0), v, now, 0), &made);   // [waw-decomp/bro1] 2026-12-07
  unsigned n = 0;                                                                   // [waw-decomp/bro1] 2026-12-07
  for (const f2::xhair::Run& r : made) {                                            // [waw-decomp/bro1] 2026-12-07
    const uint32_t a = r.color >> 24;                                               // [waw-decomp/bro1] 2026-12-07
    if (!a || r.w <= 0 || r.h <= 0) continue;                                       // [waw-decomp/bro1] 2026-12-07
    if (n == most) {                                                                // [waw-decomp/bro1] 2026-12-07
      static bool told = false;                                                     // [waw-decomp/bro1] 2026-12-07
      if (!told)                                                                    // [waw-decomp/bro1] 2026-12-07
        std::fprintf(stderr, "[xhair] more than %u runs; the rest are left out\n",  // [waw-decomp/bro1] 2026-12-07
                     most);                                                         // [waw-decomp/bro1] 2026-12-07
      told = true;                                                                  // [waw-decomp/bro1] 2026-12-07
      break;                                                                        // [waw-decomp/bro1] 2026-12-07
    }                                                                               // [waw-decomp/bro1] 2026-12-07
    // [waw-decomp/bro1] 2026-12-07 IM_COL32's order (alpha, blue, green, red from the top) to D3DCOLOR's (alpha, red,
    // [waw-decomp/bro1] 2026-12-07 green, blue)
    const uint32_t argb = a << 24 | (r.color & 0xFFu) << 16 | (r.color & 0xFF00u) | // [waw-decomp/bro1] 2026-12-07
                          (r.color >> 16 & 0xFFu);                                  // [waw-decomp/bro1] 2026-12-07
    runs[n++] = bro_xhair_run{r.x, r.y, r.w, r.h, argb};                            // [waw-decomp/bro1] 2026-12-07
  }                                                                                 // [waw-decomp/bro1] 2026-12-07
  return n;                                                                         // [waw-decomp/bro1] 2026-12-07
}                                                                                   // [waw-decomp/bro1] 2026-12-07
extern "C" void bro_xhair_reload(void) {}                                           // [waw-decomp/bro1] 2026-12-07
