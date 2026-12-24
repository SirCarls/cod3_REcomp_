// cod3 - [thread2 V11] 2026-12-01 DRAFT. cgame's own view shape and the HUD points it places, per view, 1-4 players.
// Paper: <work>/thread2/helpers/vehicles/fix-v11/README.md (citations, the math, the tests).
//
// The 640x480 virtual screen cgame draws its HUD in covers, per view, one shape: the game's own (refdef width /
// height, x 4/3 with cg_widescreen) while ultrawide.cpp squeezes the HUD into the view's centered 16:9 part
// (HudScale: a picture wider than 16:9 with cod3_ultrawide_hud on), else the shape actually drawn
// (Cod3SceneAspectHook: the picture's, twice it for a cod3mp half view). Two things are fixed here, each with
// its own proof switch (on = the old path):
//
//  A. CG_CalcFov (0x82443A98; cod3mp 0x8245CDC0) leaves refdef fov_x made for the game's shape. cgame turns world
//     directions into HUD offsets with it (0x8243D390: offset = dir / tan(fov_x / 2) x 320; cod3mp 0x82457560 x
//     the refdef's half width). With the squeeze on, that already lands where the world is (README, A); without it
//     (4:3 and 16:10 pictures, cod3_ultrawide_hud off) the offset is off by drawn / game. So fov_x is made for the
//     shape the HUD covers; fov_y, which the picture is built from, is never touched. cod3_debug_cgame_fov_x_game.
//  B. The mounted crosshair's 'T' bars (CG_DrawMountedCrosshair 0x82439530; cod3mp 0x82452C58) are two CG_FillRect
//     calls at the virtual screen's middle, not the view's: in cod3mp split screen they sit at the screen's middle
//     whatever view they belong to. Moved by the view's own middle (its refdef rectangle) minus the screen's.
//     cod3_debug_mounted_bars_screen.
//  (C, HUD points placed through the engine's projection 0x8212DCF8 / 0x821465B8, is left out until a run shows
//  which list they project with: fix-v11/README.md.)
//
// No coordinate of ours: the view's rectangle and screen scale are the game's per local client, the shapes come
// from the refdef, cg_widescreen and ultrawide's picture shape. Main thread (cgame).

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

#include "game/addresses.h"
#include "game/fov.h"  // ViewReference: what the game compares this view's FOV with
#include "game/guest.h"
#include "game/hud_area.h"  // [thread2 hudarea] 2026-12-01 the shape cgame's fov_x is for follows the player's HUD area
#include "game/ultrawide.h"

REXCVAR_DECLARE(bool, cod3_ultrawide_hud);  // game/ultrawide.cpp: the HUD kept 16:9 in a wider picture

REXCVAR_DEFINE_BOOL(cod3_debug_cgame_fov_x_game, false, "cod3",
                    "Test (V11 A): cgame's fov_x stays the game's own shape (the old way), not the shape its HUD "
                    "covers in this view");
REXCVAR_DEFINE_BOOL(cod3_debug_mounted_bars_screen, false, "cod3",
                    "Test (V11 B): the mounted crosshair's bars stay at the screen's middle (the old way), not the "
                    "view's");
REXCVAR_DEFINE_BOOL(cod3_debug_view_shape, false, "cod3",
                    "Log once a second per view: the game's shape, the drawn one, the HUD's, fov_x before/after "
                    "and the mounted crosshair bars' move");

