// cod3 - [thread2 hudarea] 2026-12-01 DRAFT. The HUD area (see hud_area.h; paper: helpers/hudarea/README.md).

#include "game/hud_area.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <unordered_set>

#include <rex/cvar.h>
#include <rex/logging.h>

#include "game/protected_dvars.h"  // SaveSettings: the safe area's migration is saved at once
#include "game/ultrawide.h"

REXCVAR_DECLARE(bool, cod3_ultrawide_hud);  // game/ultrawide.cpp: off = the HUD stretched across, for comparison
#if defined(COD3_MP)
REXCVAR_DECLARE(int32_t, cod3_hud_safe_area);  // game/ultrawide.cpp: the split HUD's spread (retired: see below)
#endif

REXCVAR_DEFINE_STRING(cod3_hud_area, "16:9", "cod3/Display",
                      "Where the HUD sits in your view: 16:9 (the game's own, in the middle of the view; on a wider "
                      "picture the sides are free, on a narrower one the 16:9 HUD letterboxed), full (full width: each HUD item at its own edge or corner of the "
                      "view, as far in as the game puts it at 16:9), or a safe area in percent of the view, 50 to 95 "
                      "(e.g. 90%: every item 5 percent in from the view's edges). Items keep their size and shape. "
                      "Split screen: player 1's, and players 2 to 4's unless they have their own. Applies at once "
                      "(game/hud_area.h)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// Players 2-4: cod3mp's split screen. Defined in the campaign too (it has one player and never reads them), so the
// shared cod3.toml keeps what the setup tool or cod3mp wrote there when the campaign saves it.
#define COD3_HUD_AREA_PLAYER(n)                                                                                 \
  REXCVAR_DEFINE_STRING(cod3_hud_area_p##n, "", "cod3/Display",                                                 \
                        "Split screen: player " #n "'s own HUD area (16:9, full or a percent, as cod3_hud_area); " \
                        "empty = player 1's")                                                                   \
      .lifecycle(rex::cvar::Lifecycle::kHotReload)
COD3_HUD_AREA_PLAYER(2);
COD3_HUD_AREA_PLAYER(3);
COD3_HUD_AREA_PLAYER(4);
#undef COD3_HUD_AREA_PLAYER
// [rexglue-native thread2] 2026-12-07 widescreen audit (helpers/widescreen/WSAUDIT.md section 2; owner 2026-12-07:
// "native rendering only"): the game's cg_widescreen is not written unless this is on. The flag changes CG_CalcFov's
// fov_x (decomp/82440000.c:2125), and fov_x is the world's cull (R_SetupFrustum 0x82426858 -> the cell and portal walk
// 0x8242E168), which decides what the game submits and so the drawn bit animated models' detail and the AI read
// (DRAWDIST.md). Off: every shape keeps the game's 16:9 layout and fov_x, fitted on the picture by the 2D map only.
REXCVAR_DEFINE_BOOL(cod3_console_4x3_layout, false, "cod3/Display",
                    "Below about 3:2 (4:3), lay the HUD and menus out the way the console did on a 4:3 TV (the game's "
                    "cg_widescreen 0). This also narrows the game's own view check to the 4:3 picture, as on the "
                    "console, so what the game treats as drawn differs from a 16:9 picture. Off: the 16:9 layout, "
                    "letterboxed into the picture, nothing stretched")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_debug_hud_area_old, false, "cod3",
                    "Test (proof switch): place the HUD the way it was before cod3_hud_area (the 16:9 squeeze on a "
                    "wider picture only, HUD pieces at the screen's edge stretched to it, no change on a narrower "
                    "picture), for A/B shots")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_BOOL(cod3_debug_hud_area, false, "cod3",
                    "Log each view's HUD area when it changes (the view, the picture's shape, the choice, where the "
                    "HUD's box came in and where it goes, the items' scale) and each distinct HUD item's edge once "
                    "(at most 400 lines)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [thread2 hudarea] coordinator 2026-12-01 decision 4: test option for runs H3 / H6.
REXCVAR_DEFINE_BOOL(cod3_debug_hud_area_scores_menu, false, "cod3",
                    "Test (runs H3 / H6): while a split-screen player's scoreboard is up, that view's 2D is placed as "
                    "a menu (16:9 in the middle) instead of item by item")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
// [thread2 hudarea] coordinator 2026-12-01 decision 2: cod3_hud_safe_area is retired after run H6. On (from then on),
// a saved cod3_hud_safe_area N (50-93) becomes cod3_hud_area "N%" once at start, if cod3_hud_area is still the
// default, and cod3_hud_safe_area goes back to 0. Note: the old setting moved only split-screen views; as a HUD area
// it moves the one-player HUD too.
REXCVAR_DEFINE_BOOL(cod3_hud_area_migrate_safe_area, false, "cod3",
                    "Advanced (set on once run H6 passes): turn a saved split-screen HUD safe area (cod3_hud_safe_area) "
                    "into the HUD area's percent at start");

namespace cod3::hud_area {
namespace {

// The game's virtual screen until the game's own whole-screen view has been seen: cgame's glconfig vidWidth /
// vidHeight, the size cg.refdef has for one player (addresses.h "Picture shape"; CG_CalcFov 0x82443A98 derives fov_y
// from it). Only a starting value: VirtualScreen() returns what the game draws.
constexpr float kGameVirtualWidth = 640.0f, kGameVirtualHeight = 480.0f;
// The game's one-player HUD share, from its split-screen placement leafs (cod3mp, mp/decomp/82440000.c): x
// 0x8244A7C8 squeezes a quarter's HUD by 0.421875 = 1/2 x 0.84375 (:6406), y 0x8244A710 by 0.41666666 = 1/2 x
// 0.8333 (:6363-6394); their inverses 0x8244A8B0 (2.37037 = 1 / 0.421875) and 0x8244A660 (2.4 = 1 / 0.41666666).
// The halves are the view's; the shares are the game's one-player layout box (x 50-590, y 40-440 of 640x480).
constexpr float kGameHalfShareX = 0.421875f, kGameHalfShareY = 0.41666666f;

std::atomic<float> g_virtual_w{kGameVirtualWidth}, g_virtual_h{kGameVirtualHeight};

// The choice each player has this frame (RefreshChoices), packed: mode | percent << 8 | own << 16.
std::atomic<uint32_t> g_frame_choice[kPlayers] = {};
std::atomic<bool> g_refreshed{false};

std::atomic<bool> g_game_widescreen{true};

void MigrateLegacySafeArea();  // below

// The setting's text (empty when this program doesn't have it: the campaign's players 2-4).
std::string SettingText(int player) {
  const char* name = SettingName(player);
  if (!name || !rex::cvar::GetFlagInfo(name)) return {};
  return rex::cvar::GetFlagByName(name);
}

uint32_t Pack(const Choice& c, bool own) {
  return uint32_t(c.mode) | (uint32_t(std::clamp(c.percent, 0, 255)) << 8) | (own ? 1u << 16 : 0u);
}
Choice Unpack(uint32_t v) {
  Choice c;
  c.mode = Mode(v & 0xFF);
  c.percent = int((v >> 8) & 0xFF);
  return c;
}

// Player 0-3's choice from the settings now, and whether it is their own (players 2-4).
Choice ReadChoice(int player, bool* own) {
  Choice first;
  if (!ParseChoice(SettingText(0), &first)) first = Choice{};
  *own = false;
  if (player <= 0 || player >= kPlayers) return first;
  Choice c;
  if (!ParseChoice(SettingText(player), &c)) return first;
  *own = true;
  return c;
}

// The choice the 2D hooks use this frame.
Choice FrameChoice(int player) {
  if (!g_refreshed.load(std::memory_order_acquire)) RefreshChoices();
  return Unpack(g_frame_choice[std::clamp(player, 0, kPlayers - 1)].load(std::memory_order_relaxed));
}

thread_local int t_world_depth = 0;

bool SameRect(const Rect& a, const Rect& b) {
  constexpr float kSame = 1e-3f;
  return std::fabs(a.x0 - b.x0) < kSame && std::fabs(a.x1 - b.x1) < kSame && std::fabs(a.y0 - b.y0) < kSame &&
         std::fabs(a.y1 - b.y1) < kSame;
}

Rect Inset(const Rect& r, float margin_x, float margin_y) {
  return Rect{r.x0 + margin_x * r.w(), r.y0 + margin_y * r.h(), r.x1 - margin_x * r.w(), r.y1 - margin_y * r.h()};
}

// The rect `r` scaled by sx, sy about its middle.
Rect ScaledAboutMiddle(const Rect& r, float sx, float sy) {
  const float hw = 0.5f * r.w() * sx, hh = 0.5f * r.h() * sy;
  return Rect{r.cx() - hw, r.cy() - hh, r.cx() + hw, r.cy() + hh};
}

}  // namespace

const char* SettingName(int player) {
  static constexpr const char* kNames[kPlayers] = {"cod3_hud_area", "cod3_hud_area_p2", "cod3_hud_area_p3",
                                                   "cod3_hud_area_p4"};
  return player >= 0 && player < kPlayers ? kNames[player] : nullptr;
}

// --- the choice ---------------------------------------------------------------------------------------------------

bool ParseChoice(const std::string& text, Choice* out) {
  std::string t;
  for (char ch : text)
    if (!std::isspace(uint8_t(ch))) t.push_back(char(std::tolower(uint8_t(ch))));
  if (t.empty()) return false;
  if (t == "16:9" || t == "169" || t == "center169" || t == "16x9") {
    *out = Choice{Mode::kSixteenByNine, 0};
    return true;
  }
  if (t == "full" || t == "fullwidth" || t == "full_width") {
    *out = Choice{Mode::kFullWidth, 0};
    return true;
  }
  if (t.back() == '%') t.pop_back();
  char* end = nullptr;
  const long percent = std::strtol(t.c_str(), &end, 10);
  if (t.empty() || !end || *end != '\0') return false;
  *out = Choice{Mode::kCustom, int(std::clamp<long>(percent, kMinPercent, kMaxPercent))};
  return true;
}

std::string ChoiceSetting(const Choice& c) {
  switch (c.mode) {
    case Mode::kSixteenByNine: return "16:9";
    case Mode::kFullWidth: return "full";
    case Mode::kCustom: return std::to_string(std::clamp(c.percent, kMinPercent, kMaxPercent)) + "%";
  }
  return "16:9";
}

std::string ChoiceName(const Choice& c) {
  switch (c.mode) {
    case Mode::kSixteenByNine: return "16:9 centered (the game's own)";
    case Mode::kFullWidth: return "Full width";
    case Mode::kCustom: return "Safe area " + std::to_string(std::clamp(c.percent, kMinPercent, kMaxPercent)) + "%";
  }
  return {};
}

Choice PlayerChoice(int player) {
  bool own = false;
  return ReadChoice(player, &own);
}

bool PlayerHasOwn(int player) {
  bool own = false;
  ReadChoice(player, &own);
  return own;
}

bool SetPlayerChoice(int player, const Choice& c, bool own) {
  const char* name = SettingName(player);
  if (!name || !rex::cvar::GetFlagInfo(name)) return false;
  const std::string text = (player > 0 && !own) ? std::string() : ChoiceSetting(c);
  if (rex::cvar::GetFlagByName(name) == text) return false;
  return rex::cvar::SetFlagByName(name, text);
}

void RefreshChoices() {
  static bool migrated = false;  // the game's main thread
  if (!migrated) {
    migrated = true;
    MigrateLegacySafeArea();
  }
  for (int p = 0; p < kPlayers; ++p) {
    bool own = false;
    const Choice c = ReadChoice(p, &own);
    g_frame_choice[p].store(Pack(c, own), std::memory_order_relaxed);
  }
  g_refreshed.store(true, std::memory_order_release);
}

namespace {
void MigrateLegacySafeArea() {
#if defined(COD3_MP)
  if (!REXCVAR_GET(cod3_hud_area_migrate_safe_area)) return;
  const int32_t old = REXCVAR_GET(cod3_hud_safe_area);
  if (old <= 0) return;
  const std::string now = rex::cvar::GetFlagByName("cod3_hud_area");
  Choice c;
  const bool at_default = !ParseChoice(now, &c) || c == Choice{};
  if (at_default) SetPlayerChoice(0, Choice{Mode::kCustom, std::clamp<int>(old, kMinPercent, kMaxPercent)});
  rex::cvar::SetFlagByName("cod3_hud_safe_area", "0");
  cod3::protected_dvars::SaveSettings();
  REXLOG_INFO("cod3: HUD area: cod3_hud_safe_area {} retired: {} (it moved only split-screen views; the HUD area "
              "moves one player's HUD too)",
              old, at_default ? "cod3_hud_area is now " + ChoiceSetting(PlayerChoice(0)) : "cod3_hud_area " + now + " kept");
#endif
}
}  // namespace

// --- the game's own shape -----------------------------------------------------------------------------------------

bool WantGameWidescreen(float picture_aspect) {
  if (OldPath() || !REXCVAR_GET(cod3_console_4x3_layout) || !(picture_aspect > 0.0f)) return true;
  // The layout that leaves fewer empty pixels with nothing stretched (coordinator round 3): laid in as large as it
  // fits, the 4:3 layout leaves 1 - (4/3)/P of the picture empty, the 16:9 one 1 - P/(16/9); equal where
  // P^2 = (4/3)(16/9) = 64/27 (P = 1.5396, the geometric middle). 4:3 and 3:2 below, 16:10 and up above
  // (README, check_math.py).
  constexpr float kSwitchSquared = (4.0f / 3.0f) * (16.0f / 9.0f);
  return picture_aspect * picture_aspect >= kSwitchSquared;
}
void NoteGameWidescreen(bool on) { g_game_widescreen.store(on, std::memory_order_relaxed); }
bool GameWidescreen() { return g_game_widescreen.load(std::memory_order_relaxed); }
float GameWholeShape() { return GameWidescreen() ? kSixteenByNine : 4.0f / 3.0f; }

void MenuFit(float picture_aspect, float* sx, float* sy) {
  *sx = 1.0f;
  *sy = 1.0f;
  if (!(picture_aspect > 0.0f) || !std::isfinite(picture_aspect) || !REXCVAR_GET(cod3_ultrawide_hud)) return;
  if (OldPath()) {
    if (picture_aspect > kSixteenByNine + kSameShape) *sx = kSixteenByNine / picture_aspect;
    return;
  }
  const float game = GameWholeShape();
  if (std::fabs(picture_aspect - game) < kSameShape) return;
  if (picture_aspect > game)
    *sx = game / picture_aspect;
  else
    *sy = picture_aspect / game;
}

// --- geometry -----------------------------------------------------------------------------------------------------

Size VirtualScreen() {
  return Size{g_virtual_w.load(std::memory_order_relaxed), g_virtual_h.load(std::memory_order_relaxed)};
}

void NoteWholeView(float w, float h) {
  // A whole-screen view's size seen the same many frames running (a refdef changing for a frame, a zoom or a
  // half-made layout, is not taken).
  constexpr int kFramesToTrust = 30;
  static float seen_w = 0.0f, seen_h = 0.0f;
  static int frames = 0;
  if (!(w >= 64.0f && h >= 64.0f && w <= 8192.0f && h <= 8192.0f)) return;
  if (w != seen_w || h != seen_h) {
    seen_w = w;
    seen_h = h;
    frames = 0;
    return;
  }
  if (++frames != kFramesToTrust) return;
  const Size was = VirtualScreen();
  if (was.w == w && was.h == h) return;
  g_virtual_w.store(w, std::memory_order_relaxed);
  g_virtual_h.store(h, std::memory_order_relaxed);
  REXLOG_INFO("cod3: HUD area: the game's virtual screen is {:.0f}x{:.0f} (was {:.0f}x{:.0f})", w, h, was.w, was.h);
}

float GameShareX() { return 2.0f * kGameHalfShareX; }
float GameShareY() { return 2.0f * kGameHalfShareY; }

Rect LayoutRect(uint32_t layout) {
  const Size s = VirtualScreen();
  const float mx = 0.5f * s.w, my = 0.5f * s.h;
  Rect r{0.0f, 0.0f, s.w, s.h};
  switch (layout) {
    case 3: r.y1 = my; break;                  // the top half
    case 4: r.y0 = my; break;                  // the bottom half
    case 5: r.x1 = mx, r.y1 = my; break;       // top left
    case 6: r.x0 = mx, r.y1 = my; break;       // top right
    case 7: r.x1 = mx, r.y0 = my; break;       // bottom left
    case 8: r.x0 = mx, r.y0 = my; break;       // bottom right
    default: break;                            // 0: the whole screen
  }
  return r;
}

Anchor AnchorOf(float lo, float hi, float box0, float box1) {
  const float width = box1 - box0;
  if (!(width > 0.0f) || !std::isfinite(lo) || !std::isfinite(hi)) return Anchor::kMiddle;
  const float before = lo - box0, after = box1 - hi;
  if (std::fabs(before - after) <= width / 3.0f) return Anchor::kMiddle;
  return before < after ? Anchor::kStart : Anchor::kEnd;
}

float Area::MapX(float x, Anchor a) const {
  if (identity) return x;
  // "16:9": one map for the whole view at every shape (the game's own look; the same as each item by its edge there).
  // [rexglue-native thread2] 2026-12-07 narrower too: the 16:9 box letterboxed (AreaFor), the mirror of the wider
  // squeeze.
  if (choice.mode == Mode::kSixteenByNine) a = Anchor::kMiddle;
  switch (a) {
    case Anchor::kStart: return box.x0 + (x - in_box.x0) * size_x;
    case Anchor::kEnd: return box.x1 + (x - in_box.x1) * size_x;
    case Anchor::kMiddle: break;
  }
  return view.cx() + (x - view.cx()) * size_x;
}

float Area::MapY(float y, Anchor a) const {
  if (identity) return y;
  if (choice.mode == Mode::kSixteenByNine) a = Anchor::kMiddle;  // [rexglue-native thread2] 2026-12-07 as MapX
  switch (a) {
    case Anchor::kStart: return box.y0 + (y - in_box.y0) * size_y;
    case Anchor::kEnd: return box.y1 + (y - in_box.y1) * size_y;
    case Anchor::kMiddle: break;
  }
  return view.cy() + (y - view.cy()) * size_y;
}

float Area::MapWorldX(float x, float mid) const {
  if (identity) return x;
  return view.cx() + (mid - view.cx()) * world_x + (x - mid) * size_x;
}

float Area::MapWorldY(float y, float mid) const {
  if (identity) return y;
  return mid + (y - mid) * size_y;  // the world's up and down is the game's at every shape (Hor+)
}

Area AreaFor(const Rect& view, int player, float picture_aspect, float in_share_x, float in_share_y) {
  Area a;
  a.player = std::clamp(player, 0, kPlayers - 1);
  a.choice = FrameChoice(a.player);
  a.view = view;
  if (!view.valid() || !(picture_aspect > 0.0f) || !std::isfinite(picture_aspect)) return a;
  // The picture's shape against the shape the game lays the screen out for (16:9, or 4:3 with cg_widescreen 0:
  // GameWholeShape). The same for every view: a quarter is drawn with the picture's shape, a cod3mp half with twice
  // it against the game's 32:9 or 8:3 (ultrawide.cpp Cod3SceneAspectHook).
  const float game = GameWholeShape();
  const float r = std::fabs(picture_aspect - game) < kSameShape ? 1.0f : picture_aspect / game;
  a.shape_ratio = r;
  // Items keep their shape at every shape (coordinator round 3: nothing stretched or squashed): horizontally 1/r of
  // the virtual screen's units, vertically 1. Wider than the layout (r > 1): x squeezed; narrower (16:10 with the
  // 16:9 layout, r = 0.9): x widened back to the layout's own, items at their edges of the view (the anchors below),
  // unscaled. A 4:3 picture gets the game's own 4:3 layout (r = 1).
  a.size_x = 1.0f / r;
  a.size_y = 1.0f;
  // [rexglue-native thread2] 2026-12-07 a point cgame places on the world (a name tag, a marker) is placed with the
  // game's own fov_x, made for the layout's shape G (cgame_view_shape.cpp no longer changes it: WorldShape). On a
  // picture of shape A its offset from the view's middle is off by tan(fov_x_drawn / 2) / tan(fov_x_game / 2) =
  // (A tan(V/2)) / (G tan(V/2)) = r, the vertical angle V being the game's at every shape (Hor+): so it goes 1 / r as far
  // from the middle, in every HUD area (WSAUDIT.md section 2, check: wscheck.py).
  const float world_x = 1.0f / r;
  const float in_mx = 0.5f * (1.0f - std::clamp(in_share_x, 0.05f, 1.0f));
  const float in_my = 0.5f * (1.0f - std::clamp(in_share_y, 0.05f, 1.0f));
  a.in_box = Inset(view, in_mx, in_my);
  switch (a.choice.mode) {
    case Mode::kSixteenByNine:
      // Wider: the largest rectangle of the layout's shape in the view's middle, world points squeezed with it
      // (cgame's fov_x stays the game's: WorldShape). Narrower: the layout's box can't fit at full height
      // unsquashed, so each item keeps its edge of the view (the game's margins as shares of it), as full width.
      // Narrower: [rexglue-native thread2] 2026-12-07 the mirror of the wider squeeze (WSAUDIT.md section 2): the 16:9
      // box at the picture's full width, its height r of the view's, in the middle (letterboxed): x as the game draws
      // it, y scaled by r about the view's middle, so every item keeps its shape (the game draws it r as wide as its
      // shape on the picture, the map makes it r as tall) and everything the 16:9 layout shows fits. Before: items at
      // their own edges, r^-1 wider, which pushed a centered item wider than r x the view past the picture's sides.
      if (r < 1.0f) {
        a.size_x = 1.0f;
        a.size_y = r;
      }
      a.box = ScaledAboutMiddle(a.in_box, a.size_x, a.size_y);
      a.world_x = world_x;
      break;
    case Mode::kFullWidth:
      a.box = a.in_box;  // the same margins, as shares of the real view
      a.world_x = world_x;  // [rexglue-native thread2] 2026-12-07 (was 1: cgame's fov_x was changed to the drawn shape)
      break;
    case Mode::kCustom: {
      const float m = 0.5f * (1.0f - float(std::clamp(a.choice.percent, kMinPercent, kMaxPercent)) / 100.0f);
      a.box = Inset(view, m, m);
      a.world_x = world_x;  // [rexglue-native thread2] 2026-12-07 as kFullWidth
      break;
    }
  }
  a.identity = r == 1.0f && SameRect(a.box, a.in_box) && a.size_x == 1.0f && a.size_y == 1.0f && a.world_x == 1.0f;
  return a;
}

bool OldPath() { return REXCVAR_GET(cod3_debug_hud_area_old); }
bool ScoresAsMenu() { return REXCVAR_GET(cod3_debug_hud_area_scores_menu); }
bool Debug() { return REXCVAR_GET(cod3_debug_hud_area); }

void LogArea(const char* where, const Area& a) {
  if (!Debug()) return;
  static std::mutex mutex;
  static Area last[kPlayers];
  static bool have[kPlayers] = {};
  static int lines = 0;
  std::lock_guard<std::mutex> lock(mutex);
  const int p = std::clamp(a.player, 0, kPlayers - 1);
  if (have[p] && last[p].choice == a.choice && SameRect(last[p].view, a.view) && SameRect(last[p].box, a.box) &&
      SameRect(last[p].in_box, a.in_box) && last[p].size_x == a.size_x && last[p].size_y == a.size_y)
    return;
  have[p] = true;
  last[p] = a;
  if (++lines > 200) return;
  const Size s = VirtualScreen();
  REXLOG_INFO("cod3: HUD area: {} player {} {} ({}): view {:.1f},{:.1f}-{:.1f},{:.1f} of {:.0f}x{:.0f}, shape x{:.4f} "
              "of 16:9; box in {:.1f},{:.1f}-{:.1f},{:.1f} -> {:.1f},{:.1f}-{:.1f},{:.1f}; items x{:.4f} y{:.4f}; "
              "world points x{:.4f}",
              where, p + 1, ChoiceSetting(a.choice), a.identity ? "as the game" : "mapped", a.view.x0, a.view.y0,
              a.view.x1, a.view.y1, s.w, s.h, a.shape_ratio, a.in_box.x0, a.in_box.y0, a.in_box.x1, a.in_box.y1,
              a.box.x0, a.box.y0, a.box.x1, a.box.y1, a.size_x, a.size_y, a.world_x);
}

void LogItem(const Area& a, char kind, float lo, float hi, float top, float bottom, Anchor ax, Anchor ay, float new_lo,
             float new_hi) {
  if (!Debug()) return;
  static std::mutex mutex;
  static std::unordered_set<uint64_t> seen;
  const auto q = [](float f) { return uint64_t(uint32_t(int32_t(std::lround(f * 2.0f))) & 0x3FFF); };
  const uint64_t key = (uint64_t(uint8_t(kind)) << 56) ^ (uint64_t(a.player & 3) << 54) ^
                       (uint64_t(a.choice.mode) << 52) ^ (q(lo) << 38) ^ (q(hi) << 24) ^ (q(top) << 10) ^ q(bottom);
  std::lock_guard<std::mutex> lock(mutex);
  if (seen.size() >= 400 || !seen.insert(key).second) return;
  static constexpr const char* kAnchor[3] = {"start", "middle", "end"};
  REXLOG_INFO("cod3: HUD area: player {} {} {} x {:.1f}..{:.1f} y {:.1f}..{:.1f}: x {} y {} -> x {:.1f}..{:.1f}",
              a.player + 1, ChoiceSetting(a.choice), kind == 'q' ? "quad" : kind == 's' ? "text" : "world", lo, hi,
              top, bottom, kAnchor[int(ax)], kAnchor[int(ay)], new_lo, new_hi);
}

double WorldShape(uint32_t client, double game_shape, double drawn_shape, bool squeezed_old) {
  if (OldPath()) return squeezed_old ? game_shape : drawn_shape;
  // [rexglue-native thread2] 2026-12-07 (owner: "native rendering only"; WSAUDIT.md section 1): cgame's fov_x stays
  // the game's in every HUD area and at every shape. The refdef's fov_x goes on to RE_RenderScene and is the world's
  // cull (R_SetupFrustum 0x82426858, cod3mp 0x8243DFC8; the cell and portal walk 0x8242E168), whose result clears the
  // drawn bit animated models' detail and the AI read (DRAWDIST.md): a wider or narrower one changed gameplay. The
  // world points it placed are moved on the picture instead (Area::world_x = 1 / r).
  (void)client, (void)drawn_shape;
  return game_shape;
}

void PictureHudRect(float px, float py, float pw, float ph, float picture_aspect, float* x, float* y, float* w,
                    float* h) {
  *x = px, *y = py, *w = pw, *h = ph;
  if (!(pw >= 1.0f && ph >= 1.0f) || !(picture_aspect > 0.0f)) return;
  const bool wide = picture_aspect > kSixteenByNine + kSameShape;
  if (OldPath() || !REXCVAR_GET(cod3_ultrawide_hud)) {
    if (wide && REXCVAR_GET(cod3_ultrawide_hud)) {  // the old way: the 16:9 share of the picture's width
      *w = std::floor(pw * kSixteenByNine / picture_aspect);
      *x = px + std::floor((pw - *w) * 0.5f);
    }
    return;
  }
  const Choice c = PlayerChoice(0);
  const float game = GameWholeShape();
  const float r = std::fabs(picture_aspect - game) < kSameShape ? 1.0f : picture_aspect / game;
  float fw = pw, fh = ph;  // the HUD frame's size on the picture
  switch (c.mode) {
    case Mode::kSixteenByNine:
      fw = r > 1.0f ? pw / r : pw;  // narrower: the whole picture, as AreaFor
      break;
    case Mode::kFullWidth: break;
    case Mode::kCustom: {
      // The frame whose own game margins land on the safe area's edges.
      const float share = float(std::clamp(c.percent, kMinPercent, kMaxPercent)) / 100.0f;
      fw = pw * share / GameShareX();
      fh = ph * share / GameShareY();
      break;
    }
  }
  fw = std::min(fw, pw);
  fh = std::min(fh, ph);
  *w = std::floor(fw);
  *h = std::floor(fh);
  *x = px + std::floor((pw - *w) * 0.5f);
  *y = py + std::floor((ph - *h) * 0.5f);
}

WorldScope::WorldScope() { ++t_world_depth; }
WorldScope::~WorldScope() { --t_world_depth; }
bool InWorldScope() { return t_world_depth > 0; }

namespace {
thread_local const Rect* t_text_item = nullptr;  // the outermost TextItemScope's box
}
TextItemScope::TextItemScope(const Rect& extent) : extent_(extent) {
  const bool finite = std::isfinite(extent.x0) && std::isfinite(extent.y0) && std::isfinite(extent.x1) &&
                      std::isfinite(extent.y1);
  if (t_text_item || !finite || !extent.valid()) return;
  t_text_item = &extent_;
  in_use_ = true;
}
TextItemScope::~TextItemScope() {
  if (in_use_) t_text_item = nullptr;
}
Rect TextItemOr(const Rect& own) { return t_text_item ? *t_text_item : own; }

}  // namespace cod3::hud_area
