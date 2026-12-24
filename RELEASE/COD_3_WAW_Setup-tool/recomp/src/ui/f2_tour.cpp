// cod3 - a test-only tour of the F2 settings window: see ui/f2_tour.h. [rexglue-native-f2] 2026-11-11 f2t1
//
// How a page is chosen: Dear ImGui keeps each tab bar's state (ImGuiContext::TabBars); setting a bar's
// NextSelectedTabId selects that tab the next time the bar is drawn, exactly as a click on it would. The F2 window's
// page scrolls in a child window called "##page" (SettingsWindow::OnDraw); SetScrollY moves it. Nothing in
// ui/hud_overlay.cpp is changed for this. Dear ImGui's internal header is the SDK's (1.92.5). Its context is
// reached through ImGui::GetCurrentContext() only, never the global GImGui, which a native Windows (MSVC ABI)
// link can't import from the runtime DLL (the same rule as game/keybinds/binds.cpp).

#include "ui/f2_tour.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>  // strtod, atoi ([acct2-main] 2026-11-28)
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

#if defined(_WIN32)
#include <process.h>  // _getpid
#else
#include <unistd.h>  // getpid
#endif

#include <imgui.h>
#include <imgui_internal.h>  // the tab bars' state and the windows' scroll

#include <rex/cvar.h>
#include <rex/logging.h>

#include "f2/f2_layout.h"  // [acct2-main] 2026-11-28 the pages' names from before (CurrentPage)
#include "game/engine.h"     // [acct2-main] 2026-11-28 cod3_test_settings: com_maxfps (Engine::SetMaxFps)

REXCVAR_DEFINE_STRING(cod3_debug_f2_tour, "", "cod3/Debug",
                      "Test only: the F2 window opens by itself and shows its pages in turn, with one log line a view, "
                      "for pictures (ui/f2_tour.h). all, or pages such as VIDEO/Resolution,CROSSHAIR; empty: off");
REXCVAR_DEFINE_INT32(cod3_debug_f2_tour_start_s, 30, "cod3/Debug",
                     "Test only: with cod3_debug_f2_tour, the seconds after the game's window appears before the tour "
                     "starts");
REXCVAR_DEFINE_INT32(cod3_debug_f2_tour_ms, 1500, "cod3/Debug",
                     "Test only: with cod3_debug_f2_tour, how long each view stays on screen (milliseconds)");
// [acct2-main] 2026-11-28 (owner 14:31: "You can change FPS within the same test. This way you can cut down the
// re-booting."): a test run changes settings at set times, as the ports' <game>_f2_test_script "set" steps do
// (f2::TestScript), so one run covers several frame rates, or a setting off and on. Each step is applied as the
// console's set would (rex::cvar::SetFlagByName: a setting that applies only at a restart doesn't change the run;
// cod3_max_fps also sets the game's com_maxfps, as F2's Frame rate row does, once the game is ready) and is logged
// with the steady clock's microseconds, to line it up with the other timed lines (the rn92a present trace).
REXCVAR_DEFINE_STRING(cod3_test_settings, "", "cod3/Debug",
                      "Test only: settings changed at seconds after the game's window appears, "
                      "\"SECONDS:SETTING=VALUE|...\" (e.g. \"60:cod3_max_fps=144|90:cod3_max_fps=0\"; "
                      "cod3_max_fps changes the game's com_maxfps too, as F2's row does); empty: none");

