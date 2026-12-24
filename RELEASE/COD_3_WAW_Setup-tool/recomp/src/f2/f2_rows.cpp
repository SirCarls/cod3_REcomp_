// f2 - the rows of the F2 settings window (see f2_rows.h). [f2-menus]
//
// Written after Call of Duty 3's CvarCombo, CvarCheckbox, Help, ResetButton and ResetSettings
// (recomp/src/ui/hud_overlay.cpp), so a row behaves the same in every game.

#include "f2/f2_rows.h"
#include "f2/f2_page.h"  // [acct2-main] 2026-11-28 DrawSubTabs
#include "f2/f2_theme.h"  // [menus-native] 2026-12-01 DrawWindowFrame: BoldFont, the warning color

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include <imgui.h>

#include <rex/cvar.h>
// [waw-decomp] 2026-12-08 the test steps' log lines (TestPick, the "subtab" step) through the SDK's logging only where
// rex/cvar.h is the SDK's own. Finest Hour and Big Red One build these rows with a stand-in rex/cvar.h (fh/src/f2/shim,
// bro/src/f2/shim) and have no rex/logging.h: the SDK's header defines REXCVAR_DEFINE_BOOL, Finest Hour's doesn't,
// and Big Red One's defines it through REXCVAR_SHIM_DEFINE. Elsewhere the lines are left out (no test steps there).
#if defined(REXCVAR_DEFINE_BOOL) && !defined(REXCVAR_SHIM_DEFINE)
#include <rex/logging.h>
#define F2_TEST_LOG_INFO(...) REXLOG_INFO(__VA_ARGS__)
#define F2_TEST_LOG_WARN(...) REXLOG_WARN(__VA_ARGS__)
#else
#define F2_TEST_LOG_INFO(...) static_cast<void>(0)
#define F2_TEST_LOG_WARN(...) static_cast<void>(0)
#endif

#include "ui/slider_box.h"  // Call of Duty 3's slider with a number box (header only, Dear ImGui alone)

