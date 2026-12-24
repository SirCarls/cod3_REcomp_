#include "game/camo/camo_choices.h"

#include <algorithm>

namespace cod3::camo {

bool CamoChoices::IsCamoId(std::string_view id) {
  if (id.size() != 17 || id.substr(0, 5) != "camo_") return false;
  return std::all_of(id.begin() + 5, id.end(),
                     [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

}  // namespace cod3::camo
