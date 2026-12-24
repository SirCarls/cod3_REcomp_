// f2 - the CONSOLE page (see f2_console.h). [f2-menus]

#include "f2/f2_console.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <mutex>
#include <string>
#include <vector>

#include <imgui.h>

#include "f2/f2_layout.h"  // [acct2-main] 2026-11-28 the subtab names every game shares
#include "f2/f2_rows.h"
#include "f2/f2_theme.h"
// [menus-native] 2026-11-25 F2_NO_PROBLEM_LOG: for a port without the SDK's logging (Big Red One), which can't build
// ui/problem_log.cpp: no Problems tab, and the Logs page leaves out the problem counts.
#ifndef F2_NO_PROBLEM_LOG
#include "ui/problem_log.h"
#endif

namespace f2 {

ConsoleLog& ConsoleLog::Get() {
  static ConsoleLog log;
  return log;
}

void ConsoleLog::Add(int channel, std::string_view line) {
  std::lock_guard<std::mutex> lock(mutex_);
  Line& slot = lines_[added_ % kLines];
  slot.channel = channel;
  slot.text.assign(line.data(), line.size());
  ++added_;
}

uint64_t ConsoleLog::ForEach(const std::function<void(int, const std::string&)>& fn) const {
  std::lock_guard<std::mutex> lock(mutex_);
  const uint64_t kept = std::min<uint64_t>(added_, kLines);
  for (uint64_t i = added_ - kept; i < added_; ++i) {
    const Line& line = lines_[i % kLines];
    fn(line.channel, line.text);
  }
  return added_;
}

void ConsoleLog::Clear() {
  std::lock_guard<std::mutex> lock(mutex_);
  for (Line& line : lines_) line.text.clear();
  added_ = 0;
}

namespace {

// Up and Down walk through what was typed before, as in the game's console.
int HistoryCallback(ImGuiInputTextCallbackData* data) {
  auto* page = static_cast<ConsolePage*>(data->UserData);
  if (data->EventFlag != ImGuiInputTextFlags_CallbackHistory || page->history.empty()) return 0;
  const int last = static_cast<int>(page->history.size()) - 1;
  if (data->EventKey == ImGuiKey_UpArrow)
    page->history_pos = page->history_pos < 0 ? last : std::max(0, page->history_pos - 1);
  else if (data->EventKey == ImGuiKey_DownArrow && page->history_pos >= 0)
    page->history_pos = page->history_pos >= last ? -1 : page->history_pos + 1;
  data->DeleteChars(0, data->BufTextLen);
  if (page->history_pos >= 0) data->InsertChars(0, page->history[page->history_pos].c_str());
  return 0;
}

}  // namespace

void DrawConsolePage(ConsolePage& page, const std::function<void(const std::string&)>& run) {
  Help("The game's own console: what it prints, and a line to type its commands into (the same commands as its "
       "console, such as cg_drawFPS 1 or devmap mak). A command runs at the game's next frame.");
  const float input_height = ImGui::GetFrameHeightWithSpacing();
  ImGui::BeginChild("##console_lines", ImVec2(0, -input_height), ImGuiChildFlags_Borders,
                    ImGuiWindowFlags_HorizontalScrollbar);
  ImGui::PushFont(MonoFont(), 0.0f);
  const bool at_bottom = ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 1.0f;
  const uint64_t added = ConsoleLog::Get().ForEach([](int channel, const std::string& text) {
    // Channel numbers are the game's; the error channel's lines in the warning color.
    (void)channel;
    const bool error = text.find("ERROR") != std::string::npos || text.find("Error") != std::string::npos;
    if (error) ImGui::PushStyleColor(ImGuiCol_Text, CurrentColors().bad);
    ImGui::TextUnformatted(text.c_str());
    if (error) ImGui::PopStyleColor();
  });
  // Follow new lines while the view is at the bottom (scrolled up, it stays where the player put it).
  if (added != page.seen && at_bottom) ImGui::SetScrollHereY(1.0f);
  page.seen = added;
  ImGui::PopFont();
  ImGui::EndChild();

  ImGui::SetNextItemWidth(-1.0f);
  const ImGuiInputTextFlags flags = ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CallbackHistory;
  if (ImGui::InputTextWithHint("##console_input", "Type a console command and press Enter", page.input,
                               sizeof(page.input), flags, HistoryCallback, &page)) {
    std::string command(page.input);
    while (!command.empty() && (command.back() == ' ' || command.back() == '\t')) command.pop_back();
    if (!command.empty()) {
      run(command);
      page.history.erase(std::remove(page.history.begin(), page.history.end(), command), page.history.end());
      page.history.push_back(command);
      if (page.history.size() > 64) page.history.erase(page.history.begin());
    }
    page.history_pos = -1;
    page.input[0] = '\0';
    ImGui::SetKeyboardFocusHere(-1);  // keep typing
  }
}

// ------------------------------------------------------------------------------------------------- Problems
#ifndef F2_NO_PROBLEM_LOG
// [menus-native] 2026-11-25 Call of Duty 3's Problems page (recomp/src/ui/console_pages.cpp) on the shared theme's
// colors, for the ports.
namespace {

using cod3::ui::Problem;
using cod3::ui::ProblemLog;

// One line of text, cut to what is left of the cell's width with "..." at its end (each row's tooltip has the whole
// message). Rows stay one line high, as the list clipper needs.
void TextFitted(const char* text) {
  const size_t len = std::strlen(text);
  const float avail = ImGui::GetContentRegionAvail().x;
  if (avail <= 0.0f || ImGui::CalcTextSize(text, text + len).x <= avail) {
    ImGui::TextUnformatted(text, text + len);
    return;
  }
  const float dots = ImGui::CalcTextSize("...").x;
  size_t lo = 0, hi = len;  // the longest start of the text that fits with "..." after it
  while (lo < hi) {
    const size_t mid = (lo + hi + 1) / 2;
    if (ImGui::CalcTextSize(text, text + mid).x + dots <= avail)
      lo = mid;
    else
      hi = mid - 1;
  }
  while (lo > 0 && (static_cast<unsigned char>(text[lo]) & 0xC0) == 0x80) --lo;  // not inside a UTF-8 letter
  std::string shown(text, lo);
  shown += "...";
  ImGui::TextUnformatted(shown.c_str());
}

// "21:14:03" into `buf` (no allocation: it runs for each row shown, every frame).
const char* ClockText(std::chrono::system_clock::time_point t, char (&buf)[16]) {
  const std::time_t tt = std::chrono::system_clock::to_time_t(t);
  std::tm tm{};
#ifdef _WIN32
  localtime_s(&tm, &tt);
#else
  localtime_r(&tt, &tm);
#endif
  if (!std::strftime(buf, sizeof(buf), "%H:%M:%S", &tm)) std::snprintf(buf, sizeof(buf), "--:--:--");
  return buf;
}

// The page's copy of the list, refreshed when the log changed (at most four times a second, by real time, so the
// same at any frame rate) and only while the page is shown.
struct ProblemsPageState {
  std::vector<Problem> list;
  std::vector<int> shown;  // positions in `list` that pass the filters
  uint64_t generation = ~0ull;
  double last_refresh = -1.0;
  int severity_filter = 0;  // 0 all, 1 errors, 2 warnings
  ImGuiTextFilter text_filter;
  bool filters_changed = true;
  int selected = -1;  // position in `list`
};
ProblemsPageState& PageState() {
  static ProblemsPageState state;
  return state;
}

double NowSeconds() {
  using namespace std::chrono;
  return duration<double>(steady_clock::now().time_since_epoch()).count();
}

bool Passes(const ProblemsPageState& s, const Problem& p) {
  if (s.severity_filter == 1 && p.severity != Problem::Severity::kError) return false;
  if (s.severity_filter == 2 && p.severity != Problem::Severity::kWarning) return false;
  if (!s.text_filter.IsActive()) return true;
  return s.text_filter.PassFilter(p.text.c_str()) || s.text_filter.PassFilter(p.code.c_str()) ||
         s.text_filter.PassFilter(p.source.c_str());
}

void RefreshProblems(ProblemsPageState& s) {
  auto& log = ProblemLog::Get();
  const double now = NowSeconds();
  const uint64_t gen = log.generation();
  if (gen != s.generation && now - s.last_refresh >= 0.25) {
    // Keep the selection on the same group (its text and source).
    std::string selected_text, selected_source;
    if (s.selected >= 0 && s.selected < static_cast<int>(s.list.size())) {
      selected_text = s.list[s.selected].text;
      selected_source = s.list[s.selected].source;
    }
    log.CopyNewestFirst(s.list);
    s.generation = gen;
    s.last_refresh = now;
    s.selected = -1;
    for (int i = 0; i < static_cast<int>(s.list.size()) && !selected_text.empty(); ++i)
      if (s.list[i].text == selected_text && s.list[i].source == selected_source) s.selected = i;
    s.filters_changed = true;
  }
  if (s.filters_changed) {
    s.shown.clear();
    for (int i = 0; i < static_cast<int>(s.list.size()); ++i)
      if (Passes(s, s.list[i])) s.shown.push_back(i);
    s.filters_changed = false;
  }
}

}  // namespace

void InstallProblemLog() { ProblemLog::Get().Install(); }

const char* ProblemsTabLabel() {
  static char label[48];
  std::snprintf(label, sizeof(label), "Problems (%zu)###problems", ProblemLog::Get().group_count());
  return label;
}

void DrawProblemsPage() {
  auto& s = PageState();
  auto& log = ProblemLog::Get();
  RefreshProblems(s);
  const ThemeColors& colors = CurrentColors();

  if (ImGui::Button("Copy all")) ImGui::SetClipboardText(log.AsText().c_str());
  if (ImGui::IsItemHovered()) ImGui::SetTooltip("Copies every row as text, for a bug report.");
  ImGui::SameLine();
  if (ImGui::Button("Copy selected") && s.selected >= 0 && s.selected < static_cast<int>(s.list.size()))
    ImGui::SetClipboardText(ProblemLog::FormatLine(s.list[s.selected]).c_str());
  ImGui::SameLine();
  if (ImGui::Button("Clear")) {
    log.Clear();
    s.selected = -1;
  }
  if (ImGui::IsItemHovered()) ImGui::SetTooltip("Empties the list; new problems still come in.");
  ImGui::SameLine();
  ImGui::SetNextItemWidth(ImGui::GetFontSize() * 7.0f);
  static const char* const kSeverities[] = {"All", "Errors", "Warnings"};
  if (ImGui::Combo("##severity", &s.severity_filter, kSeverities, 3)) s.filters_changed = true;
  ImGui::SameLine();
  if (s.text_filter.Draw("Filter",
                         std::max(80.0f, ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize("Filter").x - 12.0f)))
    s.filters_changed = true;

  const uint64_t errors = log.error_lines(), warnings = log.warning_lines(), dropped = log.dropped_lines();
  ImGui::PushTextWrapPos(0.0f);
  ImGui::TextColored(colors.text_dim,
                     "This session: %llu errors and %llu warnings from the game, the port and the SDK, in %zu "
                     "kinds, newest first. Hover a row for details, right-click to copy it.%s",
                     static_cast<unsigned long long>(errors), static_cast<unsigned long long>(warnings), s.list.size(),
                     dropped ? " Some later kinds weren't kept (the list is full)." : "");
  ImGui::PopTextWrapPos();
  if (s.list.empty()) {
    ImGui::TextDisabled("No warnings or errors so far.");
    return;
  }

  const ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersInnerV |
                                ImGuiTableFlags_Resizable | ImGuiTableFlags_SizingFixedFit;
  if (!ImGui::BeginTable("##problems", 6, flags, ImVec2(0, ImGui::GetContentRegionAvail().y))) return;
  ImGui::TableSetupScrollFreeze(0, 1);
  ImGui::TableSetupColumn("Last seen");
  ImGui::TableSetupColumn("Kind");
  ImGui::TableSetupColumn("Count");
  ImGui::TableSetupColumn("From");
  ImGui::TableSetupColumn("Code");
  ImGui::TableSetupColumn("Message", ImGuiTableColumnFlags_WidthStretch);
  ImGui::TableHeadersRow();

  ImGuiListClipper clipper;
  clipper.Begin(static_cast<int>(s.shown.size()));
  while (clipper.Step()) {
    for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
      const int index = s.shown[row];
      const Problem& p = s.list[index];
      const bool is_error = p.severity == Problem::Severity::kError;
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      ImGui::PushID(index);
      char when[16];
      ClockText(p.last_seen, when);
      if (ImGui::Selectable(when, s.selected == index,
                            ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap))
        s.selected = index;
      if (ImGui::IsItemHovered() && ImGui::BeginTooltip()) {
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 40.0f);
        char first[16];
        ImGui::Text("%s x%llu, first at %s, last at %s", is_error ? "Error" : "Warning",
                    static_cast<unsigned long long>(p.count), ClockText(p.first_seen, first), when);
        if (!p.code.empty()) ImGui::Text("Code: %s", p.code.c_str());
        ImGui::TextUnformatted(p.text.c_str());
        if (!p.examples.empty()) {
          ImGui::TextDisabled("Other lines of this kind:");
          for (const auto& e : p.examples) ImGui::TextDisabled("%s", e.c_str());
        }
        ImGui::TextDisabled("Right-click to copy.");
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
      }
      if (ImGui::BeginPopupContextItem("##row_menu")) {
        s.selected = index;
        if (ImGui::MenuItem("Copy line")) ImGui::SetClipboardText(ProblemLog::FormatLine(p).c_str());
        if (ImGui::MenuItem("Copy message")) ImGui::SetClipboardText(p.text.c_str());
        if (!p.code.empty() && ImGui::MenuItem("Copy code")) ImGui::SetClipboardText(p.code.c_str());
        ImGui::EndPopup();
      }
      ImGui::TableNextColumn();
      ImGui::TextColored(is_error ? colors.bad : colors.warn, "%s", is_error ? "error" : "warning");
      ImGui::TableNextColumn();
      ImGui::Text("%llu", static_cast<unsigned long long>(p.count));
      ImGui::TableNextColumn();
      ImGui::TextUnformatted(p.source.c_str());
      ImGui::TableNextColumn();
      ImGui::TextUnformatted(p.code.c_str());
      ImGui::TableNextColumn();
      TextFitted(p.text.c_str());
      ImGui::PopID();
    }
  }
  ImGui::EndTable();
}
#else
void InstallProblemLog() {}
const char* ProblemsTabLabel() { return "Problems###problems"; }
void DrawProblemsPage() { ImGui::TextDisabled("This build has no problem list: see the log file."); }
#endif  // F2_NO_PROBLEM_LOG

