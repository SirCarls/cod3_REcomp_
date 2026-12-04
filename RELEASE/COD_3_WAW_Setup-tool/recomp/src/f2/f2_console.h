// f2 - the CONSOLE page of the F2 window: the game's own console output and a line to type its commands into.
// [f2-menus]
//
// Call of Duty 3's F2 has the game's console on its CONSOLE page (recomp/src/ui/console_pages.h). The other games'
// ports give this page the lines their console print hook sees (ConsoleLog::Add, from the game's thread) and run
// what is typed through the game's own command buffer (the game's RunCommand, from its frame hook), so a command
// typed here does exactly what it does in the game's console.

#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace f2 {

// The last lines the game printed: a ring of fixed slots, so adding a line doesn't allocate once the slots have grown
// to their longest line.
class ConsoleLog {
 public:
  static constexpr size_t kLines = 600;
  static ConsoleLog& Get();

  // Any thread (the game's print hook).
  void Add(int channel, std::string_view line);

  // UI thread: `fn(channel, text)` for every kept line, oldest first. Returns how many lines were ever added, so the
  // page can tell whether a new one came.
  uint64_t ForEach(const std::function<void(int, const std::string&)>& fn) const;
  void Clear();

 private:
  struct Line {
    int channel = 0;
    std::string text;
  };
  mutable std::mutex mutex_;
  std::array<Line, kLines> lines_{};
  uint64_t added_ = 0;  // lines ever added; the newest is at (added_ - 1) % kLines
};

// The page's own state (what's typed, the history), kept by the window between frames.
struct ConsolePage {
  char input[256] = {};
  std::vector<std::string> history;
  int history_pos = -1;
  uint64_t seen = 0;  // ConsoleLog's count at the last draw, to follow new lines
};

// Draws the page. `run` takes a typed command (the game queues it for its next frame); empty lines are ignored.
void DrawConsolePage(ConsolePage& page, const std::function<void(const std::string&)>& run);

// [menus-native] 2026-11-25 (owner: "Please start porting over non-game specific settings from F2 to the other
// games") Call of Duty 3's CONSOLE > Problems and the log detail of its Logs and reports, for every port:
// ProblemLog (recomp/src/ui/problem_log.h, an SDK log sink, nothing of Call of Duty 3's) keeps this session's warnings
// and errors from the game, the port and the SDK, grouped with counts and their codes.
//
// Adds the log sink, once (any later call does nothing). Lines logged before it are not seen, so a port calls it as
// early as its F2 code runs.
void InstallProblemLog();
// "Problems (12)###problems": the sub-tab's label with the number of kinds.
const char* ProblemsTabLabel();
// The Problems list: newest first, filter by kind and text, copy for a bug report (Call of Duty 3's page).
void DrawProblemsPage();
// Logs: how much the SDK writes to the log (its log_level setting, when this build has it). `restart` as the rows';
// true when the player changed it.
bool DrawLogsPage(bool* restart);
// [menus-native] 2026-11-25 Logs > Screenshots > "Take a screenshot" (Call of Duty 3's Logs and reports row). The
// port gives the handler: it queues a screenshot of the game's picture and returns where it goes (shown under the
// button), or empty when none was queued. The ports on the SDK get it from f2/f2_screenshot.h (f2::shot::Start); a
// port without the SDK passes its own. No handler (or nullptr): no row. Any thread.
void SetScreenshotHandler(std::function<std::string()> handler);
// What the button does, for the test scripts' "shot" step too: the handler's answer (empty when there is no handler
// or none was queued). Any thread.
std::string TakeScreenshot();
// The CONSOLE tab as Call of Duty 3 has it: sub-tabs Console, Problems (n) and Logs and reports. Returns true when a
// Logs and reports row changed a setting (the window marks itself unsaved).
bool DrawConsoleTabs(ConsolePage& page, const std::function<void(const std::string&)>& run, bool* restart);
// [acct2-main] 2026-11-28 the same with a game's own last subtab, "Dvars" (Big Red One's list of every setting the game
// made; it returns true when a row changed one). Without `run` there is no Console subtab (Black Ops).
bool DrawConsoleTabs(ConsolePage& page, const std::function<void(const std::string&)>& run, bool* restart,
                     const std::function<bool()>& dvars);

}  // namespace f2
