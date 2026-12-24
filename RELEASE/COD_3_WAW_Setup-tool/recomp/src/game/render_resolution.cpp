// cod3 - the resolution the game itself draws at (see render_resolution.h).

#include "game/render_resolution.h"
#include "game/mouse_look.h"  // [mousehitch] NoteGameThreadBeat

#include <algorithm>
#include <numeric>  // [win-builds] rev 3.3.1: std::gcd (ExactShape)
#include <utility>  // std::pair (ExactShape)
#include <cctype>
#include <system_error>
#include <string_view>
#include <charconv>  // [win-builds] 2026-11-30 res-fix
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <vector>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xmemory.h>
#include <rex/ui/window.h>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <SDL3/SDL.h>

#include <cstring>  // [win-builds] res-fix rev 3.2: std::strcmp
#endif

#include "game/addresses.h"
#include "game/anim_clock.h"  // [claude-9b]
#if defined(COD3_MP)
#include "game/mp/test_autojoin_mp.h"  // [claude-9b]
#endif
#include "game/guest.h"
#include "game/ngl_side.h"  // [rexglue-native thread2] 2026-12-01 native-only: NativeStarted
#include "game/ride_test.h"  // [rexglue-native thread2 helper] 2026-12-01 ridetest (tests and debug, off)
#include "game/list_memory.h"  // [claude-9b-think] both programs since 2026-11-02 [mp]
#include "game/ultrawide.h"

// For testing other sizes by hand; 0 / -1 = use the plan.
REXCVAR_DEFINE_INT32(cod3_game_width, 0, "cod3/Display",
                     "Advanced: width the game itself draws at (0 = from the render resolution)")
    .range(0, 4096);
REXCVAR_DEFINE_INT32(cod3_game_height, 0, "cod3/Display",
                     "Advanced: height the game itself draws at (0 = from the render resolution)")
    .range(0, 4096);
REXCVAR_DEFINE_INT32(cod3_game_mode, -1, "cod3/Display",
                     "Advanced (research): use entry N of the game's video mode table as is "
                     "(-1 = no)")
    .range(-1, 7);
// [rexglue-native thread2] 2026-12-07 lowspec (owner: "Nothing should be using the game's MSaa for 2x's"): 0 by default, was -1 (the plan's
// choice, which turned it on for "Xbox 360 original" and for a size set by hand). The native renderer has its own MSAA
// (cod3_native_msaa); a saved -1 becomes 0 once (cod3_app.cpp settings version 3, cod3mp_app.cpp version 1).
REXCVAR_DEFINE_INT32(cod3_game_msaa, 0, "cod3/Display",
                     "Advanced: the game's own 2x MSAA (0 = off, the default: the native renderer's MSAA is "
                     "cod3_native_msaa; 1 = on where it fits the EDRAM; -1 = as the render plan decides, on for "
                     "Xbox 360 original)")
    .range(-1, 1);
// The live switch rebuilds the game's render targets while it runs (see
// ApplyPending); about 40 ms on a desktop GPU. Off: a change applies at the
// next start, as before.
REXCVAR_DEFINE_BOOL(cod3_live_resolution, true, "cod3/Display",
                    "Change the render resolution without restarting (off = a change applies at the "
                    "next start)");
REXCVAR_DEFINE_STRING(cod3_render_method, "native", "cod3/Display",
                      "native: the game draws the render resolution itself, no MSAA, no scaling "
                      "(above what the emulated EDRAM holds, the GPU's draw scale adds the rest); "
                      "scaled: the older plan, at most 1280x720 with the game's 2x MSAA, multiplied "
                      "by the GPU (game/render_resolution.h). Applies at once")
    .allowed({"native", "scaled"});
REXCVAR_DEFINE_INT32(cod3_render_percent, 100, "cod3/Display",
                     "Resolution scale in percent: the size the 3D world is drawn at. 100 draws every "
                     "pixel; less draws fewer pixels and scales them up, for speed; more (up to 200) "
                     "draws more pixels and scales them down, for smoother edges (200 = 4x the pixels). "
                     "The HUD, menus and text always stay at full size. Applies at once")
    .range(25, 200);
// [win-builds] 2026-12-01 res-fix rev 3.3 (owner 00:29: a 4:3 resolution stretched over a wider screen is kept; the
// CoD3 thread: stretch by default, the others offered, the same result on every platform and driver)
REXCVAR_DEFINE_STRING(cod3_display_scaling, "stretch", "cod3/Display",
                      "How a chosen render resolution fills a screen or window of another size: stretch (fills the "
                      "screen, no bars; the default), fit (keeps its shape, black bars) or center (its true size, "
                      "black around; a size bigger than the screen is fitted). The game draws the chosen size and "
                      "scales it itself, so it looks the same on every monitor and graphics card. Center needs the "
                      "native renderer. Applies at once")
    .allowed({"stretch", "fit", "center"});
REXCVAR_DEFINE_BOOL(cod3_fullscreen_exclusive, false, "cod3/Display",
                    "Fullscreen at a chosen render resolution switches the monitor to that resolution (exclusive "
                    "mode). The monitor or the graphics card's own scaling setting then decides between stretched "
                    "and black bars, Display scaling doesn't apply, and Wayland only pretends (the desktop scales "
                    "it). Off (the default): fullscreen stays at the desktop's resolution and the game scales the "
                    "chosen resolution itself (Display scaling). Applies at once");
// [rexglue-native thread2] 2026-12-01 first frame: PROOF SWITCH for the test builds only, removed at landing (with its
// three uses below: ChosenPicture, NamedResolutionSizesWindow twice). On: the old wait for ngl_vk to start before a
// chosen size is planned or the window sized (res-fix rev 3.1), so one build shows the old first picture and the new.
REXCVAR_DEFINE_BOOL(cod3_debug_firstframe_old, false, "cod3/Debug",
                    "Test only: plan a chosen render resolution and size the window for it only once the native "
                    "renderer has started, as before 2026-12-01 (the first picture is then the window's own)")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

