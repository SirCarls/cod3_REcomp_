// f2 - the F2 settings window's pages and subtabs: the same names, in the same order, in every game. [acct2-main]
//
// Owner 2026-11-28 09:01: "Please start checking ALL F2 menu's for layout inconsistencies across games. Consider Cod3
// the "MASTER"". Call of Duty 3's window (ui/hud_overlay.cpp), the shared window of the ReXGlue ports (f2_window.h),
// Big Red One's (bro/src/f2/) and Finest Hour's (fh/src/f2/) all take their page and subtab names from here, so they
// can't drift apart again. A game leaves out a page or a subtab it has nothing for; it never renames or reorders one.
// What belongs on each: dev/agents/acct2-main/F2-LAYOUT-AUDIT.md, section 3.
//
// Header only and C++17, so the games built without the rexglue SDK (Big Red One, Finest Hour) use it as they are.
#pragma once

namespace f2::layout {

// ------------------------------------------------------------------------------------------------- the pages
// Left to right. SYSTEM, PERFORMANCE and EMULATION are gone: their rows are in VIDEO (Frame rate, Renderer, GPU
// speed-ups, Native code), SOUND (Audio engine) and CONSOLE (Logs and reports).
inline constexpr const char kVideo[] = "VIDEO";
inline constexpr const char kSound[] = "SOUND";
inline constexpr const char kLanguage[] = "LANGUAGE";
inline constexpr const char kGame[] = "GAME";
inline constexpr const char kCrosshair[] = "CROSSHAIR";
inline constexpr const char kControls[] = "CONTROLS";
inline constexpr const char kInterface[] = "INTERFACE";
inline constexpr const char kConsole[] = "CONSOLE";

inline constexpr const char* const kPages[] = {kVideo,     kSound,    kLanguage,  kGame,
                                               kCrosshair, kControls, kInterface, kConsole};

// The pages' names before 2026-11-28, for test scripts and notes written then: the page each one's rows are on now.
// f2::TestScript's "page" step and Call of Duty 3's F2 tour (ui/f2_tour.cpp) take them, and log what they took.
struct RetiredPage {
  const char* was;
  const char* now;
};
inline constexpr RetiredPage kRetiredPages[] = {
    {"SYSTEM", kVideo},  {"PERFORMANCE", kVideo}, {"EMULATION", kVideo},
    {"LOGS", kConsole},  {"DVARS", kConsole},
};
constexpr bool SameName(const char* a, const char* b) {
  while (*a && *a == *b) ++a, ++b;
  return *a == *b;
}
// `label` itself, or the page a retired name's rows went to.
constexpr const char* CurrentPage(const char* label) {
  for (const RetiredPage& r : kRetiredPages)
    if (SameName(label, r.was)) return r.now;
  return label;
}

// ------------------------------------------------------------------------------------------------- the subtabs
namespace video {
inline constexpr const char kDisplay[] = "Display";        // the window, the monitor, V-Sync, black bars
inline constexpr const char kResolution[] = "Resolution";  // what is drawn, its size and shape
inline constexpr const char kFrameRate[] = "Frame rate";   // the limit, the counter, what a frame costs
inline constexpr const char kColors[] = "Colors";          // color space, HDR, gamma and brightness
inline constexpr const char kQuality[] = "Quality";        // anti-aliasing, scaling, textures, shadows, effects
inline constexpr const char kRenderer[] = "Renderer";      // the native renderer or the GPU emulation, and its rows
inline constexpr const char kSpeedups[] = "GPU speed-ups";
// The CPU's side: how the game's threads wait, which of its code runs as native PC code (owner 2026-11-28 09:01: "put
// those options within emulation under native tab").
inline constexpr const char kNativeCode[] = "Native code";
}  // namespace video

// SOUND has no subtabs, only these two sections.
namespace sound {
inline constexpr const char kOutput[] = "Output";             // volume, device, speakers, mute
inline constexpr const char kAudioEngine[] = "Audio engine";  // native sound code, the sound chip's emulation
}  // namespace sound

namespace language {
inline constexpr const char kText[] = "Text";
inline constexpr const char kVoices[] = "Voices";
inline constexpr const char kConsoleLanguage[] = "Console language";
}  // namespace language

namespace game {
inline constexpr const char kView[] = "View";          // field of view, vehicles, cutscene bars
inline constexpr const char kWeapon[] = "Weapon";      // where the weapon sits, left-handed
inline constexpr const char kCamos[] = "Camos";
inline constexpr const char kAim[] = "Aim";            // aim assist
inline constexpr const char kMovement[] = "Movement";
inline constexpr const char kOptions[] = "Options";    // title update fixes, the game's own gameplay switches
inline constexpr const char kServer[] = "Server";      // the host's rows
inline constexpr const char kPlayer[] = "Player";      // names
}  // namespace game

namespace controls {
inline constexpr const char kMouse[] = "Mouse";
inline constexpr const char kController[] = "Controller";  // sticks, vibration, buttons, Use hold, controller order
inline constexpr const char kPerWeapon[] = "Per weapon";
inline constexpr const char kKeyBindings[] = "Key bindings";
}  // namespace controls

// INTERFACE (not "interface": Windows' headers define that word as a macro).
namespace ui {
inline constexpr const char kPrompts[] = "Prompts";        // button prompts, key caps, cutscene skipping
inline constexpr const char kOnScreen[] = "On screen";     // the HUD's switches, hints, the version number
inline constexpr const char kThisWindow[] = "This window";  // theme, text size, opacity, Back + Start
}  // namespace ui

namespace console {
inline constexpr const char kConsole[] = "Console";
// The Problems subtab's name carries its count (f2_console.h ProblemsTabLabel).
inline constexpr const char kLogsAndReports[] = "Logs and reports";
inline constexpr const char kSavedSettings[] = "Saved settings";
inline constexpr const char kDvars[] = "Dvars";  // every setting the game made (Big Red One)
}  // namespace console

}  // namespace f2::layout