namespace {
namespace g = cod3::guest;

// The game's virtual screen (addresses.h ultrawide: glconfig vidWidth / vidHeight; cg.refdef is in it).
constexpr float kVirtualWidth = 640.0f, kVirtualHeight = 480.0f;
constexpr double kHalfDegreeRadians = 3.14159265358979323846 / 360.0;

#if defined(COD3_MP)
// cod3mp, per local client (stride 0x18E0 from 0x82C7D000; CG_CalcFov 0x8245CDC0 writes them, mp/decomp
// 82450000.c:7749-7750 and 7911-7912; the mounted crosshair 0x82452C58 reads x, y, w, h at :1819-1822).
constexpr uint32_t kActiveLocalClient = 0x82BCBE9C;
constexpr uint32_t kRefdef = 0x82C7E7D0;  // s32 x, y, width, height, then float fov_x, fov_y
constexpr uint32_t kCgStride = 0x18E0;
constexpr uint32_t kWidescreen = 0x82B9F0DC;  // cg_widescreen's integer, as 0x8245CDC0 reads it (:7826)
constexpr uint32_t kScreenScale = 0x82C7A310;  // float x, y scale, stride 0xC88 (CG_FillRect 0x8244C260)
constexpr uint32_t kScreenScaleStride = 0xC88;
#else
// campaign (CG_CalcFov 0x82443A98: decomp/82440000.c:2011-2214; CG_DrawMountedCrosshair 0x82439530).
constexpr uint32_t kActiveLocalClient = cod3::addr::kActiveLocalClient;
constexpr uint32_t kRefdef = 0x82A99EF0;
constexpr uint32_t kCgStride = 0x16D0;
constexpr uint32_t kWidescreen = 0x82A0DEDC;  // vmCvar 0x82A0DED0 (addresses.h ultrawide) + 0xC
constexpr uint32_t kScreenScale = 0x82A98D70;  // CG_FillRect 0x82433810 and 0x82439530: [client x 0x2F] floats
constexpr uint32_t kScreenScaleStride = 0xBC;
#endif
// What CG_CalcFov makes of the zoom (for the log): the controller's look speed, per client in the refdef's block, and
// the models' detail distance, one for the view being drawn.
#if defined(COD3_MP)
constexpr uint32_t kLookSpeed = 0x82C7E870;
constexpr uint32_t kDetailDistance = 0x825D74E8;
#else
constexpr uint32_t kLookSpeed = 0x82A99F90;
constexpr uint32_t kDetailDistance = 0x825CE5F8;
#endif
constexpr uint32_t kRefX = 0, kRefY = 4, kRefW = 8, kRefH = 12, kRefFovX = 16, kRefFovY = 20;

struct View {
  uint32_t client = 0;
  uint32_t refdef = 0;
  float x = 0, y = 0, w = 0, h = 0;
  bool ok = false;
};
View CurrentView(uint8_t* base) {
  View v;
  v.client = g::ReadU32(base, kActiveLocalClient);
  if (v.client >= 4) return v;
  v.refdef = kRefdef + v.client * kCgStride;
  v.x = float(g::ReadS32(base, v.refdef + kRefX));
  v.y = float(g::ReadS32(base, v.refdef + kRefY));
  v.w = float(g::ReadS32(base, v.refdef + kRefW));
  v.h = float(g::ReadS32(base, v.refdef + kRefH));
  v.ok = v.w > 0.0f && v.h > 0.0f;
  return v;
}

// The shape CG_CalcFov makes fov_x for: the refdef's, x 4/3 with cg_widescreen (its "w x 4, h x 3").
double GameShape(uint8_t* base, const View& v) {
  const double shape = double(v.w) / double(v.h);
  return g::ReadU32(base, kWidescreen) != 0 ? shape * 4.0 / 3.0 : shape;
}
// The shape the view is drawn with: Cod3SceneAspectHook's rule (ultrawide.cpp:576-590), the game's whole-screen
// value (16/9 or 4/3) becoming the picture's and a cod3mp half view's (32/9, 8/3) twice it, i.e. game x picture /
// the whole screen's game shape; nothing changes at 16:9.
double DrawnShape(uint8_t* base, const View& v) {
  const double game = GameShape(base, v);
  const float picture = cod3::DisplayAspect();
  if (cod3::IsSixteenByNine(picture)) return game;
  const double whole = g::ReadU32(base, kWidescreen) != 0 ? 16.0 / 9.0 : 4.0 / 3.0;
  return game * double(picture) / whole;
}
// The shape the view's 640x480 HUD space covers: the game's while ultrawide.cpp squeezes the HUD (HudScale's
// condition, minus its "is a 2D list being recorded now", which is true for every HUD draw), else the drawn one.
bool HudSqueezed() {
  const float picture = cod3::DisplayAspect();
  return picture > cod3::kSixteenByNine + cod3::kSameShape && REXCVAR_GET(cod3_ultrawide_hud);
}
// [thread2 hudarea] 2026-12-01 per view, from the player's HUD area (hud_area.h WorldShape): the game's while "16:9"
// squeezes the HUD on a wider picture, else the drawn one (full width and a safe area cover the whole view, so
// cgame's side-edge tests become the picture's; on a narrower picture "16:9" keeps the HUD's shape but not the
// world's width). With cod3_debug_hud_area_old: this draft's first rule (HudSqueezed).
double HudShape(uint8_t* base, const View& v) {
  return cod3::hud_area::WorldShape(v.client, GameShape(base, v), DrawnShape(base, v), HudSqueezed());
}

double FovXFor(double fov_y, double shape) {
  return std::atan(std::tan(fov_y * kHalfDegreeRadians) * shape) / kHalfDegreeRadians;  // degrees
}

// Once a second per view (cod3_debug_view_shape).
constexpr uint32_t kLogShape = 0, kLogMountedBar = 1, kLogZoom = 2, kLogKinds = 3;
bool LogNow(uint32_t client, uint32_t what) {
  if (!REXCVAR_GET(cod3_debug_view_shape) || client >= 4 || what >= kLogKinds) return false;
  static std::chrono::steady_clock::time_point next[kLogKinds][4];
  const auto now = std::chrono::steady_clock::now();
  if (now < next[what][client]) return false;
  next[what][client] = now + std::chrono::seconds(1);
  return true;
}

// --- B: set while the game's own caller runs (main thread, not re-entrant) ----------------------------
thread_local bool t_in_mounted_crosshair = false;

}  // namespace