namespace cod3 {

namespace {
std::mutex g_plan_mutex;
RenderPlan g_plan;  // game_width 0 until Cod3App sets it
}  // namespace

RenderMethod CurrentRenderMethod() {
  return REXCVAR_GET(cod3_render_method) == "scaled" ? RenderMethod::kScaled : RenderMethod::kNative;
}

const char* RenderMethodName(RenderMethod method) {
  return method == RenderMethod::kScaled ? "scaled" : "native";
}

uint32_t ScreenBufferBytes(uint32_t width, uint32_t height) {
  // One 32-bit texture: whole 32x32 tiles, rounded up to a 4 KB page.
  auto texture = [](uint32_t w, uint32_t h) -> uint64_t {
    const uint64_t bytes = uint64_t((w + 31) & ~31u) * ((h + 31) & ~31u) * 4;
    return (bytes + 4095) & ~uint64_t(4095);
  };
  const uint64_t full = texture(width, height);
  const uint64_t total = 4 * full +                                          // fronts, copy, depth
                         2 * texture((width + 3) / 4, (height + 3) / 4) +    // quarter targets
                         2 * texture(width / 2, height / 2);                 // effects (a level)
  return uint32_t(std::min<uint64_t>(total, UINT32_MAX));
}

void FitSixteenByNine(uint32_t* width, uint32_t* height) {
  // The game's picture is 16:9; a wider or taller screen gets black bars.
  if (uint64_t(*width) * 9 > uint64_t(*height) * 16)
    *width = *height * 16 / 9;
  else
    *height = *width * 9 / 16;
}

void FitAspect(uint32_t* width, uint32_t* height, float aspect) {
  if (IsSixteenByNine(aspect)) {
    FitSixteenByNine(width, height);
    return;
  }
  const float shape = float(*width) / float(*height);
  if (std::abs(shape - aspect) <= aspect * 0.01f) return;
  if (shape > aspect)
    *width = uint32_t(float(*height) * aspect + 0.5f);
  else
    *height = uint32_t(float(*width) / aspect + 0.5f);
}

uint32_t SurfaceTiles(uint32_t width, uint32_t height, bool msaa) {
  const uint32_t columns = (width + 79) / 80;
  const uint32_t rows = (height * (msaa ? 2 : 1) + 15) / 16;
  return columns * rows;
}

bool FitsEdram(uint32_t width, uint32_t height, bool msaa, uint32_t edram_tiles) {
  const uint32_t tiles = SurfaceTiles(width, height, msaa);
  return tiles < kConsoleEdramTiles && 2 * tiles <= edram_tiles;
}

namespace {
// Wider than 16:9: the HUD and menus use the centered 16:9 part only.
uint32_t MaxGameWidth(uint32_t width, uint32_t height) {
  return uint64_t(width) * 9 > uint64_t(height) * 16 ? kMaxWideGameWidth : kMaxGameWidth;
}

// A game resolution the older plan may pick: within 1280x720 and the EDRAM.
bool UsableScaled(uint32_t width, uint32_t height, uint32_t edram_tiles) {
  return width <= MaxGameWidth(width, height) && height <= kMaxGameHeight &&
         FitsEdram(width, height, false, edram_tiles);
}

// A game resolution native may pick: whatever the EDRAM holds without MSAA.
bool UsableNative(uint32_t width, uint32_t height, uint32_t edram_tiles) {
  return width <= kMaxWideGameWidth && height <= 4096 && FitsEdram(width, height, false, edram_tiles);
}

// Tiles one surface may take: its depth starts right after its color, below
// tile 2048, and both share the EDRAM.
uint32_t SurfaceRoom(uint32_t edram_tiles) {
  return std::min(kConsoleEdramTiles - 1, edram_tiles / 2);
}
}  // namespace

RenderPlan PlanRenderResolution(uint32_t width, uint32_t height, uint32_t edram_tiles,
                                RenderMethod method) {
  RenderPlan plan;
  plan.method = method;
  plan.edram_tiles = edram_tiles;
  plan.screen_width = std::max<uint32_t>(width, 320);
  plan.screen_height = std::max<uint32_t>(height, 240);
  const uint32_t w = plan.screen_width, h = plan.screen_height;
  const bool native = method == RenderMethod::kNative;
  auto usable = [&](uint32_t gw, uint32_t gh) {
    return native ? UsableNative(gw, gh, edram_tiles) : UsableScaled(gw, gh, edram_tiles);
  };

  // Native: the game draws all of it itself, at scale 1, without MSAA.
  if (native && usable(w, h)) {
    plan.game_width = w;
    plan.game_height = h;
    plan.scale = 1;
    plan.msaa = false;
    return plan;
  }
  if (native) {
    plan.note = fmt::format(
        "{}x{} is too big to draw natively: its color and depth need {} EDRAM tiles each and the "
        "emulated GPU has room for {} each{}, so the GPU's draw scale makes up the rest.",
        w, h, SurfaceTiles(w, h, false), SurfaceRoom(edram_tiles),
        edram_tiles <= kConsoleEdramTiles ? " (Direct3D 12 keeps the console's 10 MB; Vulkan has 20 MB)"
                                          : "");
  }

  // Exact first: the smallest scale that divides both sides and leaves a
  // game resolution that fits the EDRAM.
  for (uint32_t s = 1; s <= kMaxScale && !plan.game_width; ++s) {
    if (w % s || h % s || !usable(w / s, h / s)) continue;
    plan.scale = s;
    plan.game_width = w / s;
    plan.game_height = h / s;
  }
  // No exact fit (an odd size such as 1366x768): the smallest scale that
  // fits, rounding the game resolution down; the presenter stretches the
  // few missing pixels.
  for (uint32_t s = 1; s <= kMaxScale && !plan.game_width; ++s) {
    if (!usable(w / s, h / s) && s < kMaxScale) continue;
    plan.scale = s;
    plan.game_width = std::min(w / s, native ? kMaxWideGameWidth : MaxGameWidth(w, h));
    plan.game_height = std::min(h / s, native ? 4096u : kMaxGameHeight);
  }
  // Native never uses the game's MSAA (owner: "NATIVE (without using
  // MSAA)"); the scaled plan keeps it where it fits. R_SetMultisample refuses
  // MSAA at 1920 wide.
  plan.msaa = !native && plan.game_width != 1920 &&
              FitsEdram(plan.game_width, plan.game_height, true, edram_tiles);
  return plan;
}

bool ParseResolutionChoice(const std::string& choice, uint32_t* width, uint32_t* height) {
  struct Named {
    const char* name;
    uint32_t w, h;
  };
  static const Named kNamed[] = {{"720p", 1280, 720},   {"1080p", 1920, 1080}, {"1440p", 2560, 1440},
                                 {"2160p", 3840, 2160}, {"4k", 3840, 2160},    {"4320p", 7680, 4320},
                                 {"8k", 7680, 4320}};
  for (const auto& n : kNamed) {
    if (choice == n.name) {
      *width = n.w;
      *height = n.h;
      return true;
    }
  }
  // [win-builds] 2026-11-30 res-fix: any case, spaces around the x
  // [win-builds] 2026-12-01 res-fix rev 3.2 (the CoD3 thread's edge sheet, rows 1.5 and 1.11): each number is read
  // whole with std::from_chars: digits only (no sign, no space inside a number), nothing after it, and a number too
  // large for 32 bits is refused, not wrapped ("4294969216x1080" was 1920x1080 through sscanf's %u, "1920x+1080" was
  // taken). Each refusal is the same false; the callers say "not a size" the same way for all of them.
  const auto trim = [](std::string_view v) {
    while (!v.empty() && (v.front() == ' ' || v.front() == '\t')) v.remove_prefix(1);
    while (!v.empty() && (v.back() == ' ' || v.back() == '\t')) v.remove_suffix(1);
    return v;
  };
  const auto number = [](std::string_view v, uint32_t* out) {
    if (v.empty() || !std::all_of(v.begin(), v.end(), [](char c) { return c >= '0' && c <= '9'; })) return false;
    const auto [end, error] = std::from_chars(v.data(), v.data() + v.size(), *out);
    return error == std::errc() && end == v.data() + v.size();
  };
  std::string lower;
  for (char ch : choice) lower += char(std::tolower(static_cast<unsigned char>(ch)));
  const std::string_view text = trim(lower);
  if (text != std::string_view(choice)) {
    for (const auto& n : kNamed)  // a named size in another case or with spaces around it ("1080P", " 4K ")
      if (text == n.name) {
        *width = n.w;
        *height = n.h;
        return true;
      }
  }
  const size_t x = text.find('x');
  if (x == std::string_view::npos || text.find('x', x + 1) != std::string_view::npos) return false;
  uint32_t w = 0, h = 0;
  if (number(trim(text.substr(0, x)), &w) && number(trim(text.substr(x + 1)), &h) && w >= kMinCustomWidth &&
      h >= kMinCustomHeight && w <= kMaxCustomWidth && h <= kMaxCustomHeight) {
    *width = w;
    *height = h;
    return true;
  }
  return false;  // "auto", "original", "" or unknown
}

bool GetScreenSize(uint32_t* width, uint32_t* height) {
  // [claude-9b] The screen chosen in F2 > Video > Display (SDK patch 0068: the monitor_name /
  // monitor settings the window opens on), else the primary one, through the runtime's own
  // display list; the platform's own lookup below only if that lists nothing.
  {
    using Window = rex::ui::Window;
    const std::vector<Window::DisplayInfo> displays = Window::ListDisplays();
    Window::DisplayChoice choice;
    choice.name = rex::cvar::GetFlagByName("monitor_name");
    choice.index = std::atoi(rex::cvar::GetFlagByName("monitor").c_str());
    int32_t index = Window::FindDisplay(choice, displays);
    for (size_t i = 0; index <= 0 && i < displays.size(); ++i)
      if (displays[i].primary) index = int32_t(i + 1);
    if (index > 0) {
      const Window::DisplayInfo& d = displays[size_t(index) - 1];
      if (d.width && d.height) {
        *width = d.width;
        *height = d.height;
        return true;
      }
    }
  }
#if defined(_WIN32)
  // The primary display's current mode in real pixels, whatever the DPI
  // scaling. (The game's own SDL lives in the runtime DLL; a second, unused
  // copy here couldn't be asked.)
  DEVMODEW mode = {};
  mode.dmSize = sizeof(mode);
  if (!EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &mode) || !mode.dmPelsWidth ||
      !mode.dmPelsHeight)
    return false;
  *width = mode.dmPelsWidth;
  *height = mode.dmPelsHeight;
  return true;
#else
  // The runtime library exports SDL, so this is the instance it set up.
  const SDL_DisplayID display = SDL_GetPrimaryDisplay();
  if (!display) return false;
  const SDL_DisplayMode* mode = SDL_GetDesktopDisplayMode(display);
  if (!mode || mode->w <= 0 || mode->h <= 0) return false;
  // Wayland reports the mode in logical pixels with a pixel density.
  const float density = mode->pixel_density > 0.0f ? mode->pixel_density : 1.0f;
  *width = uint32_t(float(mode->w) * density + 0.5f);
  *height = uint32_t(float(mode->h) * density + 0.5f);
  return true;
#endif
}

// [win-builds] 2026-11-30 res-fix
bool IsTypedResolution(const std::string& choice) {
  uint32_t w = 0, h = 0;
  return (choice.find('x') != std::string::npos || choice.find('X') != std::string::npos) &&
         ParseResolutionChoice(choice, &w, &h);
}

// [win-builds] 2026-11-30 res-fix
std::string NormalizedResolutionChoice(const std::string& choice) {
  std::string lower;
  for (char ch : choice)
    if (ch != ' ' && ch != '\t') lower += char(std::tolower(static_cast<unsigned char>(ch)));
  if (lower == "auto" || lower == "original") return lower;
  uint32_t w = 0, h = 0;
  if (!ParseResolutionChoice(lower, &w, &h)) return std::string();
  if (IsTypedResolution(lower)) return std::to_string(w) + "x" + std::to_string(h);
  return lower;  // a named one, as the list writes it
}

// [win-builds] 2026-11-30 audit C2, res-fix: the card's own limit, not a fixed 7680x4320
bool NativeSizeAllowed(uint32_t width, uint32_t height, std::string* why) {
  if (rex::cvar::GetFlagByName("cod3_native_vulkan") != "true") return true;
  uint32_t most_w = 0, most_h = 0;
  if (!NativeTargetLimit(&most_w, &most_h) || (width <= most_w && height <= most_h)) return true;
  if (why)
    *why = fmt::format("{}x{} is more than this graphics card can draw ({}x{} at most)", width, height, most_w,
                       most_h);
  return false;
}

// [win-builds] 2026-12-01 res-fix rev 3.3
int DisplayScaling() {
  const std::string& value = REXCVAR_GET(cod3_display_scaling);
  return value == "fit" ? kScalingFit : value == "center" ? kScalingCenter : kScalingStretch;
}

const char* DisplayScalingWords(int scaling) {
  return scaling == kScalingFit      ? "fitted with black bars into"
         : scaling == kScalingCenter ? "centered, pixel for pixel, in"
                                     : "stretched to";
}

