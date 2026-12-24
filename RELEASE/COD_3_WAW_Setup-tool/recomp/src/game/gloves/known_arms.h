// Which of the game's models are its first-person arms.
//
// The scene in front of the camera holds other things with skeletons, too. The arms are known by the name of a
// colour picture of theirs ("w_usarms_new_c"). Not every surface of the arms has that picture, so a model is
// remembered once one of its surfaces had it.
#pragma once

#include <cstdint>
#include <set>
#include <string_view>

namespace cod3::gloves {

class KnownArms {
 public:
  // Whether this model is a pair of arms, as far as is known by now.
  bool Are(uint32_t model, std::string_view colour_map) {
    if (models_.count(model)) return true;
    if (model == 0 || colour_map.find(kInTheName) == std::string_view::npos) return false;
    if (models_.size() >= kMostModels) models_.clear();
    models_.insert(model);
    return true;
  }
  // A new level: its models are others.
  void Forget() { models_.clear(); }

 private:
  static constexpr std::string_view kInTheName = "arms";
  static constexpr size_t kMostModels = 64;   // far more than a level has
  std::set<uint32_t> models_;
};

}  // namespace cod3::gloves