// ---------------------------------------------------------------------------------------------------------------
// A. CG_CalcFov: fov_x for the shape the HUD covers (fov_y untouched).
// ---------------------------------------------------------------------------------------------------------------
#if defined(COD3_MP)
#define COD3_CG_CALC_FOV sub_8245CDC0
#define COD3_CG_CALC_FOV_IMP __imp__sub_8245CDC0
#else
#define COD3_CG_CALC_FOV CG_CalcFov
#define COD3_CG_CALC_FOV_IMP __imp__CG_CalcFov
#endif
REX_EXTERN(COD3_CG_CALC_FOV_IMP);
REX_HOOK_RAW(COD3_CG_CALC_FOV) {
  {
    cod3::fov::ViewReference reference(base);  // 2026-12-23: this view's own un-zoomed FOV while the game compares
    COD3_CG_CALC_FOV_IMP(ctx, base);
  }
  const View v = CurrentView(base);
  if (!v.ok) return;
  if (LogNow(v.client, kLogZoom))
    REXLOG_INFO("cod3: view zoom: view {} fov_x {:.2f} fov_y {:.2f}, look speed {:.3f}, model detail distance {:.3f}",
                v.client, g::ReadF32(base, v.refdef + kRefFovX), g::ReadF32(base, v.refdef + kRefFovY),
                g::ReadF32(base, kLookSpeed + v.client * kCgStride), g::ReadF32(base, kDetailDistance));
  if (REXCVAR_GET(cod3_debug_cgame_fov_x_game)) return;
  const float fov_x = g::ReadF32(base, v.refdef + kRefFovX), fov_y = g::ReadF32(base, v.refdef + kRefFovY);
  if (!(fov_y > 1.0f && fov_y < 179.0f) || !std::isfinite(fov_x)) return;
  const double game = GameShape(base, v), hud = HudShape(base, v);
  if (std::fabs(hud - game) < 1e-4) return;  // 16:9, or the squeeze on: the game's fov_x is already right
  // The game adds a wobble to fov_x (and takes it from fov_y) while 0x82441C90 / 0x8245B4A0 says so (a sine of the
  // level time); keep what it added: the game's fov_x less the one its fov_y gives for its own shape.
  const double wobble = double(fov_x) - FovXFor(fov_y, game);
  const double wanted = FovXFor(fov_y, hud) + wobble;
  if (!(wanted > 1.0 && wanted < 179.0)) return;
  g::WriteF32(base, v.refdef + kRefFovX, float(wanted));
  if (LogNow(v.client, kLogShape))
    REXLOG_INFO("cod3: view shape: view {} game {:.3f} drawn {:.3f} HUD {:.3f}{}; fov_y {:.2f}, fov_x {:.2f} -> "
                "{:.2f}",
                v.client, game, DrawnShape(base, v), hud, HudSqueezed() ? " (HUD kept 16:9)" : "", fov_y, fov_x,
                wanted);
}
#undef COD3_CG_CALC_FOV
#undef COD3_CG_CALC_FOV_IMP