namespace f2 {

// True when a change to `name` only takes effect at the next start: the row says so, or the setting is registered
// as needing a restart. [acct2-main] 2026-11-28 not file-local any more (f2_rows.h): a row that sets two settings
// (CONTROLS > Mouse aim) uses the same rule.
bool NeedsRestart(const char* name, Applies applies) {
  if (applies == Applies::kAfterRestart) return true;
  const auto* info = rex::cvar::GetFlagInfo(name);
  return info && info->lifecycle != rex::cvar::Lifecycle::kHotReload;
}

void Changed(const char* name, Applies applies, bool* restart) {
  if (restart && NeedsRestart(name, applies)) *restart = true;
}

namespace {

// A row for a setting this build doesn't have: its label, greyed out, so the page keeps its shape.
void Missing(const char* label) {
  ImGui::BeginDisabled();
  ImGui::TextUnformatted(label);
  ImGui::SameLine();
  ImGui::TextDisabled("(not in this build)");
  ImGui::EndDisabled();
}

}  // namespace

bool Has(const char* name) { return rex::cvar::GetFlagInfo(name) != nullptr; }

std::string Get(const char* name) { return rex::cvar::GetFlagByName(name); }

bool GetBool(const char* name) {
  const std::string v = Get(name);
  return v == "true" || v == "1";
}

int GetInt(const char* name, int fallback) {
  const std::string v = Get(name);
  return v.empty() ? fallback : std::atoi(v.c_str());
}

double GetDouble(const char* name, double fallback) {
  const std::string v = Get(name);
  return v.empty() ? fallback : std::strtod(v.c_str(), nullptr);
}

bool TakeTestPick(const char* name, std::string* value);  // [waw-decomp] 2026-12-08 menus batch (below)

bool Check(const char* label, const char* name, Applies applies, bool* restart) {
  if (!Has(name)) {
    Missing(label);
    return false;
  }
  bool v = GetBool(name);
  if (std::string want; TakeTestPick(name, &want)) {  // [waw-decomp] 2026-12-08 menus batch: a "pick" step here too
    const bool to = want == "true" || want == "1";
    const bool was = v;
    if (to != v) {
      rex::cvar::SetFlagByName(name, to ? "true" : "false");
      Changed(name, applies, restart);
    }
    F2_TEST_LOG_INFO("f2: test step: picked {} \"{}\" for {} (now {}){}", label, want, name, Get(name),
                to == was ? ", it was already" : "");
    if (to != was) return true;
  }
  if (!ImGui::Checkbox(label, &v)) return false;
  rex::cvar::SetFlagByName(name, v ? "true" : "false");
  Changed(name, applies, restart);
  return true;
}

// [waw-decomp] 2026-12-07 menus batch: one pending "pick" step (UI thread only: the test script runs in the overlay's
// frame).
namespace {
std::string g_test_pick_name;
std::string g_test_pick_value;
}  // namespace

std::string g_test_subtab;

void TestPick(const std::string& name, const std::string& value) {
  g_test_pick_name = name;
  g_test_pick_value = value;
}

void TestSubTab(const std::string& label) { g_test_subtab = label; }

bool TakeTestPick(const char* name, std::string* value) {
  if (g_test_pick_name.empty() || g_test_pick_name != name) return false;
  *value = g_test_pick_value;
  g_test_pick_name.clear();
  return true;
}

bool Choice(const char* label, const char* name, const char* const* values, const char* const* names, int count,
            Applies applies, bool* restart) {
  if (!Has(name)) {
    Missing(label);
    return false;
  }
  // Only the values this build accepts (a setting with a list of allowed values).
  const auto* info = rex::cvar::GetFlagInfo(name);
  std::vector<int> shown;
  for (int i = 0; i < count; ++i) {
    if (info && info->constraints.HasAllowedValues()) {
      const auto& allowed = info->constraints.allowed_values;
      if (std::find(allowed.begin(), allowed.end(), values[i]) == allowed.end()) continue;
    }
    shown.push_back(i);
  }
  if (shown.empty()) return false;

  const std::string current = Get(name);
  int index = -1;
  for (size_t j = 0; j < shown.size(); ++j)
    if (current == values[shown[j]]) index = static_cast<int>(j);
  // A value set elsewhere (the console, the setup tool, the command line) that isn't one of the choices is shown
  // as it is instead of as the first choice.
  const std::string other = "Other: " + current;
  const char* preview = index >= 0 ? names[shown[index]] : other.c_str();
  bool changed = false;
  if (!g_test_pick_name.empty() && g_test_pick_name == name) {  // [waw-decomp] 2026-12-07 menus batch
    const std::string want = g_test_pick_value;
    g_test_pick_name.clear();
    bool found = false;
    for (size_t j = 0; j < shown.size() && !found; ++j) {
      if (want != values[shown[j]]) continue;
      found = true;
      if (static_cast<int>(j) != index) {
        rex::cvar::SetFlagByName(name, values[shown[j]]);
        Changed(name, applies, restart);
        changed = true;
      }
    }
    if (found)
      F2_TEST_LOG_INFO("f2: test step: picked {} \"{}\" for {} (now {}){}", label, want, name, Get(name),
                  changed ? "" : ", it was already");
    else
      F2_TEST_LOG_WARN("f2: test step: {} has no {} in its list", name, want);
  }
  if (ImGui::BeginCombo(label, preview)) {
    for (size_t j = 0; j < shown.size(); ++j) {
      const bool selected = static_cast<int>(j) == index;
      if (ImGui::Selectable(names[shown[j]], selected) && !selected) {
        rex::cvar::SetFlagByName(name, values[shown[j]]);
        Changed(name, applies, restart);
        changed = true;
      }
      if (selected) ImGui::SetItemDefaultFocus();
    }
    ImGui::EndCombo();
  }
  return changed;
}

bool SliderInt(const char* label, const char* name, int min, int max, const char* format, Applies applies,
               bool* restart) {
  if (!Has(name)) {
    Missing(label);
    return false;
  }
  int v = std::clamp(GetInt(name, min), min, max);
  if (!cod3::ui::SliderIntBox(label, &v, min, max, format)) return false;
  rex::cvar::SetFlagByName(name, std::to_string(v));
  Changed(name, applies, restart);
  return true;
}

bool SliderDouble(const char* label, const char* name, double min, double max, const char* format, Applies applies,
                  bool* restart) {
  if (!Has(name)) {
    Missing(label);
    return false;
  }
  float v = static_cast<float>(std::clamp(GetDouble(name, min), min, max));
  if (!cod3::ui::SliderFloatBox(label, &v, static_cast<float>(min), static_cast<float>(max), format)) return false;
  char text[32];
  std::snprintf(text, sizeof(text), "%.4f", static_cast<double>(v));
  rex::cvar::SetFlagByName(name, text);
  Changed(name, applies, restart);
  return true;
}

bool SliderPercent(const char* label, const char* name, double max, Applies applies, bool* restart) {
  if (!Has(name)) {
    Missing(label);
    return false;
  }
  float v = static_cast<float>(std::clamp(GetDouble(name, max), 0.0, max) * 100.0);
  if (!cod3::ui::SliderFloatBox(label, &v, 0.0f, static_cast<float>(max * 100.0), "%.0f%%")) return false;
  char text[32];
  std::snprintf(text, sizeof(text), "%.4f", static_cast<double>(v) / 100.0);
  rex::cvar::SetFlagByName(name, text);
  Changed(name, applies, restart);
  return true;
}

bool TextRow(const char* label, const char* name, bool* restart) {
  if (!Has(name)) {
    Missing(label);
    return false;
  }
  // Each row keeps its own buffer while it is being typed into; otherwise it shows the setting's value.
  ImGui::PushID(name);
  char buffer[128];
  const std::string current = Get(name);
  std::snprintf(buffer, sizeof(buffer), "%s", current.c_str());
  ImGui::InputText(label, buffer, sizeof(buffer));
  bool changed = false;
  if (ImGui::IsItemDeactivatedAfterEdit() && current != buffer) {
    rex::cvar::SetFlagByName(name, buffer);
    Changed(name, Applies::kAtOnce, restart);
    changed = true;
  }
  ImGui::PopID();
  return changed;
}

void Help(const char* text) {
  ImGui::PushTextWrapPos(0.0f);
  ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
  ImGui::TextUnformatted(text);
  ImGui::PopStyleColor();
  ImGui::PopTextWrapPos();
  ImGui::Spacing();
}

bool ResetButton(const char* id, const char* what) {
  char label[128], title[96];
  std::snprintf(label, sizeof(label), "Reset %s to defaults##%s", what, id);
  std::snprintf(title, sizeof(title), "Reset to defaults##%s", id);
  const float w = ImGui::CalcTextSize(label, nullptr, true).x + ImGui::GetStyle().FramePadding.x * 2.0f;
  ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), ImGui::GetContentRegionMax().x - w));
  if (ImGui::SmallButton(label)) ImGui::OpenPopup(title);
  bool confirmed = false;
  if (ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
    ImGui::Text("Put the %s back to their defaults?", what);
    ImGui::TextDisabled("Nothing else changes.");
    if (ImGui::Button("Reset")) {
      confirmed = true;
      ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
  }
  return confirmed;
}

