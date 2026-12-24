// Shared by every Xbox 360 game's port - [split-detail] 2026-12-22: script_functions.h tells what this is.

#include "split_screen/script_functions.h"

#include <algorithm>
#include <utility>

namespace split_screen {

void ScriptFunctions::Learn(uint32_t start, std::string name) {
  // The compiler moves on through the memory. It only goes back when it throws a function away again, which it does
  // with those that are for the game's developers; the next function then takes the place.
  while (!functions_.empty() && functions_.back().start >= start) functions_.pop_back();
  functions_.push_back({start, std::move(name)});
}

const ScriptFunction* ScriptFunctions::At(uint32_t position) const {
  const auto next = std::upper_bound(functions_.begin(), functions_.end(), position,
                                     [](uint32_t place, const ScriptFunction& one) { return place < one.start; });
  return next == functions_.begin() ? nullptr : &*std::prev(next);
}

}  // namespace split_screen