// ------------------------------------------------------------------------------------------------- Logs
namespace {
std::mutex g_shot_mutex;
std::function<std::string()> g_shot_handler;  // SetScreenshotHandler
std::string g_shot_status;                    // under the button, for a few seconds
double g_shot_status_until = 0.0;

double LogsNow() {
  using namespace std::chrono;
  return duration<double>(steady_clock::now().time_since_epoch()).count();
}

// Logs > Screenshots, when the port gave a handler.
void DrawScreenshotRow() {
  {
    std::lock_guard<std::mutex> lock(g_shot_mutex);
    if (!g_shot_handler) return;
  }
  ImGui::Spacing();
  ImGui::SeparatorText("Screenshots");
  if (ImGui::Button("Take a screenshot")) {
    const std::string where = TakeScreenshot();
    g_shot_status = where.empty() ? std::string("One was just taken: try again in a moment.")
                                  : "Saving userdata/logs/screenshots/" + where;
    g_shot_status_until = LogsNow() + 5.0;  // by real time: the same at any frame rate
  }
  Help("The game's own picture (not this window), to userdata/logs/screenshots/ as shot-<date>-<time>.png.");
  if (!g_shot_status.empty() && LogsNow() < g_shot_status_until) ImGui::TextDisabled("%s", g_shot_status.c_str());
}
}  // namespace

