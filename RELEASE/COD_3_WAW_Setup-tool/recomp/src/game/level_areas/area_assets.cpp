// cod3 - what one area of a level brought along (see area_assets.h).
//
// Read in the game: 0x820C3F60 finds an asset by name. It goes through the lists of the areas a thing may use and
// returns the bare address of the asset; nobody notes down that it is in use. Both programs do it the same way.

#include "game/level_areas/area_assets.h"

#include "game/guest.h"
#include "game/program.h"

namespace cod3::level_areas {
namespace {

// The game's books for each kind of asset. In them, from +4, one word for each area: its list (0: not loaded).
constexpr uint32_t kModelBooks = COD3_ADDR(0x82A2ABB8, 0x82BCC88C);        // XModelManager
constexpr uint32_t kMeshBooks = COD3_ADDR(0x82A2ABBC, 0x82BCC890);         // XModelPartsManager
constexpr uint32_t kDestructionBooks = COD3_ADDR(0x82A2AD4C, 0x82BCCA80);  // DestructibleBank
constexpr uint32_t kFirstArea = 4;

// In an area's list:
constexpr uint32_t kAssetCount = 0x10;
constexpr uint32_t kAssetAddresses = 0x14;

// In a model: its detail levels, a word each (0: the model has no such level), and in a level its mesh.
constexpr uint32_t kDetailLevels = 0x24;
constexpr uint32_t kMostDetailLevels = 5;
constexpr uint32_t kLevelMesh = 8;

}  // namespace

AreaAssets::AreaAssets(uint32_t area, uint8_t* base)
    : base_(base),
      models_(Listed(kModelBooks, area, base)),
      meshes_(Listed(kMeshBooks, area, base)),
      destructions_(Listed(kDestructionBooks, area, base)) {}

bool AreaAssets::GiveModel(uint32_t model) const {
  if (model == 0) return false;
  if (models_.contains(model)) return true;
  for (uint32_t level = 0; level < kMostDetailLevels; ++level) {
    const uint32_t detail = guest::ReadU32(base_, model + kDetailLevels + 4 * level);
    if (detail != 0 && meshes_.contains(guest::ReadU32(base_, detail + kLevelMesh))) return true;
  }
  return false;
}

bool AreaAssets::GiveDestruction(uint32_t destruction) const { return destructions_.contains(destruction); }

std::unordered_set<uint32_t> AreaAssets::Listed(uint32_t books, uint32_t area, uint8_t* base) {
  std::unordered_set<uint32_t> assets;
  const uint32_t areas = guest::ReadU32(base, books);
  const uint32_t list = areas == 0 ? 0 : guest::ReadU32(base, areas + kFirstArea + 4 * area);
  if (list == 0) return assets;
  const uint32_t count = guest::ReadU32(base, list + kAssetCount);
  const uint32_t addresses = guest::ReadU32(base, list + kAssetAddresses);
  assets.reserve(count);
  for (uint32_t i = 0; i < count; ++i) {
    const uint32_t asset = guest::ReadU32(base, addresses + 4 * i);
    if (asset != 0) assets.insert(asset);
  }
  return assets;
}

}  // namespace cod3::level_areas
