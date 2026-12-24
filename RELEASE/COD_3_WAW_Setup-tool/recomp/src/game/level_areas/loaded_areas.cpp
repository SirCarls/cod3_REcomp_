// cod3 - the areas of a level that are in memory now (see loaded_areas.h).
//
// Read in the game (campaign addresses, the same in multiplayer): 0x8245B990 makes an area's record, 0x82458668 finds
// it by its number, 0x82462FB0 carries on what is being done with each area, and 0x824720F8 reads the number of the
// level's own area.

#include "game/level_areas/loaded_areas.h"

#include "game/guest.h"
#include "game/program.h"

namespace cod3::level_areas {
namespace {

constexpr uint32_t kLoader = COD3_ADDR(0x82A2AB6C, 0x82BCC828);  // -> what loads and unloads the areas
constexpr uint32_t kLevelsOwnArea = 0x28;                          // in it: a number
constexpr uint32_t kRecords = 0x2C;                                // in it: a word for each area, -> its record

// In an area's record:
constexpr uint32_t kAreaName = 0xC;                    // "zn01": the letters themselves, 63 at most
constexpr uint32_t kWork = COD3_ADDR(0xC4, 0x10C);     // what is being done with it: 1 loading, 2 unloading, or
constexpr uint32_t kNoWork = 0;                        // nothing: it is loaded, or was never asked for

}  // namespace

uint32_t LoadedAreas::LevelsOwn() const {
  return guest::ReadU32(base_, guest::ReadU32(base_, kLoader) + kLevelsOwnArea);
}

uint32_t LoadedAreas::Record(uint32_t area) const {
  return area < kMost ? guest::ReadU32(base_, guest::ReadU32(base_, kLoader) + kRecords + 4 * area) : 0;
}

bool LoadedAreas::Stays(uint32_t area) const {
  if (area == LevelsOwn()) return true;
  const uint32_t record = Record(area);
  return record != 0 && guest::ReadU32(base_, record + kWork) == kNoWork;
}

std::string LoadedAreas::Name(uint32_t area) const {
  const uint32_t record = Record(area);
  return record == 0 ? "the level" : guest::ReadString(base_, record + kAreaName, 64);
}

}  // namespace cod3::level_areas