void SetScreenshotHandler(std::function<std::string()> handler) {
  std::lock_guard<std::mutex> lock(g_shot_mutex);
  g_shot_handler = std::move(handler);
}

std::string TakeScreenshot() {
  std::function<std::string()> handler;
  {
    std::lock_guard<std::mutex> lock(g_shot_mutex);
    handler = g_shot_handler;
  }
  return handler ? handler() : std::string();
}

// Call of Duty 3's Log detail sets the SDK's log_level ("debug" at its highest detail, "info" otherwise; see
// recomp/src/game/diagnostics.cpp ApplyDetail). The ports have no log detail setting of their own, so the row is the
// SDK's setting itself.
bool DrawLogsPage(bool* restart) {
  bool changed = false;
  if (Has("log_level")) {
    static const char* const values[] = {"info", "debug"};
    static const char* const names[] = {"Normal", "Debug (everything the SDK says)"};
    changed |= Choice("Log detail", "log_level", values, names, 2, Applies::kAtOnce, restart);
    Help("How much goes into the game's log file. Debug adds the SDK's own messages (a much bigger log); use it only "
         "to look into a problem. A log_level given on the command line wins for that run.");
  } else {
    ImGui::TextDisabled("This build's SDK has no log level setting.");
  }
#ifndef F2_NO_PROBLEM_LOG
  ImGui::Spacing();
  const auto& log = ProblemLog::Get();
  ImGui::Text("This session: %llu errors and %llu warnings (CONSOLE > Problems).",
              static_cast<unsigned long long>(log.error_lines()), static_cast<unsigned long long>(log.warning_lines()));
  if (ImGui::Button("Copy the problems for a bug report")) ImGui::SetClipboardText(log.AsText().c_str());
  Help("Attach them and the log file to a bug report.");
#endif
  DrawScreenshotRow();
  return changed;
}