// ---------------------------------------------------------------------------------------------------------------
// B. The mounted crosshair's bars at the view's middle.
// ---------------------------------------------------------------------------------------------------------------
#if defined(COD3_MP)
#define COD3_MOUNTED sub_82452C58
#define COD3_MOUNTED_IMP __imp__sub_82452C58
#define COD3_FILL_RECT sub_8244C260
#define COD3_FILL_RECT_IMP __imp__sub_8244C260
#else
#define COD3_MOUNTED CG_DrawMountedCrosshair
#define COD3_MOUNTED_IMP __imp__CG_DrawMountedCrosshair
#define COD3_FILL_RECT CG_FillRect
#define COD3_FILL_RECT_IMP __imp__CG_FillRect
#endif
REX_EXTERN(COD3_MOUNTED_IMP);
REX_HOOK_RAW(COD3_MOUNTED) {
  t_in_mounted_crosshair = true;
  COD3_MOUNTED_IMP(ctx, base);
  t_in_mounted_crosshair = false;
}

// CG_FillRect(f1 x, f2 y, f3 w, f4 h, ...): drawn at x, y times the client's screen scale. Inside the mounted
// crosshair only its 'T' bars come here (0x82439530 / 0x82452C58 call it nowhere else).
REX_EXTERN(COD3_FILL_RECT_IMP);
REX_HOOK_RAW(COD3_FILL_RECT) {
  if (!t_in_mounted_crosshair || REXCVAR_GET(cod3_debug_mounted_bars_screen)) {
    COD3_FILL_RECT_IMP(ctx, base);
    return;
  }
  const View v = CurrentView(base);
  const uint32_t scale_at = kScreenScale + v.client * kScreenScaleStride;
  const float sx = v.ok ? g::ReadF32(base, scale_at) : 0.0f, sy = v.ok ? g::ReadF32(base, scale_at + 4) : 0.0f;
  if (!(sx > 0.0f && sy > 0.0f)) {
    COD3_FILL_RECT_IMP(ctx, base);
    return;
  }
  // The view's middle in the units CG_FillRect is given (drawn = given x scale; the refdef is in drawn units, as
  // the crosshair's own picture path places it), less the screen's middle the game wrote the bars around.
  const double dx = (v.x + 0.5 * v.w) / sx - 0.5 * kVirtualWidth;
  const double dy = (v.y + 0.5 * v.h) / sy - 0.5 * kVirtualHeight;
  const double x0 = ctx.f1.f64, y0 = ctx.f2.f64;
  ctx.f1.f64 = x0 + dx;
  ctx.f2.f64 = y0 + dy;
  if ((dx != 0.0 || dy != 0.0) && LogNow(v.client, kLogMountedBar))
    REXLOG_INFO("cod3: view shape: view {} mounted crosshair bar {:.1f},{:.1f} -> {:.1f},{:.1f} (view {} {} {}x{})",
                v.client, x0, y0, ctx.f1.f64, ctx.f2.f64, v.x, v.y, v.w, v.h);
  COD3_FILL_RECT_IMP(ctx, base);
}
#undef COD3_MOUNTED
#undef COD3_MOUNTED_IMP
#undef COD3_FILL_RECT
#undef COD3_FILL_RECT_IMP
