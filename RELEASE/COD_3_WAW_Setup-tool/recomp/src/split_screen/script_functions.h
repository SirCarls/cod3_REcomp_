// Shared by every Xbox 360 game's port - [split-detail] 2026-12-22: which script function a place in a level's compiled
// scripts belongs to.
//
// The games compile a level's scripts from their text while the level loads, one function behind the other, and forget
// the names when they are done. While a script runs, the game only knows the place in the compiled code. So this class
// writes down where each function starts, at the moment the game's compiler begins with it.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace split_screen {

// One function of the level's compiled scripts: where it starts and its name.
struct ScriptFunction {
  uint32_t start;   // the address of its first byte
  std::string name;
};

// Which script function an address of the compiled scripts is in.
class ScriptFunctions {
 public:
  // Another level's scripts are about to be compiled.
  void Forget() { functions_.clear(); }

  // The compiler begins with this function.
  void Learn(uint32_t start, std::string name);

  // The function that the code at `position` belongs to; null before the first one.
  const ScriptFunction* At(uint32_t position) const;

  size_t Count() const { return functions_.size(); }

 private:
  std::vector<ScriptFunction> functions_;   // by their starts, lowest first
};

}  // namespace split_screen
