// cod3 - the people who play on this screen (see local_players.h).

#include "game/split_screen/local_players.h"

#include "game/addresses.h"
#include "game/guest.h"
#include "game/program.h"

namespace cod3::split_screen {
namespace {

constexpr uint32_t kSoldiers = COD3_ADDR(0x82A2AB40, 0x82BCC7FC);  // -> a list; from +4: each local player's entity
constexpr uint32_t kFirstSoldier = 4;

// All things in the world by number: 8 bytes each, the thing and its generation. A handle holds the number (its low
// 14 bits) and the generation, so it stops working when the thing is gone and its number is given to another.
constexpr uint32_t kEntities = COD3_ADDR(0x82A2DCD0, 0x82BD1FC0);
constexpr uint32_t kMostEntities = 0x1000;
constexpr uint32_t kNumberBits = 14;
constexpr uint32_t kNumberMask = (1u << kNumberBits) - 1;

#if defined(COD3_MP)
constexpr uint32_t kPlayerCount = 0x82BCC878;
constexpr uint32_t kPlayerStates = 0x82C7A328;  // one word for each player, this far apart:
constexpr uint32_t kPlayerStateSize = 0xC88;
constexpr uint32_t kInTheMatch = 2;
#endif

}  // namespace

int LocalPlayers::Current() const {
  const uint32_t player = guest::ReadU32(base_, addr::kActiveLocalClient);
  return player < kMostPlayers ? static_cast<int>(player) : kNotLocal;
}

int LocalPlayers::WhoIs(uint32_t entity) const {
  const uint32_t soldiers = guest::ReadU32(base_, kSoldiers);
  if (entity == 0 || soldiers == 0) return kNotLocal;
  for (int player = 0; player < kMostPlayers; ++player) {
    if (guest::ReadU32(base_, soldiers + kFirstSoldier + 4 * player) == entity) return player;
  }
  return kNotLocal;
}

int LocalPlayers::Count() const {
#if defined(COD3_MP)
  return guest::ReadS32(base_, kPlayerCount);
#else
  return 1;
#endif
}

bool LocalPlayers::Plays(int player) const {
#if defined(COD3_MP)
  return guest::ReadU32(base_, kPlayerStates + kPlayerStateSize * player) == kInTheMatch;
#else
  return player == 0;
#endif
}

uint32_t LocalPlayers::SoldierOf(int player) const {
  const uint32_t soldiers = guest::ReadU32(base_, kSoldiers);
  return soldiers == 0 ? 0 : guest::ReadU32(base_, soldiers + kFirstSoldier + 4 * player);
}

int LocalPlayers::WhoHas(uint32_t handle) const { return WhoIs(EntityOf(handle)); }

uint32_t LocalPlayers::EntityOf(uint32_t handle) const {
  const uint32_t number = handle & kNumberMask;
  if (number >= kMostEntities) return 0;
  const uint32_t place = kEntities + 8 * number;
  return guest::ReadU32(base_, place + 4) == handle >> kNumberBits ? guest::ReadU32(base_, place) : 0;
}

}  // namespace cod3::split_screen
