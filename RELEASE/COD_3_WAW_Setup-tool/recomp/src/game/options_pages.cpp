// cod3 - the table of the Options category pages (see options_pages.h).

#include "game/options_pages.h"

#include <algorithm>
#include <cstring>
#include <iterator>

#include "game/menu_video.h"
#include "game/menu_port_rows.h"  // [acct2-ocr] 2026-11-07

namespace cod3::options_pages {
namespace {

namespace vm = cod3::videomenu;
namespace pr = cod3::portrows;  // [acct2-ocr] 2026-11-07

constexpr Row Native(int entry) { return {Source::kNative, int8_t(entry)}; }
constexpr Row Video(vm::Row row) { return {Source::kVideo, int8_t(row)}; }
constexpr Row Port(pr::Row row) { return {Source::kPort, int8_t(row)}; }  // [acct2-ocr]

// --- cod3mp: Pause > OPTIONS ------------------------------------------------
// The page's own entries (its full-screen Init, 0x82500868): 0 STICK LAYOUT,
// 1 BUTTON LAYOUT, 2 HORIZONTAL SENSITIVITY, 3 VERTICAL SENSITIVITY (both
// gauges), 4 INVERT AIM, 5 TOGGLE ADS, 6 STICKY AIM, 7 ALTERNATE TANK
// CONTROLS, 8 VIBRATION, 9 RESTORE DEFAULTS. Multiplayer has no battle
// actions, and its movement is the match's rule (F2 > Game > Server), so it
// has no MOVEMENT page.
// [acct2-ocr] 2026-11-07 More of the port's settings as rows (owner 23:17: "Option menus need more options. We can
// edit a lot"; game/menu_port_rows.h): GAMEPLAY and AIM get more, AUDIO and INTERFACE are new. VEHICLE FOV SCALE,
// LEFT-HANDED WEAPON, SPRINT BUTTON and USE ON CONTROLLER are the page's player's own (owner 23:40 "it's per person");
// USE ON KEYBOARD and the mouse rows the keyboard and mouse player's.
constexpr Row kMpGameplay[] = {{Source::kFov, 0},        {Source::kFov, 1},     Port(pr::kVehicleFov),
                               Port(pr::kLeftHanded),    Port(pr::kSplitHud),   Port(pr::kSprintButton),
                               Port(pr::kUseController), Port(pr::kUseKeyboard)};
// [acct2-ocr] 2026-11-07 The page is CONTROLLER (owner 22:22: "a controller tab in every settings menu"), with
// two of the port's rows after the game's own: SENSITIVITY LIMIT and STICK DEAD ZONE (game/menu_controller.h; the
// dead zone is the page's player's own). Ten rows fill the panel.
// [menus-native] 2026-11-24 Owner 03:26: "for cod3 please move ALL the controller specific settings under the
// controller settings sub tab." CONTROLLER has them all: the page's own STICKY AIM (6, was on AIM) and BUTTON
// PICTURES / BUTTON COLORS (the pad's buttons in prompts, were on INTERFACE) join it. Thirteen rows: past the panel's
// ten the page scrolls (game/mp/options_mp.cpp). AIM keeps the mouse's rows.
constexpr Row kMpControls[] = {Native(0), Native(1), Native(2), Native(3), Native(4),
                               Native(5), Native(6), Native(7), Native(8), {Source::kController, 0},
                               {Source::kController, 1}, Port(pr::kButtonStyle), Port(pr::kButtonColors)};
constexpr Row kMpAim[] = {Port(pr::kMouseSensitivity), Port(pr::kMouseAds), Port(pr::kInvertMouse),
                          Port(pr::kRawMouse), Port(pr::kMouseSmoothing)};
constexpr Row kMpVideo[] = {Video(vm::kResolution), Video(vm::kFrameRate),   Video(vm::kVsync),
                            Video(vm::kAntiAliasing), Video(vm::kShadows),  Video(vm::kHdTextures),
                            Video(vm::kDepthOfField), Video(vm::kMotionBlur)};
// [acct2-ocr] 2026-11-07
constexpr Row kMpAudio[] = {Port(pr::kVolume), Port(pr::kVoices)};
constexpr Row kMpInterface[] = {Port(pr::kTextLanguage), Port(pr::kKeyPrompts), Port(pr::kKeyCaps),
                                Port(pr::kColorCodes), Port(pr::kShowVersion)};  // [menus-native] buttons: CONTROLLER
// [acct2-ocr] 2026-11-21 CROSSHAIR (owner 10:43 / 10:50: the game's Options, each split-screen player, CS2's layout
// in CoD3's skin): pr::kCrosshairPage's nine rows, the page's player's own crosshair; a row free for the note.
constexpr Row kMpCrosshair[] = {Port(pr::kXhairStyle),   Port(pr::kXhairDot),   Port(pr::kXhairLength),
                                Port(pr::kXhairThickness), Port(pr::kXhairGap),   Port(pr::kXhairOutline),
                                Port(pr::kXhairColor),   Port(pr::kXhairAlpha), Port(pr::kXhairT)};
static_assert(std::size(kMpCrosshair) == std::size(pr::kCrosshairPage));

constexpr const char* kGameplayKey = "COD3_OPTIONS_GAMEPLAY";
constexpr const char* kControlsKey = "COD3_OPTIONS_CONTROLS";
constexpr const char* kAimKey = "COD3_OPTIONS_AIM";
constexpr const char* kVideoKey = "COD3_OPTIONS_VIDEO";
constexpr const char* kGameplayTitleKey = "COD3_OPTIONS_GAMEPLAY_TITLE";
constexpr const char* kControlsTitleKey = "COD3_OPTIONS_CONTROLS_TITLE";
constexpr const char* kAimTitleKey = "COD3_OPTIONS_AIM_TITLE";
constexpr const char* kVideoTitleKey = "COD3_OPTIONS_VIDEO_TITLE";
constexpr const char* kAudioKey = "COD3_OPTIONS_AUDIO";                  // [acct2-ocr] 2026-11-07
constexpr const char* kInterfaceKey = "COD3_OPTIONS_INTERFACE";          // [acct2-ocr]
constexpr const char* kAudioTitleKey = "COD3_OPTIONS_AUDIO_TITLE";       // [acct2-ocr]
constexpr const char* kInterfaceTitleKey = "COD3_OPTIONS_INTERFACE_TITLE";  // [acct2-ocr]

template <size_t N>
constexpr Page MakePage(Category c, const char* button, const char* title, const Row (&rows)[N]) {
  return {c, button, title, rows, int(N)};
}

constexpr Page kMpPause[] = {
    MakePage(Category::kGameplay, kGameplayKey, kGameplayTitleKey, kMpGameplay),
    MakePage(Category::kControls, kControlsKey, kControlsTitleKey, kMpControls),
    MakePage(Category::kAim, kAimKey, kAimTitleKey, kMpAim),
    MakePage(Category::kVideo, kVideoKey, kVideoTitleKey, kMpVideo),
    MakePage(Category::kAudio, kAudioKey, kAudioTitleKey, kMpAudio),                  // [acct2-ocr] 2026-11-07
    MakePage(Category::kInterface, kInterfaceKey, kInterfaceTitleKey, kMpInterface),  // [acct2-ocr]
    // [acct2-ocr] 2026-11-21 its keys are game/menu_port_rows.h's (their words in every language)
    MakePage(Category::kCrosshair, "COD3_PORT_XHAIR_PAGE", "COD3_PORT_XHAIR_TITLE", kMpCrosshair),
};

struct Text {
  const char* key;
  const char* text;
};
constexpr Text kTexts[] = {
    {kGameplayKey, "GAMEPLAY"},
    {kControlsKey, "CONTROLLER"},  // [acct2-ocr] 2026-11-07 was CONTROLS
    {kAimKey, "AIM"},
    {kVideoKey, "VIDEO"},
    {kGameplayTitleKey, "OPTIONS / GAMEPLAY"},
    {kControlsTitleKey, "OPTIONS / CONTROLLER"},  // [acct2-ocr] 2026-11-07
    {kAimTitleKey, "OPTIONS / AIM"},
    {kVideoTitleKey, "OPTIONS / VIDEO"},
    {kAudioKey, "AUDIO"},                             // [acct2-ocr] 2026-11-07
    {kInterfaceKey, "INTERFACE"},                     // [acct2-ocr]
    {kAudioTitleKey, "OPTIONS / AUDIO"},              // [acct2-ocr]
    {kInterfaceTitleKey, "OPTIONS / INTERFACE"},      // [acct2-ocr]
    {"COD3_PORT_XHAIR_PAGE", "CROSSHAIR"},             // [acct2-ocr] 2026-11-21 (the English; pr::Words has the rest)
    {"COD3_PORT_XHAIR_TITLE", "OPTIONS / CROSSHAIR"},  // [acct2-ocr]
};

struct Pages {
  const Page* pages;
  int count;
};

Pages PagesOf(Menu menu) {
  switch (menu) {
    case Menu::kMultiplayerPause:
      return {kMpPause, int(std::size(kMpPause))};
  }
  return {nullptr, 0};
}

}  // namespace

int PageCount(Menu menu) { return PagesOf(menu).count; }

const Page* PageAt(Menu menu, int i) {
  const Pages p = PagesOf(menu);
  return i >= 0 && i < p.count ? &p.pages[i] : nullptr;
}

int MostRows(Menu menu) {
  const Pages p = PagesOf(menu);
  int most = 0;
  for (int i = 0; i < p.count; ++i) most = std::max(most, p.pages[i].count);
  return most;
}

const char* Text(const char* key) {
  if (!key) return nullptr;
  for (const auto& t : kTexts)
    if (std::strcmp(key, t.key) == 0) return t.text;
  return nullptr;
}

}  // namespace cod3::options_pages
