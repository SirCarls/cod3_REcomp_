// cod3 - a thing in the level that uses models: a gun on the ground, a soldier, a vehicle.
//
// It keeps the addresses of its body, of up to seven models attached to it and of up to three spare bodies (how it
// looks once damaged).
#pragma once

#include <cstdint>
#include <string>

#include <rex/ppc.h>

#include "game/level_areas/area_assets.h"
#include "game/level_areas/model_copies.h"

namespace cod3::level_areas {

// One thing in the level, and every place where it keeps the address of a model. Can change the models of an area that
// goes for copies from other areas, or let go of them.
class ModelUser {
 public:
  ModelUser(uint32_t entity, PPCContext& ctx, uint8_t* base) : entity_(entity), ctx_(ctx), base_(base) {}

  // The area the thing belongs to. The game removes it together with that area.
  uint32_t Area() const;

  // Whether it uses anything the area brought along.
  bool Uses(const AreaAssets& assets) const;

  // Whether it has no body once the area is gone: its own came with that area, and there is no copy.
  bool LosesBody(const AreaAssets& going, const ModelCopies& copies) const;

  // Whether the game's code for it always expects a body: soldiers, vehicles and mounted guns.
  bool NeedsBody() const;

  // Whether a person plays it.
  bool IsPlayer() const;

  // Puts a copy in the place of every model the area brought along, and lets go of those without a copy. A thing that
  // loses its body stays, as things are before a script gives them one. Says what became of each model, for the log.
  std::string Exchange(const AreaAssets& going, const ModelCopies& copies);

  // Takes the thing out of the level the way the game does for the things of an unloaded area.
  void Remove();

  // "script_model 80F4 (w_m1_OBJTV) of zn03 at 8170 9425 332", for the log.
  std::string Description() const;

 private:
  uint32_t Word(uint32_t place) const;
  std::string ModelName(uint32_t model) const;
  bool HasBodyFrom(const AreaAssets& assets) const;
  uint32_t InsteadOf(uint32_t model, const ModelCopies& copies);
  void ExchangeBody(const AreaAssets& going, const ModelCopies& copies);
  void ExchangeAttached(const AreaAssets& going, const ModelCopies& copies);
  void ExchangeSpareBodies(const AreaAssets& going, const ModelCopies& copies);

  uint32_t entity_;  // its place in the game's memory
  PPCContext& ctx_;
  uint8_t* base_;        // the game's memory
  std::string changes_;  // what became of each model so far
};

}  // namespace cod3::level_areas
