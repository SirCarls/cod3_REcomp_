// Shared by every Xbox 360 game's port - [split-detail] 2026-12-22: a list of script functions, by file and name.
//
// The level scripts ask whether the screen is split for many reasons: where to put a text, who may revive whom, and how
// much fog or how many background soldiers a level gets. Only the last kind is to hear "no". A game names such
// functions here, so that a list holds for every level and doesn't depend on lines or addresses.
#pragma once

#include <cstdint>
#include <functional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "split_screen/script_functions.h"

namespace split_screen {

// A level script's function by the file and name the scripts give it.
struct ScriptName {
  std::string_view file;       // as the scripts name it; a * stands for the level's name
  std::string_view function;
};

// Finds where a list of named script functions start in the level that is loaded.
class NamedScripts {
 public:
  // Where the function of that file and name starts; 0 when the level doesn't have it.
  using FindStart = std::function<uint32_t(const std::string& file, const std::string& function)>;

  NamedScripts(std::span<const ScriptName> names, const ScriptFunctions& functions)
      : names_(names), functions_(functions) {}

  // A level's scripts are compiled and the game still knows their names. A name that the level doesn't have is left
  // out.
  void LevelLoaded(std::string_view level, const FindStart& find_start);

  // Whether the code at `position` belongs to one of the named functions.
  bool Has(uint32_t position) const;

  // The named functions that the level has, for the log.
  const std::vector<std::string>& Found() const { return found_; }

 private:
  const std::span<const ScriptName> names_;
  const ScriptFunctions& functions_;
  std::set<uint32_t> starts_;
  std::vector<std::string> found_;
};

}  // namespace split_screen
