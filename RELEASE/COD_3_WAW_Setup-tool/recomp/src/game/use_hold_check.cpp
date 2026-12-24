// cod3 - the game's Use check in real time (see use_hold_check.h).

#include "game/use_hold_check.h"

#include <limits>

#include <rex/cvar.h>
#include <rex/logging.h>

#include "game/guest.h"
#include "game/program.h"

REXCVAR_DECLARE(bool, cod3_debug_use_hold);

namespace cod3::use_hold {
namespace {

// What the check itself reads (campaign 0x8254A460, cod3mp 0x8256B478): the entity's client, and there the level time
// of the press.
constexpr uint32_t kEntityClient = kMultiplayer ? 0x200 : 0x210;
constexpr uint32_t kUseTime = kMultiplayer ? 2212 : 0x654;

// The two answers: the hold is over at once, or not yet.
constexpr uint32_t kOver = 0, kNotYet = std::numeric_limits<int32_t>::max();

}  // namespace

uint32_t UseHoldCheck::HoldTimeForGame(uint8_t* base, uint32_t entity, int player, int needed_ms, const char* device,
                                       int32_t now) {
  const int held = clock_.HeldMs(player, now);
  if (held < needed_ms) return kNotYet;
  const int32_t press = guest::ReadS32(base, guest::ReadU32(base, entity + kEntityClient) + kUseTime);
  if (REXCVAR_GET(cod3_debug_use_hold) && press != logged_press_[size_t(player)]) {
    logged_press_[size_t(player)] = press;
    REXLOG_INFO("cod3: Use taken: player {} on the {}, held {} ms of {}", player + 1, device, held, needed_ms);
  }
  return kOver;
}

}  // namespace cod3::use_hold
