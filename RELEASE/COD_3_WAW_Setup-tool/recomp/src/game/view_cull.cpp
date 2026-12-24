// cod3 - [claude-9b] the game's own view check (what it treats as on screen) made as wide as the
// picture: no pop-in at the sides with a large field of view or a wide picture (campaign).
// Owner 2026-10-21 20:57: "there is pop-in when using a large fov value or wide fov aspect ratio";
// "this could be related" to the checkpoint crash. Built 2026-10-23.
//
// Two views exist each frame:
//   - the picture: RE_RenderScene's scene setup 0x82430210 gives the renderer (ngl) the screen's
//     shape (nglSetAspect at 0x82430340: 16:9, or the wider picture through ultrawide.cpp's hook)
//     and the refdef's vertical field of view (fov_y; 0x8212AEC8). So the picture's horizontal
//     field of view is 2 atan(tan(fov_y / 2) x aspect).
//   - the game's own check: 0x82419470 builds its view volume from the refdef's fov_x and fov_y
//     as RE_RenderScene copied them (tr 0x82AAD790: +636 fov_x, +640 fov_y). Whatever it treats
//     as outside isn't drawn.
// When fov_x is smaller than the picture's horizontal field of view (a picture wider than the
// shape fov_x was made for, or a fov_x worked out for another shape), things at the picture's
// sides are left out until they come into the narrower volume: pop-in.
//
// This hook logs both once for every new combination (always) and, with cod3_cull_match_view on,
// widens fov_x to the picture's for the call only (put back after), so the volume matches what is
// drawn. Only views whose fov_x and fov_y differ are touched (the square renders keep theirs).
// Off by default until tested: the volume may also place things on screen (markers, flares).
// [acct2-bro] 2026-11-29 D14 (the 11-28 pop-in audit): on by default. 0x82419470 calls 0x8234BBD8 twice (for
// fov_x and fov_y) and writes only tr +336..+399, its four side planes; the hook puts fov_x back after the call, so
// nothing else sees the wider value. The planes then lie on the picture's own edges (picture_x above is its exact
// width), so what they now keep is what the picture shows and nothing outside it: a marker or flare test that reads
// them agrees with the screen. At 16:9 or narrower picture_x <= fov_x and the call is left as it was (no change).
// Saint-Lo at 1680x720 (21:9, lk1129/lk3, 2 runs each way): the game's fov_x 80.7 against the picture's 96.2 (7.7
// degrees culled each side), widened to 96.2 with this on; 0 errors either way, the same frame times (99th 16.7 ms
// at the 60 cap). Campaign only: multiplayer needs its own hook at 0x82431590.
// [acct2-bro] 2026-11-29 D14 for cod3mp (split screen 2/3/4 players): the same check is 0x82431590 there (177 lines of
// generated code, the twin of 0x82419470: fov_x / fov_y at its tr 0x82C9A040 +636 / +640, its side planes from them
// through 0x8231B808), called by the scene setup 0x824483C0 after its nglSetAspect as in the campaign
// (mp/config/campaign_map.tsv's row; this file is in mp/CMakeLists.txt). The picture's shape is now the one that view
// was given (ultrawide.h's SceneViewAspect, set by that nglSetAspect just before): one player's picture, a half view
// (layouts 3 and 4: two players, or the top one of three) twice as wide, a quarter (5-8) the picture's own; before, the
// window's shape, which was right for the campaign's one view and would have been half of a half view's. A view whose
// shape isn't known yet (none drawn) takes the window's. Only ever wider than the game's fov_x, never narrower, so a
// shape from another view (the setup's other callers) can only keep more, never drop what is on screen. Each view
// shape is logged once (split screen alternates them every frame).

#include <cmath>
#include <cstdint>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

#include "game/guest.h"
#include "game/ultrawide.h"

REXCVAR_DEFINE_BOOL(cod3_cull_match_view, true, "cod3/Display",  // [acct2-bro] 2026-11-29 D14: on
                    "The game's own on-screen check as wide as the picture (no pop-in at the sides "
                    "with a large field of view or a wide picture)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

namespace {

using cod3::guest::ReadF32;
using cod3::guest::WriteF32;

#if defined(COD3_MP)
constexpr uint32_t kTr = 0x82C9A040;  // [acct2-bro] 2026-11-29 cod3mp's (0x82431590: lis -32054, addi -24512)
#else
constexpr uint32_t kTr = 0x82AAD790;        // the renderer's copy of the refdef (RE_RenderScene)
#endif
constexpr uint32_t kTrFovX = kTr + 636;     // float degrees
constexpr uint32_t kTrFovY = kTr + 640;     // float degrees
constexpr double kPi = 3.14159265358979323846;

double PictureFovX(double fov_y, double aspect) {
  return 2.0 * std::atan(std::tan(fov_y * kPi / 360.0) * aspect) * 180.0 / kPi;  // degrees
}

// [acct2-bro] 2026-11-29 the combinations logged: split screen draws two or three view shapes every frame, so "new
// since the last call" would log every frame. The last kLogged kept (the oldest replaced), each logged once while
// kept, and at most kMaxLines lines in all (a zoom's frames each have their own fov).
struct Logged {
  float x, y, aspect;
  bool on;
};
constexpr int kLogged = 16;
constexpr int kMaxLines = 200;
Logged g_logged[kLogged];
int g_logged_count = 0, g_logged_next = 0, g_lines = 0;

bool FirstTime(float x, float y, float aspect, bool on) {
  for (int i = 0; i < g_logged_count; ++i)
    if (g_logged[i].x == x && g_logged[i].y == y && g_logged[i].aspect == aspect && g_logged[i].on == on)
      return false;
  g_logged[g_logged_next] = {x, y, aspect, on};
  g_logged_next = (g_logged_next + 1) % kLogged;
  if (g_logged_count < kLogged) ++g_logged_count;
  return g_lines++ < kMaxLines;
}

}  // namespace

// 0x82419470(): the game's view volume from tr's fov_x / fov_y.
REX_EXTERN(__imp__sub_82419470);
REX_HOOK_RAW(sub_82419470) {
  const float fov_x = ReadF32(base, kTrFovX);
  const float fov_y = ReadF32(base, kTrFovY);
  // [acct2-bro] 2026-11-29 D14: the shape this view was given (else the window's, else 16:9)
  const float shape = cod3::SceneViewAspect();
  const float aspect = shape > 0.0f ? shape : cod3::DisplayAspect() > 0.0f ? cod3::DisplayAspect() : 16.0f / 9.0f;
  const bool screen_view = std::fabs(fov_x - fov_y) > 0.01f && fov_y > 1.0f && fov_y < 179.0f;
  const double picture_x = screen_view ? PictureFovX(fov_y, aspect) : fov_x;
  const bool on = REXCVAR_GET(cod3_cull_match_view);
  if (screen_view && FirstTime(fov_x, fov_y, aspect, on)) {
    REXLOG_INFO("cod3: view check: the game's fov_x {:.1f}, fov_y {:.1f}; the picture ({:.3f}:1) is {:.1f} "
                "wide{}",
                fov_x, fov_y, aspect, picture_x,
                picture_x > fov_x + 0.5 ? (on ? ": widened to it (cod3_cull_match_view)"
                                              : ": things at the sides can pop in (cod3_cull_match_view off)")
                                        : ": they match");
  }
  if (!on || !screen_view || picture_x <= fov_x + 0.01) {
    __imp__sub_82419470(ctx, base);
    return;
  }
  WriteF32(base, kTrFovX, float(picture_x));
  __imp__sub_82419470(ctx, base);
  WriteF32(base, kTrFovX, fov_x);
}
