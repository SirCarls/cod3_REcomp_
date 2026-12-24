// cod3 - a thing in the level that uses models (see model_user.h).
//
// Read in the game (campaign addresses, the same in multiplayer): 0x8254EE80 sets a body by name, 0x825587B0 attaches
// a model and 0x825585E8 takes one off. After each of them 0x82554D60 builds the "model object" again: what the game
// animates and draws. It knows a thing without a body: then there is no model object, and what hangs on one of the
// body's bones is let go too. Every new thing starts like that, until it gets its first model (0x82479038), and all
// code that reads the body tests for it. Two kinds of code take a model object for granted: that of soldiers, vehicles
// and mounted guns (0x823DBBB0 aims along a soldier's gun, 0x8254A648 places a vehicle's wheels), and that of the
// physics when something touches the thing (0x82407BE0). So a thing leaves the physics before it loses its object, as
// where the game clears a thing away (0x82494118).
//
// The object also remembers the body's skeleton. So for a copy of the body it is made anew, not filled again: the game
// would take the copy's skeleton for a different one and drop the animation (0x82554D60 compares the addresses).

#include "game/level_areas/model_user.h"

#include <fmt/format.h>

#include "game/guest.h"
#include "game/level_areas/loaded_areas.h"
#include "game/program.h"

