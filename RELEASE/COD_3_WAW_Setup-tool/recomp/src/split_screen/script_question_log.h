// Shared by every Xbox 360 game's port - [split-detail] 2026-12-22, debug only: which script functions of a level ask
// whether the screen is split and what they were told, and which ones do something for the first player alone.
#pragma once

#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "split_screen/script_functions.h"

namespace split_screen {

// Writes to the log each script function that asks whether the screen is split, once.
class ScriptQuestionLog {
 public:
  explicit ScriptQuestionLog(std::string_view game) : game_(game) {}

  // `found`: the functions on the game's list that this level has.
  void LevelLoaded(std::string_view level, size_t functions, const std::vector<std::string>& found);

  // Written once for each place that asks and each answer it gets: some ask in every step of the game.
  void Asked(uint32_t position, const ScriptFunction* function, bool split, bool answer);

  // Written once for each place that does something for the first player alone, which the others now get too.
  void DoneForEveryPlayer(uint32_t position, const ScriptFunction* function);

 private:
  const std::string game_;
  std::set<uint64_t> told_;   // the place and the answer
  std::set<uint32_t> done_;   // the place
};

}  // namespace split_screen