bool FullscreenExclusive() { return REXCVAR_GET(cod3_fullscreen_exclusive); }

bool ChosenPicture(float aspect, uint32_t* width, uint32_t* height) {
  if (rex::cvar::GetFlagByName("cod3_native_vulkan") != "true") return false;
  uint32_t w = 0, h = 0;
  if (!ParseResolutionChoice(rex::cvar::GetFlagByName("cod3_render_resolution"), &w, &h)) return false;
  // [rexglue-native thread2] 2026-12-01 first frame (sdkbuild FIRSTFRAME.md): no wait for ngl_vk to start. That
  // wait (rev 3.1: never plan a size the card can't draw) made a circle: ngl_vk's first target is sized from this
  // plan (ngl_side ChooseTargetSize), so the first picture was always the window's own (pfff1: 640x480 stretched
  // began as a 960x720 pillarbox). It needs only the card's limit, which NativeTargetLimit now knows before the
  // start (LearnNativeTargetLimit), and NativeSizeAllowed refuses an over-limit size with it.
  if (REXCVAR_GET(cod3_debug_firstframe_old))  // PROOF SWITCH, removed at landing
    if (uint32_t sw = 0, sh = 0; !NativeDrawnSize(&sw, &sh)) return false;
  if (!NativeSizeAllowed(w, h, nullptr)) return false;  // refused and said (NamedResolutionSizesWindow, F2)
  // the picture's shape: the chosen size's own with Aspect ratio "auto" (game/ultrawide.cpp AspectForWindow), else
  // the chosen size cut to it, as PlanForView does (its note says so); narrower than 4:3 (5:4) is 4:3, the narrowest
  // the game's view, HUD and menus are drawn in
  FitAspect(&w, &h, aspect);
  *width = w;
  *height = h;
  return true;
}

// [win-builds] 2026-11-30 audit C6
std::string ListedResolutionChoice(const std::string& choice) {
  return choice == "4k" ? "2160p" : choice == "8k" ? "4320p" : choice;
}

// [win-builds] 2026-11-30 audit C7
// [win-builds] 2026-12-01 res-fix rev 3.2: Wayland lets no program switch the monitor's mode; SDL3 emulates the
// mode instead (SDL_HINT_VIDEO_WAYLAND_MODE_EMULATION, on by default): the window is the mode's size and the
// compositor scales it to the screen, with bars keeping its shape (SDL_HINT_VIDEO_WAYLAND_MODE_SCALING "aspect",
// the default). X11 (xrandr) and Windows really switch the monitor.
bool DisplayModesScaledByDesktop() {
#if defined(_WIN32)
  return false;  // (Windows switches the monitor; its SDL is the runtime DLL's, as in GetScreenSize)
#else
  const char* driver = SDL_GetCurrentVideoDriver();
  return driver && std::strcmp(driver, "wayland") == 0;
#endif
}

bool IsFullscreenSetting() {
  const std::string value = rex::cvar::GetFlagByName("fullscreen");
  return value == "true" || value == "1";
}

// [win-builds] 2026-12-01 res-fix rev 3.2 (the CoD3 thread's edge sheet, row 1.21: Alt+Enter did nothing)
void ToggleFullscreenSetting() {
  const bool fullscreen = !IsFullscreenSetting();
  REXLOG_INFO("cod3: Alt+Enter: {}", fullscreen ? "fullscreen" : "windowed");
  // the setting itself, as F2's Display mode and r_fullscreen change it: its change callback (the SDK's rex_app.cpp)
  // turns the window, and NamedResolutionSizesWindow gives it the chosen resolution's mode or size
  rex::cvar::SetFlagByName("fullscreen", fullscreen ? "true" : "false");
}

// [win-builds] 2026-11-30 audit C1
bool FullscreenModeForChoice(const std::string& choice, uint32_t screen_width, uint32_t screen_height,
                             const std::vector<std::pair<uint32_t, uint32_t>>& modes, uint32_t* width,
                             uint32_t* height, std::string* refused) {
  uint32_t w = 0, h = 0;
  if (!ParseResolutionChoice(choice, &w, &h)) return false;  // auto, original: the desktop's size
  // [win-builds] 2026-11-30 res-fix rev 3.1 (the CoD3 thread: no shortcuts): the size the option names, exactly; every
  // list label gives the full size ("1080p (1920x1080)", the in-game "1920 X 1080"), so a named size no longer
  // takes the screen's shape (rev 3 made 1080p on a 2560x1080 screen 2560x1080). A size the display has no mode of
  // is refused with the reason, as a size the card can't draw: the native renderer never draws one size and
  // stretches it to another. modes empty (not known): asked for, and the SDK logs the nearest the display gave.
  (void)screen_width;
  (void)screen_height;
  if (!NativeSizeAllowed(w, h, refused)) return false;  // refused, never shrunk (res-fix)
  if (!modes.empty() && std::find(modes.begin(), modes.end(), std::make_pair(w, h)) == modes.end()) {
    if (refused) *refused = fmt::format("the monitor has no {}x{} mode", w, h);
    return false;
  }
  *width = w;
  *height = h;
  return true;
}

void SetRenderPlan(const RenderPlan& plan) {
  std::lock_guard lock(g_plan_mutex);
  g_plan = plan;
}

namespace {
uint32_t g_edram_tiles = kConsoleEdramTiles;
}  // namespace
void SetEdramTilesAvailable(uint32_t tiles) { g_edram_tiles = tiles; }
uint32_t EdramTilesAvailable() { return g_edram_tiles; }

RenderPlan GetRenderPlan() {
  std::lock_guard lock(g_plan_mutex);
  return g_plan;
}

namespace {
// Where the presenter shows a picture of this shape in a window or screen of
// view_width x view_height: its size there, with the presenter's own rule and
// rounding (game/ultrawide.h PictureInView): with black bars it fits inside
// the window; without (present_letterbox off) it is stretched to the window.
// "auto" draws exactly this size.
void DisplayRect(uint32_t view_width, uint32_t view_height, float aspect, uint32_t* width,
                 uint32_t* height) {
  const PictureRect picture = PictureInView(view_width, view_height, aspect);
  *width = picture.width;
  *height = picture.height;
}

std::string Size(uint32_t width, uint32_t height) { return fmt::format("{}x{}", width, height); }
}  // namespace

uint32_t RenderPercentSetting() {
  return uint32_t(std::clamp<int32_t>(REXCVAR_GET(cod3_render_percent), int32_t(kMinRenderPercent),
                                      int32_t(kMaxRenderPercent)));
}

RenderPlan PlanForView(const std::string& choice, uint32_t view_width, uint32_t view_height) {
  if (!view_width || !view_height) {
    view_width = 1280;
    view_height = 720;
  }
  // The picture's shape: 16:9 (bars on other windows), wider or narrower,
  // and where the presenter shows it.
  const float aspect = AspectForWindow(view_width, view_height);
  uint32_t display_width = 0, display_height = 0;
  DisplayRect(view_width, view_height, aspect, &display_width, &display_height);
  if (choice == "original") {
    // The Xbox 360's own table entry (1040x624) at scale 1,
    // stretched to the screen like the console's video scaler did; a bigger
    // scale would draw more than the screen and shrink it.
    RenderPlan plan;
    plan.choice = "original";
    plan.scale = 1;
    // [rexglue-native thread2] 2026-12-07 lowspec: the game's 2x MSAA only as cod3_game_msaa says (the struct's default is on, the console's):
    // 0 off (the default), 1 on, -1 the console's own (on; its 1040x624 always fits the console's EDRAM).
    // WantGameMsaa decides the same at R_SetMultisample.
    plan.msaa = REXCVAR_GET(cod3_game_msaa) != 0;
    plan.display_width = display_width;
    plan.display_height = display_height;
    plan.edram_tiles = EdramTilesAvailable();
    return plan;
  }

  const bool typed = IsTypedResolution(choice);  // [win-builds] 2026-11-30 res-fix: "2560X1080" too
  uint32_t width = 0, height = 0;
  std::string note;
  if (!ParseResolutionChoice(choice, &width, &height)) {
    width = display_width;  // "auto": the window or screen, pixel for pixel
    height = display_height;
  } else {
    // [win-builds] 2026-11-30 res-fix rev 3.2 (the CoD3 thread: a label has to be true in every mode): a named
    // resolution is the size its label gives, as a typed one is (1440p is 2560x1440). It counted lines before
    // (1440p in a 21:9 picture was 3440x1440, 1080p in a 4:3 one 1440x1080), which no label said. The picture's
    // shape still applies to both (a size within 1% of it stays as it is), and the note below says what is drawn
    // instead whenever it isn't the size asked for.
    // The picture's shape (a size within 1% of it stays as it is).
    const uint32_t typed_width = width, typed_height = height;
    FitAspect(&width, &height, aspect);
    if (width != typed_width || height != typed_height)
      note = fmt::format("{} is {:.2f}:1 but the picture's shape (Aspect ratio) is {:.2f}:1, so the "
                         "game draws {}. Aspect ratio \"Match the render resolution\" keeps the "
                         "size's own shape.",
                         typed ? Size(typed_width, typed_height)
                               : choice + " (" + Size(typed_width, typed_height) + ")",
                         float(typed_width) / float(typed_height), aspect, Size(width, height));
    // Never bigger than the window: it would only be shrunk to fit.
    if (width > display_width || height > display_height) {
      if (!note.empty()) note += " ";
      // The picture's size on the screen or window: the whole of it for the
      // game's 16:9 on a 16:9 screen, less with bars for another shape.
      const char* where = IsFullscreenSetting() ? "screen" : "window";  // [win-builds] 2026-11-30 audit C7
      note += fmt::format("{} is bigger than the picture on the {} ({}), so the game draws that "
                          "size: a bigger picture would only be shrunk to fit.",
                          typed ? Size(width, height) : choice, where,
                          Size(display_width, display_height));
      width = display_width;
      height = display_height;
    }
  }
  const uint32_t asked_width = width, asked_height = height;

  // A resolution percentage below 100 draws fewer pixels; the presenter stretches them. [claude-9b]
  // Above 100 it draws more than the window shows and the presenter shrinks them (supersampling; 200 =
  // each pixel on screen from 2x2 drawn ones, the presenter's bilinear filter then averages them exactly).
  // Beyond what the emulated EDRAM holds the GPU's draw scale adds the rest, as for 1440p and 4K.
  // 2026-12-23: not with the native renderer, which draws the 3D world at that share itself (ngl_side SceneScale);
  // the game's own buffers, which nobody sees then, stay as they are and aren't remade when the setting changes.
  const bool native = rex::cvar::GetFlagByName("cod3_native_vulkan") == "true";
  const uint32_t percent = native ? 100 : RenderPercentSetting();
  if (percent != 100) {
    width = (width * percent + 50) / 100;
    height = (height * percent + 50) / 100;
  }
  if (percent > 100) {
    // Within the largest size the port draws (8K, the custom sizes' limit).
    const double shrink = std::min({1.0, double(kMaxCustomWidth) / width, double(kMaxCustomHeight) / height});
    if (shrink < 1.0) {
      width = uint32_t(width * shrink);
      height = uint32_t(height * shrink);
    }
  }
  // The smallest the game draws, 320x240, keeping the shape (a tiny window).
  if (width < 320 || height < 240) {
    const double grow = std::max(320.0 / std::max<uint32_t>(width, 1), 240.0 / std::max<uint32_t>(height, 1));
    width = uint32_t(std::ceil(width * grow));
    height = uint32_t(std::ceil(height * grow));
  }

  RenderPlan plan = PlanRenderResolution(width, height, EdramTilesAvailable(), CurrentRenderMethod());
  plan.choice = choice.empty() ? "auto" : choice;
  plan.display_width = display_width;
  plan.display_height = display_height;
  plan.screen_width = asked_width;
  plan.screen_height = asked_height;
  plan.percent = percent;
  // cod3_game_msaa (the console's r_aaSamples) turns the game's 2x MSAA on or
  // off by hand, still only where it fits (R_SetMultisample refuses 1920 wide).
  if (const int32_t force = REXCVAR_GET(cod3_game_msaa); force >= 0)
    plan.msaa = force != 0 && plan.game_width != 1920 &&
                FitsEdram(plan.game_width, plan.game_height, true, plan.edram_tiles);
  if (!note.empty()) plan.note = plan.note.empty() ? note : note + " " + plan.note;
  return plan;
}