namespace cod3::level_areas {
namespace {

// In a thing's record. Multiplayer's record is 16 bytes shorter before all of these but the place.
constexpr uint32_t Field(uint32_t campaign) { return kMultiplayer ? campaign - 0x10 : campaign; }
constexpr uint32_t kPlace = 0x150;                    // x, y, z
constexpr uint32_t kArea = Field(0x1F0);              // kLevelsOwn: the level's own
constexpr uint32_t kHandle = Field(0x1F4);
constexpr uint32_t kModelObject = Field(0x1FC);
constexpr uint32_t kRagdoll = Field(0x208);           // a soldier's body as it falls; made with the soldier
constexpr uint32_t kDestruction = Field(0x20C);
constexpr uint32_t kPlayer = Field(0x210);            // these four: 0 when the thing isn't one
constexpr uint32_t kSoldier = Field(0x214);
constexpr uint32_t kVehicle = Field(0x21C);
constexpr uint32_t kMountedGun = Field(0x220);
constexpr uint32_t kBody = Field(0x22C);
constexpr uint32_t kClassName = Field(0x234);         // -> a text of the scripts, its letters from kTextLetters
constexpr uint32_t kAttachedHidden = Field(0x26D);    // a bit for each attached model
constexpr uint32_t kAttached = Field(0x3A0);          // kMostAttached times: the model, the bone's name (a text)
constexpr uint32_t kSpareBodies = Field(0x3D8);       // -> kSpareBodyCount models to change to (0: none)

constexpr uint32_t kLevelsOwn = 0xFFFFFFFF;
constexpr uint32_t kMostAttached = 7;
constexpr uint32_t kSpareBodyCount = 3;
constexpr uint32_t kTextLetters = 0xC;

constexpr uint32_t kObjectBody = 0x80;  // in a model object: the body it was built from
constexpr uint32_t kModelName = 0x48;   // in a model: -> its name

// The game's functions, each for the thing in r3.
constexpr uint32_t kBuildModelObject = COD3_ADDR(0x82554D60, 0x8257A6C8);
constexpr uint32_t kFreeModelObject = COD3_ADDR(0x8248F5F0, 0x824AD440);  // r4 = 1: and forget it
constexpr uint32_t kLeavePhysics = COD3_ADDR(0x82410A78, 0x82427840);
constexpr uint32_t kMakeRagdoll = COD3_ADDR(0x8240DC80, 0x82427170);      // gives its address
constexpr uint32_t kReleaseText = COD3_ADDR(0x82499648, 0x821DD9B0);      // r3: where the text is kept
constexpr uint32_t kFreeEntity = COD3_ADDR(0x8253D1A0, 0x82587928);       // G_FreeEntity
constexpr uint32_t kNeverComesBack = COD3_ADDR(0x825F3747, 0x825D467B);   // a byte: 0 for things of an unloaded area

}  // namespace

uint32_t ModelUser::Word(uint32_t place) const { return guest::ReadU32(base_, entity_ + place); }

uint32_t ModelUser::Area() const {
  const uint32_t area = Word(kArea);
  return area == kLevelsOwn ? LoadedAreas(base_).LevelsOwn() : area;
}

bool ModelUser::HasBodyFrom(const AreaAssets& assets) const {
  const uint32_t object = Word(kModelObject);
  return assets.GiveModel(Word(kBody)) ||
         (object != 0 && assets.GiveModel(guest::ReadU32(base_, object + kObjectBody)));
}

bool ModelUser::Uses(const AreaAssets& assets) const {
  if (HasBodyFrom(assets) || assets.GiveDestruction(Word(kDestruction))) return true;
  for (uint32_t i = 0; i < kMostAttached; ++i) {
    if (assets.GiveModel(Word(kAttached + 8 * i))) return true;
  }
  const uint32_t spares = Word(kSpareBodies);
  for (uint32_t i = 0; spares != 0 && i < kSpareBodyCount; ++i) {
    if (assets.GiveModel(guest::ReadU32(base_, spares + 4 * i))) return true;
  }
  return false;
}

bool ModelUser::LosesBody(const AreaAssets& going, const ModelCopies& copies) const {
  const uint32_t body = Word(kBody);
  return HasBodyFrom(going) && (body == 0 || (going.GiveModel(body) && copies.For(body, Area()).model == 0));
}

bool ModelUser::NeedsBody() const { return Word(kSoldier) != 0 || Word(kVehicle) != 0 || Word(kMountedGun) != 0; }

bool ModelUser::IsPlayer() const { return Word(kPlayer) != 0; }

std::string ModelUser::Exchange(const AreaAssets& going, const ModelCopies& copies) {
  changes_.clear();
  const bool had_ragdoll = Word(kRagdoll) != 0;
  if (HasBodyFrom(going)) ExchangeBody(going, copies);
  ExchangeAttached(going, copies);
  ExchangeSpareBodies(going, copies);
  if (going.GiveDestruction(Word(kDestruction))) {
    guest::WriteU32(base_, entity_ + kDestruction, 0);
    changes_ += ", can't break any more";
  }
  guest::Call(ctx_, base_).Invoke(kBuildModelObject, {entity_});
  if (had_ragdoll && Word(kRagdoll) == 0 && Word(kModelObject) != 0) {
    const auto ragdoll = static_cast<uint32_t>(guest::Call(ctx_, base_).Invoke(kMakeRagdoll, {entity_}));
    guest::WriteU32(base_, entity_ + kRagdoll, ragdoll);
  }
  return changes_;
}

void ModelUser::ExchangeBody(const AreaAssets& going, const ModelCopies& copies) {
  uint32_t body = Word(kBody);
  if (going.GiveModel(body)) body = InsteadOf(body, copies);
  if (body == 0) guest::Call(ctx_, base_).Invoke(kLeavePhysics, {entity_});
  guest::Call(ctx_, base_).Invoke(kFreeModelObject, {entity_, 1});
  guest::WriteU32(base_, entity_ + kBody, body);
}

// Without a copy: what the game's own function for taking a model off (0x825585E8) does with its place in the list.
void ModelUser::ExchangeAttached(const AreaAssets& going, const ModelCopies& copies) {
  for (uint32_t i = 0; i < kMostAttached; ++i) {
    const uint32_t attached = entity_ + kAttached + 8 * i;
    if (!going.GiveModel(guest::ReadU32(base_, attached))) continue;
    const uint32_t copy = InsteadOf(guest::ReadU32(base_, attached), copies);
    guest::WriteU32(base_, attached, copy);
    if (copy != 0) continue;
    guest::Call(ctx_, base_).Invoke(kReleaseText, {attached + 4});
    const uint8_t hidden = guest::ReadU8(base_, entity_ + kAttachedHidden);
    guest::WriteU8(base_, entity_ + kAttachedHidden, static_cast<uint8_t>(hidden & ~(1u << i)));
  }
}

void ModelUser::ExchangeSpareBodies(const AreaAssets& going, const ModelCopies& copies) {
  const uint32_t spares = Word(kSpareBodies);
  for (uint32_t i = 0; spares != 0 && i < kSpareBodyCount; ++i) {
    const uint32_t spare = guest::ReadU32(base_, spares + 4 * i);
    if (going.GiveModel(spare)) guest::WriteU32(base_, spares + 4 * i, InsteadOf(spare, copies));
  }
}

uint32_t ModelUser::InsteadOf(uint32_t model, const ModelCopies& copies) {
  const ModelCopy copy = copies.For(model, Area());
  if (copy.model == 0) {
    changes_ += fmt::format(", lets go of {}", ModelName(model));
  } else {
    changes_ += fmt::format(", takes {}'s copy of {}", LoadedAreas(base_).Name(copy.area), ModelName(model));
  }
  return copy.model;
}

void ModelUser::Remove() {
  guest::WriteU8(base_, kNeverComesBack, 0);
  guest::Call(ctx_, base_).Invoke(kFreeEntity, {entity_, 0});
}

std::string ModelUser::ModelName(uint32_t model) const {
  return model == 0 ? "no body" : guest::ReadString(base_, guest::ReadU32(base_, model + kModelName), 64);
}

std::string ModelUser::Description() const {
  const uint32_t class_name = Word(kClassName);
  return fmt::format("{} {:04X} ({}) of {} at {:.0f} {:.0f} {:.0f}",
                     class_name == 0 ? "?" : guest::ReadString(base_, class_name + kTextLetters, 64), Word(kHandle),
                     ModelName(Word(kBody)), LoadedAreas(base_).Name(Area()), guest::ReadF32(base_, entity_ + kPlace),
                     guest::ReadF32(base_, entity_ + kPlace + 4), guest::ReadF32(base_, entity_ + kPlace + 8));
}

}  // namespace cod3::level_areas
