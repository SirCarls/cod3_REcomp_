// cod3 - the same model from another area of the level.
//
// Common things (a rifle, a helmet, a crate) come with several areas, each time with a copy of the model. When the
// area goes that a thing got its model from, a copy from an area that stays can take its place.
#pragma once

#include <cstdint>
#include <vector>

#include <rex/ppc.h>

#include "game/level_areas/area_assets.h"

namespace cod3::level_areas {

// A model and the area it was loaded with.
struct ModelCopy {
  uint32_t model = 0;  // 0: there is none
  uint32_t area = 0;
};

// Finds copies of the models of an area that goes, in the areas that stay.
class ModelCopies {
 public:
  ModelCopies(const AreaAssets& going, PPCContext& ctx, uint8_t* base);

  // A copy of `model` for a thing that belongs to the area `owner`: from that area if it has one (the two go
  // together), else from the level's own area, else from any.
  ModelCopy For(uint32_t model, uint32_t owner) const;

 private:
  struct StayingArea {
    uint32_t number;
    AreaAssets assets;
  };

  uint32_t Find(const StayingArea& area, uint32_t model) const;

  const AreaAssets& going_;
  PPCContext& ctx_;
  uint8_t* base_;                     // the game's memory
  std::vector<StayingArea> staying_;  // the level's own first
};

}  // namespace cod3::level_areas