std::string DescribePlan(const RenderPlan& plan) {
  if (!plan.game_width) return "the Xbox 360's own resolution";
  std::string s = Size(plan.game_width, plan.game_height);
  if (plan.scale <= 1) {
    s += plan.msaa ? " itself with its 2x MSAA" : " itself, no MSAA";
  } else {
    s += plan.msaa ? " with its 2x MSAA" : ", no MSAA";
    s += fmt::format(", drawn {}x by the GPU = {}", plan.scale,
                     Size(plan.output_width(), plan.output_height()));
  }
  if (plan.percent != 100) s += fmt::format(" ({}%)", plan.percent);
  // How it reaches the screen.
  const uint32_t ow = plan.output_width(), oh = plan.output_height();
  if (!plan.display_width || (ow == plan.display_width && oh == plan.display_height))
    s += plan.scale <= 1 ? ", no scaling" : ", pixel for pixel";
  else if (ow <= plan.display_width && oh <= plan.display_height)
    s += ", stretched to " + Size(plan.display_width, plan.display_height) + " on screen";
  else
    s += ", shrunk to " + Size(plan.display_width, plan.display_height) + " on screen";
  return s;
}

}  // namespace cod3

namespace {
namespace v = cod3::addr::video;
using cod3::guest::ReadU32;
using cod3::guest::WriteU32;

// The game's 2x MSAA at this size: cod3_game_msaa, else what the plan for
// this size decided (native: off), else (a size set by hand) off for native
// and on where it fits for the scaled plan and the Xbox 360's own size (the
// console's 2048 tiles until a plan says the GPU has more).
bool WantGameMsaa(uint32_t width, uint32_t height, const cod3::RenderPlan& plan) {
  const uint32_t tiles = plan.game_width ? plan.edram_tiles : cod3::kConsoleEdramTiles;
  // R_SetMultisample refuses MSAA at 1920 wide.
  const bool fits = width != 1920 && cod3::FitsEdram(width, height, true, tiles);
  // cod3_game_msaa 1 (r_aaSamples 2) asks for it, still only where it fits.
  if (const int32_t force = REXCVAR_GET(cod3_game_msaa); force >= 0) return force != 0 && fits;
  if (plan.game_width == width && plan.game_height == height) return plan.msaa;
  if (plan.game_width && plan.method == cod3::RenderMethod::kNative) return false;
  return fits;
}

// Set while the live switch remakes the targets: it has decided the MSAA.
bool g_switching = false;

// Guest physical memory not in use, in MB: the physical base heap holds
// every physical allocation, whatever its page size.
uint32_t FreeGuestMb() {
  if (auto* ks = rex::system::kernel_state(); ks && ks->memory()) {
    if (auto* heap = ks->memory()->GetPhysicalHeap())
      return uint32_t(uint64_t(heap->GetUnreservedPageCount()) * heap->page_size() >> 20);
  }
  return 0;
}

// Logs what the game draws now and the guest memory its screen-sized
// buffers take (the console's 512 MB hold everything).
void LogDrawn(const char* when, uint32_t width, uint32_t height, bool msaa) {
  const cod3::RenderPlan plan = cod3::GetRenderPlan();
  std::string what;
  if (plan.game_width == width && plan.game_height == height && plan.msaa == msaa)
    what = cod3::DescribePlan(plan);
  else
    what = fmt::format("{}x{}{}", width, height, msaa ? " with its 2x MSAA" : ", no MSAA");
  REXLOG_INFO("cod3: {}: the game draws {} (screen buffers about {} MB of guest memory; the "
              "console's 1040x624 took {} MB; {} MB of guest physical memory free)",
              when, what, (cod3::ScreenBufferBytes(width, height) + (1u << 19)) >> 20,
              (cod3::ScreenBufferBytes(1040, 624) + (1u << 19)) >> 20, FreeGuestMb());
}
}  // namespace

// main() -> SelectVideoMode: the game copies the chosen mode table entry to
// addr::video::kVideoMode. Replace its size with the plan's.
REX_EXTERN(__imp__R_SelectVideoMode);
REX_HOOK_RAW(R_SelectVideoMode) {
  __imp__R_SelectVideoMode(ctx, base);
  if (const int32_t mode = REXCVAR_GET(cod3_game_mode); mode >= 0) {
    for (uint32_t i = 0; i < 16; i += 4)
      WriteU32(base, v::kVideoMode + i, ReadU32(base, v::kModeTable + uint32_t(mode) * 16 + i));
    WriteU32(base, v::kModeId, uint32_t(mode));
  }
  const uint32_t w = ReadU32(base, v::kVideoMode), h = ReadU32(base, v::kVideoMode + 4);
  uint32_t want_w = uint32_t(std::max(0, REXCVAR_GET(cod3_game_width)));
  uint32_t want_h = uint32_t(std::max(0, REXCVAR_GET(cod3_game_height)));
  if (!want_w || !want_h) {
    want_w = cod3::GetRenderPlan().game_width;
    want_h = cod3::GetRenderPlan().game_height;
  }
  if (want_w && want_h) {
    WriteU32(base, v::kVideoMode, want_w);
    WriteU32(base, v::kVideoMode + 4, want_h);
  }
  REXLOG_INFO("cod3: the game's video mode is {}x{} (its own choice: {}x{})",
              ReadU32(base, v::kVideoMode), ReadU32(base, v::kVideoMode + 4), w, h);
}

// R_SetMultisample(type): main() asks for 2x (type 1). Turn it off when the
// plan says so (native) or the game's resolution doesn't leave room for it in
// the EDRAM. A live switch has decided already.
REX_EXTERN(__imp__R_SetMultisample);
REX_HOOK_RAW(R_SetMultisample) {
  const uint32_t asked = ctx.r3.u32;
  const uint32_t width = ReadU32(base, v::kVideoMode), height = ReadU32(base, v::kVideoMode + 4);
  if (asked != 0 && !g_switching) {
    const bool on = WantGameMsaa(width, height, cod3::GetRenderPlan());
    if (!on) ctx.r3.u64 = 0;
  }
  __imp__R_SetMultisample(ctx, base);
  // main() calls it once at start (the device's first call passes 0).
  if (asked != 0 && !g_switching)
    LogDrawn("render resolution at start", width, height, ReadU32(base, cod3::addr::live_video::kPresentParams + 16) != 0);
}