bool DrawConsoleTabs(ConsolePage& page, const std::function<void(const std::string&)>& run, bool* restart) {
  return DrawConsoleTabs(page, run, restart, {});
}

// [acct2-main] 2026-11-28 the subtab names every game shares (f2_layout.h): Console (only with a command runner; Black
// Ops has no console hook), Problems, Logs and reports (was "Logs", Call of Duty 3's name), and a game's own last
// subtab (Big Red One's Dvars) when given.
bool DrawConsoleTabs(ConsolePage& page, const std::function<void(const std::string&)>& run, bool* restart,
                     const std::function<bool()>& dvars) {
  bool changed = false;
  if (!ImGui::BeginTabBar("##console_views")) return false;
  if (run && ImGui::BeginTabItem(layout::console::kConsole)) {
    DrawConsolePage(page, run);
    ImGui::EndTabItem();
  }
#ifndef F2_NO_PROBLEM_LOG
  if (ImGui::BeginTabItem(ProblemsTabLabel())) {
    DrawProblemsPage();
    ImGui::EndTabItem();
  }
#endif
  if (ImGui::BeginTabItem(layout::console::kLogsAndReports)) {
    changed = DrawLogsPage(restart);
    ImGui::EndTabItem();
  }
  if (dvars && ImGui::BeginTabItem(layout::console::kSavedSettings)) {  // [menus-native] f2cheat
    changed |= dvars();
    ImGui::EndTabItem();
  }
  ImGui::EndTabBar();
  return changed;
}

}  // namespace f2
