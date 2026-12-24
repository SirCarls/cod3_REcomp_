#include "game/gloves/arms_choices.h"

#include <algorithm>

namespace cod3::gloves {

bool ArmsChoices::IsArmsId(std::string_view id) {
  return !id.empty() && id.size() <= kLongestId && std::all_of(id.begin(), id.end(), [](char letter) {
           return (letter >= 'a' && letter <= 'z') || (letter >= '0' && letter <= '9') || letter == '_';
         });
}

}  // namespace cod3::gloves