namespace cod3::ui::f2tour {
namespace {

using Clock = std::chrono::steady_clock;

// Every page of the F2 window in its own order: the top tab, then the subtab. A page this program doesn't have
// (cod3mp has no Aim or Movement; Server shows only on a host) is skipped after a few frames.
// [acct2-bro] 2026-11-21 the F2 pass (owner 09:01, 09:10): EMULATION's pages are VIDEO/Renderer and VIDEO/GPU
// speed-ups (Native code is on SYSTEM, Audio engine on SOUND), PERFORMANCE is SYSTEM, its logs are CONSOLE/Logs and
// reports, and GAME/Cutscenes is gone (its rows are on Prompts and View).
// [acct2-decomp] 2026-11-21 (owner 10:38) LANGUAGE after SOUND: Text, Voices and Console language were on SOUND.
// [acct2-main] 2026-11-28 the shared layout (f2/f2_layout.h; owner 09:01): SYSTEM is VIDEO/Native code, Prompts is
// INTERFACE's (with On screen and This window), and GAME/Camos is visited too.
constexpr const char* kAllPages[] = {
    "VIDEO/Display",       "VIDEO/Resolution",    "VIDEO/Frame rate",      "VIDEO/Colors",
    "VIDEO/Quality",       "VIDEO/Renderer",      "VIDEO/GPU speed-ups",   "VIDEO/Native code",
    "SOUND",               "LANGUAGE/Text",       "LANGUAGE/Voices",       "LANGUAGE/Console language",
    "GAME/View",           "GAME/Weapon",         "GAME/Camos",            "GAME/Aim",
    "GAME/Movement",       "GAME/Server",         "GAME/Player",           "CROSSHAIR",
    "CONTROLS/Mouse",      "CONTROLS/Controller", "CONTROLS/Per weapon",   "CONTROLS/Key bindings",
    "INTERFACE/Prompts",   "INTERFACE/On screen", "INTERFACE/This window", "CONSOLE/Console",
    "CONSOLE/Problems",    "CONSOLE/Logs and reports", "CONSOLE/Saved settings",
};

constexpr int kSettleFrames = 3;     // frames for a new tab or scroll to be drawn and laid out
constexpr int kGiveUpFrames = 30;    // a tab not found in this many frames: that page is skipped
constexpr int kMaxParts = 12;        // views of one page at most
constexpr float kPartStep = 0.85f;   // each view scrolls this share of the page's height (the rest overlaps)

enum class Step {
  kWaitStart,  // the start delay
  kOpen,       // the window was asked to open
  kTop,        // selecting the page's top tab
  kSub,        // selecting its subtab
  kMeasure,    // the page at its top: how many views it needs
  kShow,       // scrolling to the next view
  kHold,       // a view on screen, its log line written
  kRestore,    // the tabs selected before and every page at its top again
  kClose,      // closing the window
  kDone,
};

struct Tour {
  Step step = Step::kWaitStart;
  Clock::time_point since;          // when the current step started
  int frames = 0;                   // frames in the current step
  std::vector<std::string> pages;   // "TOP" or "TOP/Sub"
  size_t page = 0;
  int part = 0;
  int parts = 1;
  long pid = 0;
  std::unordered_map<ImGuiID, ImGuiID> selected_before;  // tab bar -> the tab it had when the tour first saw it
  std::vector<ImGuiID> pages_scrolled;                   // the page windows the tour scrolled
};

Tour* g_tour = nullptr;     // made on the first Tick when the setting is on
bool g_checked = false;     // the setting was read (once: the tour runs once a start)

void Go(Step step) {
  g_tour->step = step;
  g_tour->since = Clock::now();
  g_tour->frames = 0;
}

double MsInStep() {
  return std::chrono::duration<double, std::milli>(Clock::now() - g_tour->since).count();
}

// The visible part of a tab's label ("Problems (2)###problems" -> "Problems (2)").
std::string TabName(ImGuiTabBar* bar, const ImGuiTabItem& tab) {
  if (tab.NameOffset < 0) return {};
  const char* name = bar->TabsNames.c_str() + tab.NameOffset;
  const char* hash = std::strstr(name, "##");
  return hash ? std::string(name, hash) : std::string(name);
}

// Whether a tab bar was drawn in the last frame (one of its tabs was).
bool ShownLastFrame(ImGuiTabBar* bar) {
  const int last = ImGui::GetCurrentContext()->FrameCount - 1;
  for (const ImGuiTabItem& tab : bar->Tabs)
    if (tab.LastFrameVisible >= last) return true;
  return false;
}

// Each shown tab bar's selected tab, kept the first time the tour sees the bar (before it changes anything there).
void NoteSelections() {
  ImGuiContext& g = *ImGui::GetCurrentContext();
  for (int n = 0; n < g.TabBars.GetMapSize(); ++n) {
    ImGuiTabBar* bar = g.TabBars.TryGetMapData(n);
    if (!bar || !ShownLastFrame(bar) || g_tour->selected_before.count(bar->ID)) continue;
    g_tour->selected_before[bar->ID] = bar->SelectedTabId;
  }
}

// Selects the tab called `name` in the tab bar drawn last frame that has one: the exact name first, else the first
// whose name starts with it ("Problems" for "Problems (2)"). False when no shown bar has it.
bool SelectTab(const std::string& name) {
  ImGuiContext& g = *ImGui::GetCurrentContext();
  ImGuiTabBar* found_bar = nullptr;
  ImGuiID found_tab = 0;
  for (int pass = 0; pass < 2 && !found_bar; ++pass) {
    for (int n = 0; n < g.TabBars.GetMapSize() && !found_bar; ++n) {
      ImGuiTabBar* bar = g.TabBars.TryGetMapData(n);
      if (!bar || !ShownLastFrame(bar)) continue;
      for (const ImGuiTabItem& tab : bar->Tabs) {
        const std::string label = TabName(bar, tab);
        const bool match = pass == 0 ? label == name : label.rfind(name, 0) == 0;
        if (match) {
          found_bar = bar;
          found_tab = tab.ID;
          break;
        }
      }
    }
  }
  if (!found_bar) return false;
  found_bar->NextSelectedTabId = found_tab;
  return true;
}

// The F2 window (its id is "###cod3_settings" in SettingsWindow::OnDraw, whatever its title).
ImGuiWindow* SettingsImGuiWindow() { return ImGui::FindWindowByName("###cod3_settings"); }

// The F2 window's scrolling page drawn last frame (BeginChild("##page"); one such child per top tab).
ImGuiWindow* PageWindow() {
  ImGuiWindow* settings = SettingsImGuiWindow();
  if (!settings) return nullptr;
  for (ImGuiWindow* w : ImGui::GetCurrentContext()->Windows)
    if (w != settings && w->WasActive && w->RootWindow == settings && std::strstr(w->Name, "/##page_")) return w;
  return nullptr;
}

// The window that scrolls on the current page: the page itself, or, when the page fits and a column inside it scrolls
// by itself (CROSSHAIR's settings beside its preview, "##crosshair_settings"), that column, the one with the most to
// scroll. [rexglue-native-f2] 2026-11-11 f2t3
ImGuiWindow* ScrollWindow() {
  ImGuiWindow* page = PageWindow();
  if (!page || page->ScrollMax.y > 1.0f) return page;
  ImGuiWindow* best = page;
  for (ImGuiWindow* w : ImGui::GetCurrentContext()->Windows)
    if (w->WasActive && w->ParentWindow == page && w->ScrollMax.y > best->ScrollMax.y) best = w;
  return best;
}

void ScrollPage(ImGuiWindow* page, float y) {
  ImGui::SetScrollY(page, y);
  if (std::find(g_tour->pages_scrolled.begin(), g_tour->pages_scrolled.end(), page->ID) ==
      g_tour->pages_scrolled.end())
    g_tour->pages_scrolled.push_back(page->ID);
}

std::string TopOf(const std::string& page) { return page.substr(0, page.find('/')); }
std::string SubOf(const std::string& page) {
  const size_t slash = page.find('/');
  return slash == std::string::npos ? std::string() : page.substr(slash + 1);
}

void NextPage() {
  if (ImGuiWindow* page = PageWindow()) ScrollPage(page, 0.0f);  // each page left at its top again
  if (ImGuiWindow* inner = ScrollWindow()) ScrollPage(inner, 0.0f);  // and its scrolling column (f2t3)
  ++g_tour->page;
  Go(g_tour->page < g_tour->pages.size() ? Step::kTop : Step::kRestore);
}

// The page list from the setting: "all", or names separated by commas.
std::vector<std::string> ParsePages(const std::string& text) {
  std::vector<std::string> pages;
  if (text == "all") {
    for (const char* p : kAllPages) pages.emplace_back(p);
    return pages;
  }
  size_t start = 0;
  while (start <= text.size()) {
    size_t comma = text.find(',', start);
    if (comma == std::string::npos) comma = text.size();
    std::string page = text.substr(start, comma - start);
    while (!page.empty() && page.front() == ' ') page.erase(page.begin());
    while (!page.empty() && page.back() == ' ') page.pop_back();
    if (!page.empty()) {
      // [acct2-main] 2026-11-28 "PERFORMANCE/...", "SYSTEM", "LOGS/...": the page those rows are on now (a subtab
      // that is gone is skipped as any tab not found is)
      const size_t slash = page.find('/');
      const std::string top = page.substr(0, slash);
      const std::string now = f2::layout::CurrentPage(top.c_str());
      if (now != top) {
        const std::string was = page;
        page = now + (slash == std::string::npos ? std::string() : page.substr(slash));
        REXLOG_INFO("cod3: f2 tour: {} is {} now", was, page);
      }
      pages.push_back(page);
    }
    start = comma + 1;
  }
  return pages;
}

// [acct2-main] 2026-11-28 cod3_test_settings: its steps in time order as written, and the first UI frame's time
struct SettingStep {
  double seconds;
  std::string name, value;
};
std::vector<SettingStep>* g_setting_steps = nullptr;  // null: none (lives until the program ends, a test setting)
size_t g_setting_next = 0;
Clock::time_point g_setting_first{};
bool g_settings_checked = false;

void TickSettings() {
  if (!g_settings_checked) {
    g_settings_checked = true;
    const std::string text = REXCVAR_GET(cod3_test_settings);
    if (text.empty()) return;  // none: never anything more
    auto* steps = new std::vector<SettingStep>();
    size_t start = 0;
    while (start < text.size()) {
      size_t end = text.find('|', start);
      if (end == std::string::npos) end = text.size();
      const std::string entry = text.substr(start, end - start);
      start = end + 1;
      const size_t colon = entry.find(':');
      const size_t equals = entry.find('=', colon == std::string::npos ? 0 : colon);
      if (colon == std::string::npos || colon == 0 || equals == std::string::npos || equals <= colon + 1) {
        REXLOG_WARN("cod3: test settings: step '{}' isn't SECONDS:SETTING=VALUE, left out", entry);
        continue;
      }
      steps->push_back({std::strtod(entry.c_str(), nullptr), entry.substr(colon + 1, equals - colon - 1),
                        entry.substr(equals + 1)});
    }
    g_setting_steps = steps;
    g_setting_first = Clock::now();
    REXLOG_INFO("cod3: test settings: {} steps", steps->size());
  }
  if (!g_setting_steps) return;
  const Clock::time_point now = Clock::now();
  const double since = std::chrono::duration<double>(now - g_setting_first).count();
  while (g_setting_next < g_setting_steps->size() && since >= (*g_setting_steps)[g_setting_next].seconds) {
    const SettingStep& step = (*g_setting_steps)[g_setting_next];
    if (step.name == "cod3_max_fps") {
      // As F2's Frame rate row (ui/hud_overlay.cpp): the setting is what the game starts with, the game's own
      // com_maxfps is what it runs at, so both change. Before the game is ready the step waits.
      auto& engine = cod3::Engine::Get();
      if (!engine.GameReady()) break;
      engine.SetMaxFps(std::atoi(step.value.c_str()));
    }
    ++g_setting_next;
    const bool ok = rex::cvar::SetFlagByName(step.name, step.value);
    const long long us =
        std::chrono::duration_cast<std::chrono::microseconds>(now.time_since_epoch()).count();
    REXLOG_INFO("cod3: test setting at {:.1f} s (steady {} us): {} = {} ({})", since, us, step.name,
                rex::cvar::GetFlagByName(step.name), ok ? "set" : "refused");
  }
}

}  // namespace

void Tick(const std::function<void()>& toggle, bool open) {
  TickSettings();  // [acct2-main] 2026-11-28 cod3_test_settings, whether or not a tour runs
  if (!g_checked) {
    g_checked = true;
    const std::string text = REXCVAR_GET(cod3_debug_f2_tour);
    if (text.empty()) return;  // off: never anything more
    g_tour = new Tour();       // lives until the program ends (a test setting, a few bytes)
    g_tour->pages = ParsePages(text);
#if defined(_WIN32)
    g_tour->pid = static_cast<long>(_getpid());
#else
    g_tour->pid = static_cast<long>(getpid());
#endif
    Go(Step::kWaitStart);
    REXLOG_INFO("cod3: f2 tour: {} pages, starting in {} s (pid {})", g_tour->pages.size(),
                REXCVAR_GET(cod3_debug_f2_tour_start_s), g_tour->pid);
  }
  if (!g_tour || g_tour->step == Step::kDone || !ImGui::GetCurrentContext()) return;
  ++g_tour->frames;
  Tour& t = *g_tour;
  // Closed by someone else while touring: stop.
  if (!open && t.step != Step::kWaitStart && t.step != Step::kOpen && t.step != Step::kClose) {
    REXLOG_INFO("cod3: f2 tour: the window was closed, the tour stops (pid {})", t.pid);
    Go(Step::kDone);
    return;
  }
  if (open && t.step != Step::kWaitStart) NoteSelections();
  switch (t.step) {
    case Step::kWaitStart:
      if (MsInStep() < 1000.0 * std::max(0, static_cast<int>(REXCVAR_GET(cod3_debug_f2_tour_start_s)))) return;
      if (!open) toggle();
      Go(Step::kOpen);
      return;
    case Step::kOpen:
      if (open && SettingsImGuiWindow() && SettingsImGuiWindow()->WasActive && t.frames > kSettleFrames) {
        const ImVec2 size = SettingsImGuiWindow()->Size;
        const ImVec2 screen = ImGui::GetIO().DisplaySize;
        REXLOG_INFO("cod3: f2 tour: start, window {:.0f}x{:.0f} on {:.0f}x{:.0f} (pid {})", size.x, size.y, screen.x,
                    screen.y, t.pid);
        Go(Step::kTop);
      } else if (MsInStep() > 10000.0) {
        REXLOG_INFO("cod3: f2 tour: the window didn't open, the tour stops (pid {})", t.pid);
        Go(Step::kDone);
      }
      return;
    case Step::kTop:
    case Step::kSub: {
      const std::string& page = t.pages[t.page];
      const std::string name = t.step == Step::kTop ? TopOf(page) : SubOf(page);
      if (t.step == Step::kSub && name.empty()) {
        Go(Step::kMeasure);
        return;
      }
      if (t.frames == 1 || t.frames % 5 == 0) {  // asked again now and then: a tab bar may appear a frame later
        if (SelectTab(name) && t.frames >= kSettleFrames) {
          Go(t.step == Step::kTop ? Step::kSub : Step::kMeasure);
          return;
        }
      }
      if (t.frames > kGiveUpFrames) {
        REXLOG_INFO("cod3: f2 tour: {} not found, skipped (pid {})", page, t.pid);
        NextPage();
      }
      return;
    }
    case Step::kMeasure: {
      ImGuiWindow* page = ScrollWindow();  // the page, or the column on it that scrolls (f2t3)
      if (t.frames == 1) {
        if (ImGuiWindow* settings = SettingsImGuiWindow()) ImGui::SetScrollY(settings, 0.0f);
        if (ImGuiWindow* whole = PageWindow()) ScrollPage(whole, 0.0f);
        if (page) ScrollPage(page, 0.0f);
        return;
      }
      if (t.frames < kSettleFrames + 2) return;
      t.parts = 1;
      if (page) {
        const float view = page->InnerRect.GetHeight();
        const float max = page->ScrollMax.y;
        if (view > 1.0f && max > 1.0f)
          t.parts = std::min(kMaxParts, 1 + static_cast<int>(std::ceil(max / (view * kPartStep))));
      }
      t.part = 0;
      Go(Step::kShow);
      return;
    }
    case Step::kShow: {
      ImGuiWindow* page = ScrollWindow();  // (f2t3)
      if (t.frames == 1 && page && t.part > 0) {
        const float view = page->InnerRect.GetHeight();
        ScrollPage(page, std::min(page->ScrollMax.y, t.part * view * kPartStep));
      }
      if (t.frames < kSettleFrames) return;
      REXLOG_INFO("cod3: f2 tour: {} part {} of {} (pid {})", t.pages[t.page], t.part + 1, t.parts, t.pid);
      Go(Step::kHold);
      return;
    }
    case Step::kHold:
      if (MsInStep() < std::max(200, static_cast<int>(REXCVAR_GET(cod3_debug_f2_tour_ms)))) return;
      if (++t.part < t.parts) {
        Go(Step::kShow);
      } else {
        NextPage();
      }
      return;
    case Step::kRestore: {
      if (t.frames == 1) {
        // The tabs selected before the tour, each applied the next time its bar is drawn (a subtab bar of a page
        // that isn't shown keeps it until that page is opened), and every page the tour scrolled at its top.
        ImGuiContext& g = *ImGui::GetCurrentContext();
        for (const auto& [bar_id, tab_id] : t.selected_before)
          if (ImGuiTabBar* bar = g.TabBars.GetByKey(bar_id)) bar->NextSelectedTabId = tab_id;
        for (ImGuiID id : t.pages_scrolled)
          if (ImGuiWindow* w = ImGui::FindWindowByID(id)) ImGui::SetScrollY(w, 0.0f);
        if (ImGuiWindow* settings = SettingsImGuiWindow()) ImGui::SetScrollY(settings, 0.0f);
      }
      if (t.frames < kSettleFrames + 2) return;
      Go(Step::kClose);
      if (open) toggle();
      return;
    }
    case Step::kClose:
      if (!open || MsInStep() > 5000.0) {
        REXLOG_INFO("cod3: f2 tour: done (pid {})", t.pid);
        Go(Step::kDone);
      }
      return;
    case Step::kDone:
      return;
  }
}

}  // namespace cod3::ui::f2tour