// ===========================================================================
// Changing the resolution while the game runs (render_resolution.h)
// ===========================================================================
namespace {
namespace lv = cod3::addr::live_video;
using cod3::guest::Call;
using Clock = std::chrono::steady_clock;

// A request is applied once it has stayed the same this long, so dragging a
// window's edge makes one switch at the end instead of one per frame.
constexpr auto kSettleTime = std::chrono::milliseconds(300);
// Frames to wait for a safe moment before leaving it to the next start.
constexpr int kMaxWaitFrames = 600;
// [acct2-main] 2026-11-28 (owner: any frame rate) and at least this long: 600 frames alone were 0.6 s uncapped at
// 1000 fps (a change made during a film was put off to the next start) and 30 s at 20 fps.
constexpr auto kMaxWaitTime = std::chrono::seconds(10);
Clock::time_point g_wait_since{};  // when the current wait began (game thread)

// What the settings ask for. A table entry's size ("original",
// cod3_game_mode) is read on the game thread.
struct Request {
  cod3::RenderPlan plan;
  int table_entry = -1;       // -1: the plan's size, -2: the game's own choice, else that entry
  uint32_t force_width = 0;   // cod3_game_width/height, both or neither
  uint32_t force_height = 0;
  int msaa_setting = -1;      // cod3_game_msaa
  bool operator==(const Request& o) const {
    return plan.choice == o.plan.choice && plan.game_width == o.plan.game_width &&
           plan.game_height == o.plan.game_height && plan.scale == o.plan.scale &&
           plan.msaa == o.plan.msaa && plan.method == o.plan.method &&
           plan.percent == o.plan.percent && plan.display_width == o.plan.display_width &&
           plan.display_height == o.plan.display_height && table_entry == o.table_entry &&
           force_width == o.force_width && force_height == o.force_height &&
           msaa_setting == o.msaa_setting;
  }
};

std::mutex g_live_mutex;     // guards everything up to g_note
Request g_pending;
bool g_has_pending = false;
uint64_t g_pending_serial = 0;
Clock::time_point g_pending_since;
Request g_last_asked;        // the last request (or what the start planned)
bool g_have_last = false;
std::string g_note;          // for the settings window
std::atomic<bool> g_pending_flag{false};

// UI thread.
std::atomic<uint32_t> g_window_width{0};
std::atomic<uint32_t> g_window_height{0};
float g_window_aspect = 0.0f;
bool g_watching = false;
std::atomic<bool> g_settings_changed{false};

// Game thread.
int g_wait_frames = 0;
std::string g_wait_reason;
// The list kBeginNextFrame opened after the last present, and where its
// memory stood then: while both are unchanged, nothing has been recorded.
uint32_t g_fresh_list = 0;
uint32_t g_fresh_cursor = 0;

enum class Outcome { kDone, kUnchanged, kWait, kRefused };

Request MakeRequest() {
  Request r;
  std::string choice = rex::cvar::GetFlagByName("cod3_render_resolution");
  if (choice.empty()) choice = "auto";
  uint32_t width = g_window_width.load(std::memory_order_relaxed);
  uint32_t height = g_window_height.load(std::memory_order_relaxed);
  if (!width || !height) {
    const cod3::RenderPlan now = cod3::GetRenderPlan();
    width = now.screen_width ? now.screen_width : 1280;
    height = now.screen_height ? now.screen_height : 720;
  }
  r.plan = cod3::PlanForView(choice, width, height);
  if (const int32_t mode = REXCVAR_GET(cod3_game_mode); mode >= 0)
    r.table_entry = mode;
  else if (choice == "original")
    r.table_entry = -2;
  const int32_t force_w = REXCVAR_GET(cod3_game_width), force_h = REXCVAR_GET(cod3_game_height);
  if (force_w > 0 && force_h > 0) {
    r.force_width = uint32_t(force_w);
    r.force_height = uint32_t(force_h);
  }
  r.msaa_setting = REXCVAR_GET(cod3_game_msaa);
  return r;
}

std::string Describe(const Request& r) {
  if (r.force_width) return fmt::format("{}x{} (cod3_game_width/height)", r.force_width, r.force_height);
  if (r.table_entry >= 0) return fmt::format("video mode table entry {}", r.table_entry);
  if (r.table_entry == -2) return "the Xbox 360's own resolution";
  return cod3::DescribePlan(r.plan);
}

std::string DescribeSize(uint32_t width, uint32_t height, bool msaa) {
  return fmt::format("{}x{}{}", width, height, msaa ? " with 2x MSAA" : "");
}

// The draw resolution scale, as the start sets it; the GPU emulation rebuilds
// for it at the end of a frame (SDK patch 0014).
void SetScale(uint32_t scale) {
  if (!scale || !rex::cvar::GetFlagInfo("resolution_scale")) return;
  const std::string value = std::to_string(scale);
  for (const char* name : {"resolution_scale", "draw_resolution_scale_x", "draw_resolution_scale_y"})
    if (rex::cvar::GetFlagByName(name) != value) rex::cvar::SetFlagByName(name, value);
}

uint32_t CurrentScale() {
  const int scale = std::atoi(rex::cvar::GetFlagByName("draw_resolution_scale_x").c_str());
  return uint32_t(std::max(1, scale));
}

// Remakes everything the game sized from its video mode, in the order the
// game itself makes it; see render_resolution.h and addresses.h (live_video).
Outcome SwitchGame(PPCContext& ctx, uint8_t* base, uint32_t width, uint32_t height, bool msaa,
                   std::string* why) {
  const uint32_t tiles = cod3::EdramTilesAvailable();
  if (width < 64 || height < 64 || width > cod3::kMaxWideGameWidth || height > 4096) {
    *why = fmt::format("{}x{} is outside what the game can draw", width, height);
    return Outcome::kRefused;
  }
  if (!cod3::FitsEdram(width, height, false, tiles)) {
    *why = fmt::format("{}x{} doesn't fit the emulated EDRAM ({} tiles)", width, height, tiles);
    return Outcome::kRefused;
  }
  // R_SetMultisample refuses MSAA at 1920 wide and then resets nothing.
  if (msaa && (width == 1920 || !cod3::FitsEdram(width, height, true, tiles))) msaa = false;

  if (!ReadU32(base, lv::kDevice) || !ReadU32(base, lv::kFrontBufferA + lv::kRecordTexture)) {
    *why = "the renderer isn't up yet";
    return Outcome::kWait;
  }
  const uint32_t old_width = ReadU32(base, v::kVideoMode);
  const uint32_t old_height = ReadU32(base, v::kVideoMode + 4);
  const bool old_msaa = ReadU32(base, lv::kPresentParams + 16) != 0;
  if (old_width == width && old_height == height && old_msaa == msaa) return Outcome::kUnchanged;
  if (ReadU32(base, cod3::addr::movie::kHandle)) {
    *why = "a movie is playing";
    return Outcome::kWait;
  }

  const auto start = Clock::now();
  const uint32_t free_before_mb = FreeGuestMb();
  Call call(ctx, base);
  // The last frame's render job, and the level effects' jobs.
  call.Invoke(lv::kWaitJobGroup, {ReadU32(base, lv::kRenderJobGroup)});
  const uint32_t effects_color = ReadU32(base, lv::kEffectsColor);
  const uint32_t effects_depth = ReadU32(base, lv::kEffectsDepth);
  const bool level = effects_color || effects_depth;
  if (level) call.Invoke(lv::kWaitJobGroup, {ReadU32(base, lv::kEffectsJobGroup)});
  // The next frame's list is open already, but nothing may be in it yet.
  const uint32_t list = ReadU32(base, lv::kCurrentList);
  if (list && (list != g_fresh_list || ReadU32(base, lv::kListCursor) != g_fresh_cursor)) {
    *why = "a frame is being recorded";
    return Outcome::kWait;
  }
  if (ReadU32(base, lv::kTargetStackCount)) {
    *why = "a render target is bound";
    return Outcome::kWait;
  }
  // Unbind everything and wait until the GPU has finished.
  call.Invoke(lv::kUnbindAndIdle);

  const uint32_t quarter_a = ReadU32(base, lv::kQuarterTargetA + lv::kRecordTexture);
  const uint32_t quarter_b = ReadU32(base, lv::kQuarterTargetB + lv::kRecordTexture);
  const uint32_t full_depth = ReadU32(base, lv::kFullDepth);
  const uint32_t depth_in_use = ReadU32(base, lv::kDepthInUse);

  // The new size where the device reset and the screen targets read it.
  WriteU32(base, v::kVideoMode, width);
  WriteU32(base, v::kVideoMode + 4, height);
  WriteU32(base, lv::kPresentParams, width);
  WriteU32(base, lv::kPresentParams + 4, height);
  // Reset the device and remake the screen targets (our hook leaves the MSAA
  // decided above as it is).
  g_switching = true;
  call.Invoke(v::kSetMultisample, {msaa ? 1u : 0u});
  g_switching = false;

  // The quarter-size targets were remade without releasing the old ones.
  if (quarter_a && quarter_a != ReadU32(base, lv::kQuarterTargetA + lv::kRecordTexture))
    call.Invoke(lv::kResourceRelease, {quarter_a});
  if (quarter_b && quarter_b != ReadU32(base, lv::kQuarterTargetB + lv::kRecordTexture))
    call.Invoke(lv::kResourceRelease, {quarter_b});

  // The full-size depth texture, which Sys_Main makes once.
  uint32_t new_full_depth = full_depth;
  if (full_depth) {
    call.Invoke(lv::kReleaseTexture, {full_depth});
    WriteU32(base, lv::kFullDepth, 0);
    call.Invoke(lv::kMakeFullDepth);
    new_full_depth = ReadU32(base, lv::kFullDepth);
  }

  // In a level: the effects' half-size color and depth, made like
  // CG_RegisterGraphics makes them (half the back buffer's size).
  uint32_t new_color = effects_color, new_depth = effects_depth;
  if (level) {
    if (effects_color) call.Invoke(lv::kReleaseTexture, {effects_color});
    if (effects_depth) call.Invoke(lv::kReleaseTexture, {effects_depth});
    WriteU32(base, lv::kEffectsColor, 0);
    WriteU32(base, lv::kEffectsDepth, 0);
    const int32_t half_w = int32_t(ReadU32(base, lv::kBackBufferCopy)) / 2;
    const int32_t half_h = int32_t(ReadU32(base, lv::kBackBufferCopy + 4)) / 2;
    WriteU32(base, lv::kEffectsWidth, uint32_t(half_w));
    WriteU32(base, lv::kEffectsHeight, uint32_t(half_h));
    if (effects_color) {
      new_color = uint32_t(call.Invoke(lv::kCreateTexture, {lv::kEffectsColorFlags, lv::kEffectsColorFormat,
                                                            uint64_t(half_w), uint64_t(half_h), 1, 1}));
      WriteU32(base, lv::kEffectsColor, new_color);
    }
    if (effects_depth) {
      new_depth = uint32_t(call.Invoke(lv::kCreateTexture, {lv::kEffectsDepthFlags, lv::kDepthFormat,
                                                            uint64_t(half_w), uint64_t(half_h), 0, 1}));
      WriteU32(base, lv::kEffectsDepth, new_depth);
    }
  }

  // The depth texture the shaders read: the same one as before, remade.
  uint32_t in_use = depth_in_use;
  if (depth_in_use == full_depth)
    in_use = new_full_depth;
  else if (level && depth_in_use == effects_depth)
    in_use = new_depth;
  WriteU32(base, lv::kDepthInUse, in_use);
  // A device reset can drop the gamma ramp; the next present sets the game's.
  cod3::guest::WriteU8(base, lv::kGammaDirty, 1);

  const bool made = ReadU32(base, lv::kFrontBufferA + lv::kRecordTexture) &&
                    ReadU32(base, lv::kFrontBufferB + lv::kRecordTexture) &&
                    ReadU32(base, lv::kBackBufferCopy + lv::kRecordTexture) &&
                    ReadU32(base, lv::kQuarterTargetA + lv::kRecordTexture) &&
                    ReadU32(base, lv::kQuarterTargetB + lv::kRecordTexture) &&
                    (!full_depth || new_full_depth) && (!effects_color || new_color) &&
                    (!effects_depth || new_depth);
  const bool now_msaa = ReadU32(base, lv::kPresentParams + 16) != 0;
  const double ms = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
  if (!made) {
    *why = fmt::format("the game couldn't make its render targets at {}", DescribeSize(width, height, msaa));
    REXLOG_ERROR("cod3: render resolution: {}; going back to {}", *why,
                 DescribeSize(old_width, old_height, old_msaa));
    std::string ignored;
    SwitchGame(ctx, base, old_width, old_height, old_msaa, &ignored);
    return Outcome::kRefused;
  }
  // The old targets' memory goes back to the guest (free before -> after).
  REXLOG_INFO("cod3: render resolution changed live: the game's targets are {} (were {}){} in {:.0f} "
              "ms; guest physical memory free {} MB -> {} MB",
              DescribeSize(width, height, now_msaa), DescribeSize(old_width, old_height, old_msaa),
              level ? ", level effects remade" : "", ms, free_before_mb, FreeGuestMb());
  return Outcome::kDone;
}

// Game thread, at the start of every frame while a request waits.
void ApplyPending(PPCContext& ctx, uint8_t* base) {
  Request r;
  uint64_t serial = 0;
  {
    std::lock_guard lock(g_live_mutex);
    if (!g_has_pending) {
      g_pending_flag.store(false, std::memory_order_relaxed);
      return;
    }
    if (Clock::now() - g_pending_since < kSettleTime) return;
    r = g_pending;
    serial = g_pending_serial;
  }
  // The size: the plan's, a table entry's or the one set by hand, as the
  // R_SelectVideoMode hook picks it at start.
  uint32_t width = r.plan.game_width, height = r.plan.game_height;
  int entry = r.table_entry == -2 ? int(ReadU32(base, v::kModeId)) : r.table_entry;
  if (entry >= 0) {
    entry = std::min(entry, 7);
    width = ReadU32(base, v::kModeTable + uint32_t(entry) * 16);
    height = ReadU32(base, v::kModeTable + uint32_t(entry) * 16 + 4);
  }
  if (r.force_width) {
    width = r.force_width;
    height = r.force_height;
  }
  std::string why;
  Outcome outcome = SwitchGame(ctx, base, width, height, WantGameMsaa(width, height, r.plan), &why);
  if (outcome == Outcome::kWait) {
    if (why != g_wait_reason) {
      REXLOG_INFO("cod3: render resolution {}x{}: waiting ({})", width, height, why);
      g_wait_reason = why;
    }
    if (g_wait_frames == 0) g_wait_since = Clock::now();  // [acct2-main] 2026-11-28
    if (++g_wait_frames < kMaxWaitFrames || Clock::now() - g_wait_since < kMaxWaitTime) return;
    why = "no safe moment came: " + why;
    outcome = Outcome::kRefused;
  }
  g_wait_frames = 0;
  g_wait_reason.clear();

  std::string note;
  if (outcome == Outcome::kRefused) {
    REXLOG_WARN("cod3: render resolution {}x{} not changed now: {}; it applies at the next start",
                width, height, why);
    note = "Couldn't change it now (" + why + "); it applies at the next start.";
  } else {
    const std::string before = cod3::DescribePlan(cod3::GetRenderPlan());
    // The GPU's scale follows (1 for "original").
    SetScale(r.plan.scale);
    cod3::RenderPlan plan = r.plan;
    plan.game_width = ReadU32(base, v::kVideoMode);
    plan.game_height = ReadU32(base, v::kVideoMode + 4);
    plan.msaa = ReadU32(base, lv::kPresentParams + 16) != 0;
    plan.scale = r.plan.scale ? r.plan.scale : CurrentScale();
    plan.edram_tiles = cod3::EdramTilesAvailable();
    if (!plan.screen_width) {
      plan.screen_width = plan.output_width();
      plan.screen_height = plan.output_height();
    }
    cod3::SetRenderPlan(plan);
    if (outcome == Outcome::kDone)
      LogDrawn("render resolution changed", plan.game_width, plan.game_height, plan.msaa);
    else if (const std::string now = cod3::DescribePlan(plan); now != before)
      // Same render targets, shown differently (a window of another size).
      REXLOG_INFO("cod3: render resolution changed: the game draws {} (its render targets stay)", now);
  }
  std::lock_guard lock(g_live_mutex);
  if (outcome == Outcome::kRefused) g_have_last = false;  // the same choice may be tried again
  if (g_pending_serial == serial) {
    g_has_pending = false;
    g_pending_flag.store(false, std::memory_order_relaxed);
    g_note = note;
  }
}

// [rexglue-native thread2] 2026-11-24: the window's picture (cod3::GetWindowPicture), noted on the UI thread when the
// window, the shape or the bars change, read by the native renderer's thread at each frame
std::mutex g_picture_mutex;
cod3::WindowPicture g_window_picture;

// [rexglue-native thread2] 2026-12-01 first frame: one picture is another (NoteWindowSize's check at ngl_vk's start)
bool SamePicture(const cod3::WindowPicture& a, const cod3::WindowPicture& b) {
  return a.window_width == b.window_width && a.window_height == b.window_height && a.picture_x == b.picture_x &&
         a.picture_y == b.picture_y && a.picture_width == b.picture_width && a.picture_height == b.picture_height &&
         a.shape_x == b.shape_x && a.shape_y == b.shape_y && a.drawn_width == b.drawn_width &&
         a.drawn_height == b.drawn_height && a.fit == b.fit;
}

std::string PictureWords(const cod3::WindowPicture& p) {
  return p.drawn_width ? fmt::format("{}x{} drawn, at {},{} as {}x{}", p.drawn_width, p.drawn_height, p.picture_x,
                                     p.picture_y, p.picture_width, p.picture_height)
                       : fmt::format("the window's own, at {},{} as {}x{}", p.picture_x, p.picture_y,
                                     p.picture_width, p.picture_height);
}

void NoteWindowPicture(uint32_t width, uint32_t height, float aspect) {
  cod3::WindowPicture picture;
  picture.window_width = width;
  picture.window_height = height;
  // [win-builds] 2026-12-01 res-fix rev 3.3: a chosen size is drawn at that size and scaled into the window or screen
  // by Display scaling, by ngl_vk itself (ngl_vk_set_window_fit); its place is ngl_vk_fit_rect's
  uint32_t drawn_w = 0, drawn_h = 0, rect_w = 0, rect_h = 0;
  int32_t rect_x = 0, rect_y = 0;
  const int scaling = cod3::DisplayScaling();
  const bool chosen = cod3::ChosenPicture(aspect, &drawn_w, &drawn_h);
  if (chosen && (drawn_w > width || drawn_h > height)) {
    // bigger than the window or screen: it would only be shrunk (owner 11-24: nothing drawn bigger and shrunk), so the
    // largest picture of its shape that fits is drawn (F2's Now line says so)
    const double shrink = std::min(double(width) / drawn_w, double(height) / drawn_h);
    drawn_w = std::max<uint32_t>(1, uint32_t(drawn_w * shrink));
    drawn_h = std::max<uint32_t>(1, uint32_t(drawn_h * shrink));
  }
  if (chosen &&
      cod3::NativeFitRect(scaling, drawn_w, drawn_h, width, height, &rect_x, &rect_y, &rect_w, &rect_h)) {
    picture.picture_x = rect_x;
    picture.picture_y = rect_y;
    picture.picture_width = rect_w;
    picture.picture_height = rect_h;
    picture.drawn_width = drawn_w;
    picture.drawn_height = drawn_h;
    picture.fit = scaling;
    // the shape the presenter takes the picture with when it goes through the CPU (ngl_side Show: the presenter
    // places it): the window's when it is stretched over all of it, else its own (centered isn't offered there)
    cod3::ShapeRatio(scaling == cod3::kScalingStretch ? float(width) / float(height)
                                                      : float(drawn_w) / float(drawn_h),
                     &picture.shape_x, &picture.shape_y);
  } else {
    const cod3::PictureRect rect = cod3::PictureInView(width, height, aspect);
    picture.picture_x = rect.x;
    picture.picture_y = rect.y;
    picture.picture_width = rect.width;
    picture.picture_height = rect.height;
    cod3::ShapeRatio(aspect, &picture.shape_x, &picture.shape_y);
  }
  std::lock_guard lock(g_picture_mutex);
  g_window_picture = picture;
}

void WatchSettings() {
  for (const char* name : {"cod3_render_resolution", "cod3_render_method", "cod3_render_percent",
                           "cod3_game_width", "cod3_game_height", "cod3_game_mode", "cod3_game_msaa",
                           "cod3_aspect_ratio", "present_letterbox", "cod3_display_scaling",
                           "cod3_fullscreen_exclusive"})  // [win-builds] res-fix rev 3.3
    rex::cvar::RegisterChangeCallback(name, [](std::string_view, std::string_view) {
      g_settings_changed.store(true, std::memory_order_relaxed);
    });
}
}  // namespace

