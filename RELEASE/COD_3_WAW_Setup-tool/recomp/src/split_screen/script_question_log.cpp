// Shared by every Xbox 360 game's port - [split-detail] 2026-12-22, debug only: script_question_log.h tells what it is.

#include "split_screen/script_question_log.h"

#include <rex/logging.h>

namespace split_screen {

void ScriptQuestionLog::LevelLoaded(std::string_view level, size_t functions, const std::vector<std::string>& found) {
  told_.clear();
  done_.clear();
  std::string names;
  for (const std::string& name : found) names += " " + name;
  REXLOG_INFO("{}: split detail: level {}: {} script functions, on the list:{}", game_, level, functions,
              names.empty() ? " none" : names);
}

void ScriptQuestionLog::Asked(uint32_t position, const ScriptFunction* function, bool split, bool answer) {
  if (!told_.insert(uint64_t(position) << 2 | uint64_t(split) << 1 | uint64_t(answer)).second) return;
  REXLOG_INFO("{}: split detail: script function {} (+{:#x}) asks for split screen: told {}, it is {}", game_,
              function ? function->name : "unknown", function ? position - function->start : position,
              answer ? "yes" : "no", split ? "yes" : "no");
}

void ScriptQuestionLog::DoneForEveryPlayer(uint32_t position, const ScriptFunction* function) {
  if (!done_.insert(position).second) return;
  REXLOG_INFO("{}: split detail: script function {} (+{:#x}) serves the first player alone: done for the others too",
              game_, function ? function->name : "unknown", function ? position - function->start : position);
}

}  // namespace split_screen