// [acct2-main] 2026-11-28 Call of Duty 3's subtab bar, for every game (f2_page.h). A subtab without rows is left out.
// [waw-decomp/bro1] 2026-12-01 test steps (f2_page.h): set by a screenshot run, used by the next bar / page, cleared.
namespace {
int g_test_subtab_index = -1;
float g_test_scroll = -1.0f;
int g_test_subtab_count = 0;
}  // namespace

void TestSelectSubTab(int index) { g_test_subtab_index = index; }
void TestScrollPage(float fraction) { g_test_scroll = fraction; }
int TestSubTabCount() { return g_test_subtab_count; }

void DrawSubTabs(const char* id, PageContext& c, std::initializer_list<SubTab> tabs) {
  if (!ImGui::BeginTabBar(id)) return;
  int shown = 0;
  const int wanted = g_test_subtab_index;
  g_test_subtab_index = -1;
  for (const SubTab& tab : tabs) {
    if (!tab.draw) continue;
    ImGuiTabItemFlags flags = shown++ == wanted ? ImGuiTabItemFlags_SetSelected : 0;
    // [waw-decomp] 2026-12-07 menus batch: the test script's "subtab" step selects it once
    if (!g_test_subtab.empty() && g_test_subtab == tab.label) {
      flags = ImGuiTabItemFlags_SetSelected;
      g_test_subtab.clear();
      F2_TEST_LOG_INFO("f2: test step: subtab {}", tab.label);
    }
    if (!ImGui::BeginTabItem(tab.label, nullptr, flags)) continue;
    tab.draw(c);
    ImGui::EndTabItem();
  }
  ImGui::EndTabBar();
  g_test_subtab_count = shown;
}