namespace cod3 {

void NoteWindowSize(uint32_t width, uint32_t height) {
  if (!width || !height) return;  // minimized
  const float aspect = AspectForWindow(width, height);
  const bool changed = width != g_window_width.load(std::memory_order_relaxed) ||
                       height != g_window_height.load(std::memory_order_relaxed) ||
                       aspect != g_window_aspect;
  g_window_width.store(width, std::memory_order_relaxed);
  g_window_height.store(height, std::memory_order_relaxed);
  g_window_aspect = aspect;
  // [rexglue-native thread2] 2026-11-24: the settings that move the picture (the shape, present_letterbox) are
  // watched below; read once here so the picture is worked out again for them too
  const bool settings = g_settings_changed.exchange(false, std::memory_order_relaxed);
  // [win-builds] 2026-12-01 res-fix rev 3.3: and once when the native renderer has started (ChosenPicture waits for it)
  static bool started_seen = false;
  uint32_t sw = 0, sh = 0;
  const bool started = !started_seen && NativeDrawnSize(&sw, &sh);
  started_seen |= started;
  if (!g_watching || changed || settings || started) {
    // [rexglue-native thread2] 2026-12-01 first frame: the note at ngl_vk's start stays, as a check only. The plan
    // was made with the limit known before the start (NativeTargetLimit), so ngl_vk's own answer must not change it;
    // if it does, the first picture was planned wrong (a bug: the device asked first wasn't ngl_vk's), said once.
    cod3::WindowPicture before;
    {
      std::lock_guard lock(g_picture_mutex);
      before = g_window_picture;
    }
    NoteWindowPicture(width, height, aspect);
    if (started && g_watching && !changed && !settings) {
      std::lock_guard lock(g_picture_mutex);
      if (!SamePicture(before, g_window_picture))
        REXLOG_WARN("cod3: render resolution: the window's picture changed when the native renderer started ({} -> "
                    "{}): the first picture was planned without ngl_vk's real limit (a bug)",
                    PictureWords(before), PictureWords(g_window_picture));
    }
  }
  if (!g_watching) {
    // The first size is the one the start planned for.
    g_watching = true;
    WatchSettings();
    const Request start = MakeRequest();
    std::lock_guard lock(g_live_mutex);
    g_last_asked = start;
    g_have_last = true;
    return;
  }
  if (settings || changed)
    RequestRenderResolution();
}

void NamedResolutionSizesWindow(rex::ui::Window* window) {
  if (!window) return;
  const std::string choice = rex::cvar::GetFlagByName("cod3_render_resolution");
#if defined(REX_UI_WINDOW_FULLSCREEN_MODE_SIZE)
  // [win-builds] 2026-11-30 audit C1: fullscreen at the chosen resolution, an exclusive mode of that size (either
  // renderer); "auto" and "original": the desktop's own size. Set whether or not the window is fullscreen now, so
  // going fullscreen later (F2, the game's Options, r_fullscreen) takes it at once.
  {
    // the choice and the display's size last turned into a mode size (none yet); another display (F2 > Display)
    // has other modes, so a change of either is worked out again
    static std::string mode_applied = "\x01";
    uint32_t screen_width = 0, screen_height = 0, mode_width = 0, mode_height = 0;
    window->GetCurrentDisplaySize(&screen_width, &screen_height);
    // [win-builds] 2026-11-30 res-fix rev 3.1: with the native renderer, not before the card's limit is known, so a
    // size it can't draw is refused before the monitor is switched to it. Nothing waits: returns at once each frame
    // until then.
    // [rexglue-native thread2] 2026-12-01 first frame: the limit is known before ngl_vk starts (NativeTargetLimit,
    // LearnNativeTargetLimit), so the mode is set at the app's start (OnCreateDialogs), before the first picture;
    // was: once ngl_vk had started (NativeDrawnSize), after its first picture
    const bool native_on = rex::cvar::GetFlagByName("cod3_native_vulkan") == "true";
    uint32_t limit_w = 0, limit_h = 0;
    const bool ready = !native_on || (REXCVAR_GET(cod3_debug_firstframe_old)  // PROOF SWITCH, removed at landing
                                          ? NativeDrawnSize(&limit_w, &limit_h)
                                          : NativeTargetLimit(&limit_w, &limit_h));
    // [win-builds] 2026-12-01 res-fix rev 3.3 (owner 00:29, a 4:3 size stretched; the CoD3 thread: the result may
    // not depend on the monitor, the graphics card's scaling panel or Wayland): fullscreen stays borderless at the
    // desktop's size, and a chosen size is drawn at that size and scaled by the game itself (cod3_display_scaling,
    // NoteWindowPicture). The monitor is switched to the chosen size only with cod3_fullscreen_exclusive, an explicit
    // choice whose stretch or bars are the monitor's or the card's.
    const bool exclusive = FullscreenExclusive();
    const std::string key = choice + "@" + std::to_string(screen_width) + "x" + std::to_string(screen_height) +
                            (exclusive ? "#exclusive" : "");
    if (ready && key != mode_applied && !exclusive) {
      window->SetFullscreenModeSize(0, 0);
      uint32_t w = 0, h = 0;
      std::string refused;
      if (ParseResolutionChoice(choice, &w, &h) && !NativeSizeAllowed(w, h, &refused))
        REXLOG_WARN("cod3: render resolution {}: {}; the game draws the desktop's own size", choice, refused);
      else if (w)
        REXLOG_INFO("cod3: render resolution {}: fullscreen stays at the desktop's {}x{} (borderless); the game "
                    "draws {}x{} and scales it itself (Display scaling: {})",
                    choice, screen_width, screen_height, w, h, REXCVAR_GET(cod3_display_scaling));
      mode_applied = key;
    } else if (ready && key != mode_applied) {
      std::string refused;
      if (FullscreenModeForChoice(choice, screen_width, screen_height, window->GetDisplayModeSizes(), &mode_width,
                                  &mode_height, &refused)) {
        // [win-builds] 2026-11-30 res-fix edge case: the desktop's own size needs no mode change; borderless, as
        // "auto" (1440p on a 1440p monitor switched it to exclusive for nothing, and Alt+Tab then changed modes)
        if (mode_width == screen_width && mode_height == screen_height) mode_width = mode_height = 0;
        window->SetFullscreenModeSize(mode_width, mode_height);
        if (mode_width)
          REXLOG_INFO("cod3: render resolution {}: fullscreen is the display mode {}x{} (the screen {}x{})", choice,
                      mode_width, mode_height, screen_width, screen_height);
        else
          REXLOG_INFO("cod3: render resolution {}: the screen's own size, fullscreen stays borderless", choice);
      } else {
        window->SetFullscreenModeSize(0, 0);
        if (!refused.empty())
          REXLOG_WARN("cod3: render resolution {}: {}; fullscreen keeps the desktop's own size", choice, refused);
        else if (mode_applied != "\x01")
          REXLOG_INFO("cod3: render resolution {}: fullscreen keeps the desktop's own size", choice);
      }
      mode_applied = key;
    }
  }
#endif
#if defined(REX_UI_WINDOW_SET_CLIENT_PHYSICAL_SIZE)
  static std::string applied;  // the choice last applied to the window ("" = none: auto, or not native)
  uint32_t width = 0, height = 0;
  // [rexglue-native thread2] 2026-12-01 native-only: whether the native renderer started (not the retired setting)
  const bool native = cod3::ngl_side::NativeStarted();
  if (!native || !ParseResolutionChoice(choice, &width, &height)) {
    applied.clear();
    return;
  }
  // [win-builds] 2026-12-01 res-fix rev 3.2 (the CoD3 thread's edge sheet, row 2.16): the window's size in pixels
  // depends on the display's scale where windows are sized in points (Wayland, macOS; SDK 0324 rev 3.2), so a new
  // scale (a setting changed, or the window moved to another monitor) sizes it again; a size changed by hand at the
  // same scale is left alone
  const std::string key = choice + "@" + std::to_string(window->GetDpi());
  if (key == applied || window->IsFullscreen()) return;  // done for this choice and scale (or later, once windowed)
  // [win-builds] 2026-11-30 res-fix rev 3.1 (the CoD3 thread: driven by the event, no fixed wait): the window is sized
  // once the card's limit is known, never before: a size the card can't draw would otherwise size the window first
  // and be refused only later. Nothing waits: this runs on the UI thread each frame (cod3_app.cpp) and returns at
  // once until then. A native renderer that never starts is a start failure, logged where it fails (ngl_side,
  // ngl_vk); the window then keeps its size.
  // [rexglue-native thread2] 2026-12-01 first frame: the limit is known before ngl_vk starts (NativeTargetLimit), so
  // the window is asked for the chosen size at the app's start (OnCreateDialogs), seconds before the first picture;
  // was: once ngl_vk had started (NativeDrawnSize), after its first picture. Not known before the start (no Vulkan
  // device to ask): once ngl_vk has started, as before.
  if (uint32_t lw = 0, lh = 0; REXCVAR_GET(cod3_debug_firstframe_old)  // PROOF SWITCH, removed at landing
                                   ? !NativeDrawnSize(&lw, &lh)
                                   : !NativeTargetLimit(&lw, &lh))
    return;
  applied = key;
  // [win-builds] 2026-11-30 audit C2, res-fix: a size this card can't draw is refused, never a window it would
  // have to scale the picture into
  if (std::string why; !NativeSizeAllowed(width, height, &why)) {
    REXLOG_WARN("cod3: render resolution {}: {}; the window keeps its size", choice, why);
    return;
  }
  if (window->GetActualPhysicalWidth() == width && window->GetActualPhysicalHeight() == height) return;
  const bool asked = window->SetClientPhysicalSize(width, height);
  REXLOG_INFO("cod3: render resolution {}: the window is {} {}x{} (was {}x{}); the native picture follows it",
              choice, asked ? "asked for" : "can't be set to (maximized?)", width, height,
              window->GetActualPhysicalWidth(), window->GetActualPhysicalHeight());
#else
  (void)choice;
#endif
}

bool GetWindowPicture(WindowPicture* picture) {
  std::lock_guard lock(g_picture_mutex);
  if (!g_window_picture.picture_width) return false;
  *picture = g_window_picture;
  return true;
}

// [win-builds] 2026-12-01 res-fix rev 3.3.1 (render_resolution.h)
void ShownPictureRect(const WindowPicture& picture, int32_t* x, int32_t* y, uint32_t* width, uint32_t* height) {
  *x = picture.picture_x;
  *y = picture.picture_y;
  *width = picture.picture_width;
  *height = picture.picture_height;
  if (picture.drawn_width && picture.drawn_height && picture.window_width && picture.window_height) {
    int32_t rx = 0, ry = 0;
    uint32_t rw = 0, rh = 0;
    if (NativeWindowRect(picture.drawn_width, picture.drawn_height, picture.window_width, picture.window_height, &rx,
                         &ry, &rw, &rh) &&
        rw && rh) {
      *x = rx;
      *y = ry;
      *width = rw;
      *height = rh;
    }
  }
}

void ExactShape(uint32_t width, uint32_t height, uint32_t* shape_x, uint32_t* shape_y) {
  constexpr uint64_t kMost = 4095;  // the SDK's limit for a guest display size
  if (!width || !height) {
    *shape_x = 16;
    *shape_y = 9;
    return;
  }
  const uint32_t g = std::gcd(width, height);
  uint64_t num = width / g, den = height / g;
  if (num > kMost || den > kMost) {
    // The closest fraction with both parts at most 4095 (continued fractions: each convergent is the best
    // approximation for its size), so the presenter's rounding still gives the window's size to the pixel.
    uint64_t p0 = 0, q0 = 1, p1 = 1, q1 = 0;
    uint64_t a_num = num, a_den = den;
    uint64_t best_p = std::max<uint64_t>(1, std::min<uint64_t>(kMost, num * kMost / std::max(num, den)));
    uint64_t best_q = std::max<uint64_t>(1, std::min<uint64_t>(kMost, den * kMost / std::max(num, den)));
    while (a_den) {
      const uint64_t a = a_num / a_den;
      const uint64_t p2 = a * p1 + p0, q2 = a * q1 + q0;
      if (p2 > kMost || q2 > kMost) {
        // the last step doesn't fit: its largest part that does (a semiconvergent), when it is closer
        uint64_t k = a;
        if (p1) k = std::min(k, (kMost - p0) / p1);
        if (q1) k = std::min(k, (kMost - q0) / q1);
        if (k >= 1) {
          const uint64_t sp = k * p1 + p0, sq = k * q1 + q0;
          // |sp/sq - num/den| < |best_p/best_q - num/den|, in whole numbers
          const auto off = [&](uint64_t pp, uint64_t qq) {
            const uint64_t l = pp * den, r = num * qq;
            return std::pair<uint64_t, uint64_t>(l > r ? l - r : r - l, qq);
          };
          const auto [e1, d1] = off(sp, sq);
          const auto [e0, d0] = off(best_p, best_q);
          if (e1 * d0 < e0 * d1) {
            best_p = sp;
            best_q = sq;
          }
        }
        break;
      }
      best_p = p2;
      best_q = q2;
      p0 = p1, q0 = q1, p1 = p2, q1 = q2;
      const uint64_t r = a_num - a * a_den;
      a_num = a_den;
      a_den = r;
    }
    num = best_p;
    den = best_q;
  }
  *shape_x = uint32_t(num);
  *shape_y = uint32_t(den);
}

void RequestRenderResolution() {
  const Request r = MakeRequest();
  std::lock_guard lock(g_live_mutex);
  if (g_have_last && r == g_last_asked) return;
  g_last_asked = r;
  g_have_last = true;
  if (!REXCVAR_GET(cod3_live_resolution)) {
    // Not switching live: the start applies the new plan.
    g_note = "Applies at the next start (cod3_live_resolution turns the live change on).";
    REXLOG_INFO("cod3: render resolution {} ({} method) asked for: the game draws {} (at the next "
                "start; live changes are off)",
                r.plan.choice, cod3::RenderMethodName(r.plan.method), Describe(r));
    return;
  }
  g_pending = r;
  g_has_pending = true;
  ++g_pending_serial;
  g_pending_since = Clock::now();
  g_note = "Changing to " + Describe(r) + "...";
  g_pending_flag.store(true, std::memory_order_release);
  REXLOG_INFO("cod3: render resolution {} ({} method) asked for: the game draws {} (at the next frame){}",
              r.plan.choice, cod3::RenderMethodName(r.plan.method), Describe(r),
              r.plan.note.empty() ? "" : ". " + r.plan.note);
}

bool ApplyRenderResolutionNow(PPCContext& ctx, uint8_t* base, uint32_t width, uint32_t height,
                              bool msaa) {
  std::string why;
  const Outcome outcome = SwitchGame(ctx, base, width, height, msaa, &why);
  if (outcome == Outcome::kWait || outcome == Outcome::kRefused)
    REXLOG_WARN("cod3: render resolution {}x{} not changed now: {}", width, height, why);
  return outcome == Outcome::kDone || outcome == Outcome::kUnchanged;
}

std::string RenderResolutionNote() {
  std::lock_guard lock(g_live_mutex);
  return g_note;
}

}  // namespace cod3

