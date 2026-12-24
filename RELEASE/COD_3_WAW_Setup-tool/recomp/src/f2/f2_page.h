// f2 - what a page of the F2 settings window gets, and the subtab bar under a page's tab. [acct2-main] 2026-11-28
//
// One copy for every game (owner 2026-11-28 09:01: "look for band-aid fixes we have, and see if we can just implement
// a better system"): f2_window.h, Big Red One's window and Finest Hour's window each had their own PageContext, and no
// game but Call of Duty 3 had subtabs. The names of the pages and subtabs are in f2_layout.h.
//
// Needs only Dear ImGui and the standard library, so the games built without the rexglue SDK use it too; the subtab bar
// is in f2_rows.cpp, which every game builds.
#pragma once

#include <functional>
#include <initializer_list>

namespace f2 {

// What a page's rows tell the window.
struct PageContext {
  bool dirty = false;     // something changed since the last save
  bool restart = false;   // a change takes effect at the next start
  bool save_now = false;  // a row asks to be saved at once (the sound output, the display, as Call of Duty 3's)
};

// One subtab: its name (f2_layout.h) and its rows. One without rows (draw empty) isn't shown, so a game passes every
// subtab of the page in f2_layout.h's order and leaves empty the ones it has nothing for.
struct SubTab {
  const char* label;
  std::function<void(PageContext&)> draw;
};

// Call of Duty 3's subtab bar under the page's tab. `id` keeps each page's choice ("##video_views").
void DrawSubTabs(const char* id, PageContext& c, std::initializer_list<SubTab> tabs);

// [waw-decomp/bro1] 2026-12-01 test steps for the screenshot runs: pick the n-th shown subtab of the page drawn next,
// scroll that page to a fraction (0 top, 1 bottom), and how many subtabs the last bar showed. Used once, then cleared.
void TestSelectSubTab(int index);
void TestScrollPage(float fraction);
int TestSubTabCount();

// [menus-native] 2026-12-01 the window's frame, Call of Duty 3's (ui/hud_overlay.cpp SettingsWindow::OnDraw), for the
// games that draw their own window (Big Red One, Finest Hour): the title in bold, a bold tab per page that scrolls when
// the window is narrow, the page scrolling under the tabs, and the Save row at the bottom. In f2_rows.cpp.
struct WindowPage {
  const char* label;  // f2_layout.h's page name
  void (*draw)(PageContext&);
};
struct WindowFrame {
  const char* title = "";      // "CALL OF DUTY: FINEST HOUR  \xC2\xB7  SETTINGS###fh_settings" (Begin's label and id)
  const WindowPage* pages = nullptr;
  int page_count = 0;
  int wanted_page = -1;        // a page to select this frame (LB / RB, a test), or -1
  PageContext* context = nullptr;
  const char* status = "";     // "Saved to fh.toml" or why it wasn't
  const char* hint = "";       // the closing hint, after the status
};
struct WindowResult {
  bool keep_open = true;  // false once its close box was clicked
  bool save = false;      // the Save button
  int page = -1;          // the page shown
};
WindowResult DrawWindowFrame(const WindowFrame& frame);

}  // namespace f2