// [menus-native] 2026-12-01 Call of Duty 3's SettingsWindow::OnDraw frame, line for line (f2_page.h).
WindowResult DrawWindowFrame(const WindowFrame& f) {
  WindowResult r;
  ImGuiIO& io = ImGui::GetIO();
  const float fs = ImGui::GetStyle().FontSizeBase;
  ImGui::SetNextWindowSize(ImVec2(std::min(fs * 48.0f, io.DisplaySize.x * 0.9f),
                                  std::min(fs * 40.0f, io.DisplaySize.y * 0.85f)),
                           ImGuiCond_FirstUseEver);
  ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f), ImGuiCond_FirstUseEver,
                          ImVec2(0.5f, 0.5f));
  // The window takes the keyboard and the controller when it opens (it wasn't drawn the frame before).
  static int last_frame = -2;
  if (ImGui::GetFrameCount() != last_frame + 1) ImGui::SetNextWindowFocus();
  last_frame = ImGui::GetFrameCount();
  // The title (bold, capitals like the games' menus) is drawn by Begin, so the bold font is pushed around it only.
  ImGui::PushFont(BoldFont(), 0.0f);
  const bool shown = ImGui::Begin(f.title, &r.keep_open, ImGuiWindowFlags_NoCollapse);
  ImGui::PopFont();
  if (shown) {
    // Tab labels in the bold font; their pages in the regular one.
    ImGui::PushFont(BoldFont(), 0.0f);
    if (ImGui::BeginTabBar("##tabs", ImGuiTabBarFlags_FittingPolicyScroll)) {
      for (int i = 0; i < f.page_count; ++i) {
        const WindowPage& page = f.pages[i];
        const ImGuiTabItemFlags flags = i == f.wanted_page ? ImGuiTabItemFlags_SetSelected : 0;
        if (!ImGui::BeginTabItem(page.label, nullptr, flags)) continue;
        r.page = i;
        ImGui::PopFont();
        // The page scrolls under the tabs; the Save row stays: its real height (the spacing, the separator, the
        // spacing, the button), as Call of Duty 3's.
        const float save_row = ImGui::GetFrameHeight() + 2.0f * ImGui::GetStyle().ItemSpacing.y + 1.0f;
        ImGui::BeginChild("##page", ImVec2(0, -save_row));
        if (page.draw && f.context) page.draw(*f.context);
        if (g_test_scroll >= 0.0f) {  // [waw-decomp/bro1] a test step: the page at a fraction of its scroll
          ImGui::SetScrollY(ImGui::GetScrollMaxY() * std::min(g_test_scroll, 1.0f));
          g_test_scroll = -1.0f;
        }
        ImGui::EndChild();
        ImGui::PushFont(BoldFont(), 0.0f);
        ImGui::EndTabItem();
      }
      ImGui::EndTabBar();
    }
    ImGui::PopFont();
    ImGui::Separator();
    r.save = ImGui::Button(f.context && f.context->dirty ? "Save *" : "Save");
    if (f.context && f.context->restart) {
      ImGui::SameLine();
      ImGui::TextColored(CurrentColors().warn, "Restart the game to apply some changes.");
    }
    if (f.status && *f.status) {
      ImGui::SameLine();
      ImGui::TextDisabled("%s", f.status);
    }
    if (f.hint && *f.hint) {
      ImGui::SameLine();
      ImGui::TextDisabled("  %s", f.hint);
    }
  }
  ImGui::End();
  return r;
}

bool ResetSettings(std::initializer_list<const char*> names) {
  bool restart = false;
  for (const char* name : names) {
    const auto* info = rex::cvar::GetFlagInfo(name);
    if (!info) continue;
    const std::string def = info->default_value;  // copied: the entry can move when the registry grows
    const bool hot = info->lifecycle == rex::cvar::Lifecycle::kHotReload;
    const std::string before = Get(name);
    if (before != def) rex::cvar::SetFlagByName(name, def);
    if (Get(name) != before && !hot) restart = true;
  }
  return restart;
}

}  // namespace f2