// After a present: note the list opened for the next frame (see
// addr::live_video::kBeginNextFrame).
REX_EXTERN(__imp__sub_82130808);
REX_HOOK_RAW(sub_82130808) {
  cod3::list_memory::BeforeBeginNextFrame(base);  // [claude-9b-think] 2026-11-02 the frame just sent, measured (both programs [mp])
  __imp__sub_82130808(ctx, base);
  cod3::anim_clock::AfterBeginNextFrame(base);  // [claude-9b] the fallback animation clock in real time
#if defined(COD3_MP)
  cod3::mp_test::EachFrame(base);  // [claude-9b] tests: the menu page trace (cod3_debug_menu_pages)
#endif
  // [rexglue-native thread2 helper] 2026-12-01 ridetest, both programs: cod3_test_ride (a ride through the game's own
  // use) and cod3_debug_vehicle_counters; nothing runs while both are off.
  cod3::ride_test::EachFrame(base);
  g_fresh_list = ReadU32(base, lv::kCurrentList);
  g_fresh_cursor = ReadU32(base, lv::kListCursor);
}

// Com_Frame: the top of the game's frame, where the last frame has been
// drawn and shown. A waiting resolution change runs here.
// [rexglue-native thread2 mousehitch] 2026-12-07 the loading screen's update (0x82525190; cod3mp 0x82545F88 through
// mp_aliases.h): the loader calls it about every 16.7 ms while a level loads (its callback 0x82526240, decomp
// 82520000.c:3089-3103), when no Com_Frame runs. A beat: the game thread is alive, so a load is not taken for a stall
// (HITCH.md section 7).
// fixes1207: the beat is taken in watchdog.cpp's hook of 0x82525190 (one hook per function).

REX_EXTERN(__imp__Com_Frame);
REX_HOOK_RAW(Com_Frame) {
  cod3::MouseLook::Get().NoteGameThreadBeat();  // [mousehitch] HITCH.md section 7
  if (g_pending_flag.load(std::memory_order_acquire)) ApplyPending(ctx, base);
  __imp__Com_Frame(ctx, base);
}
