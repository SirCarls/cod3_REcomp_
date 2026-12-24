// Which camo each player's guns wear (gun_choices.h has the text form).
#pragma once

#include <string_view>

#include "game/camo/gun_choices.h"

namespace cod3::camo {

class CamoChoices : public GunChoices {
 public:
  explicit CamoChoices(std::string_view text = {}) : GunChoices(text, IsCamoId) {}

  // "camo_" and 12 hex digits: the id is also the file's name, so nothing else is ever accepted.
  static bool IsCamoId(std::string_view id);
};

}  // namespace cod3::camo
