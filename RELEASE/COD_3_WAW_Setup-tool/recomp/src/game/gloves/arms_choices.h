// Which pair of arms each player wears, for every gun or for one gun alone (game/camo/gun_choices.h has the text
// form): "p1 *=viewmodel_usa_marine_arms_0123abcd; p1 springfield=viewmodel_hands_us_4567cdef".
#pragma once

#include <string_view>

#include "game/camo/gun_choices.h"

namespace cod3::gloves {

class ArmsChoices : public camo::GunChoices {
 public:
  explicit ArmsChoices(std::string_view text = {}) : GunChoices(text, IsArmsId) {}

  // Small letters, digits and "_": the id is also the name of the arms' file and of their pictures' folder, so
  // nothing that could lead elsewhere is ever accepted.
  static bool IsArmsId(std::string_view id);

 private:
  static constexpr size_t kLongestId = 64;
};

}  // namespace cod3::gloves
