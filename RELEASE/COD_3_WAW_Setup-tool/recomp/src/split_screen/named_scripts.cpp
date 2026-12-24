// Shared by every Xbox 360 game's port - [split-detail] 2026-12-22: named_scripts.h tells what this is.

#include "split_screen/named_scripts.h"

namespace split_screen {

void NamedScripts::LevelLoaded(std::string_view level, const FindStart& find_start) {
  starts_.clear();
  found_.clear();
  for (const ScriptName& name : names_) {
    std::string file(name.file);
    if (const size_t star = file.find('*'); star != std::string::npos) file.replace(star, 1, level);
    const std::string function(name.function);
    const uint32_t start = find_start(file, function);
    if (!start) continue;
    starts_.insert(start);
    found_.push_back(file + "::" + function);
  }
}

bool NamedScripts::Has(uint32_t position) const {
  const ScriptFunction* function = functions_.At(position);
  return function && starts_.contains(function->start);
}

}  // namespace split_screen
