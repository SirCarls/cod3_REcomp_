// cod3 and cod3mp - tests only: puts a player of this screen at an exact place (see test_player_mover.h).
#include "game/test_player_mover.h"

#include <rex/logging.h>
#include <rex/system/kernel_state.h>

#include "game/addresses.h"
#include "game/program.h"
#include "game/split_screen/local_players.h"

namespace cod3::test {
namespace {

namespace cheat = cod3::addr::cheats;

// The game's functions, as ride_test.cpp found and uses them.
constexpr uint32_t kMove = COD3_ADDR(0x8253D020, 0x8255E118);
constexpr uint32_t kTurnView = COD3_ADDR(0x82540168, 0x82560C28);
constexpr uint32_t kLink = COD3_ADDR(0x82513198, 0x82530720);

constexpr uint32_t kEntityPlace = 0x150, kEntityAngles = 0x160;  // three numbers each; the angles: pitch, yaw, roll
constexpr uint32_t kBlockAngles = 0x10, kBlockBytes = 0x20;      // in our block: the place first, then the angles

bool IsObject(uint32_t address) { return address >= 0x10000 && (address & 3) == 0; }

uint32_t SoldierOf(uint8_t* base, int number) {
  const uint32_t soldier = split_screen::LocalPlayers(base).SoldierOf(number);
  return IsObject(soldier) ? soldier : 0;
}

}  // namespace

bool PlayerMover::Put(PPCContext& ctx, uint8_t* base, int number, const Place& place, Then then) {
  if (guest::ReadS32(base, cheat::kCheatsVmCvar + cheat::kVmCvarInteger) == 0) {
    REXLOG_WARN("cod3: test: player {} not moved, sv_cheats is 0", number + 1);
    return false;
  }
  const uint32_t soldier = SoldierOf(base, number);
  const uint32_t client = soldier ? guest::ReadU32(base, soldier + cheat::kEntClient) : 0;
  if (!IsObject(client) || !HasBlock()) {
    REXLOG_WARN("cod3: test: no player {} to move", number + 1);
    return false;
  }
  guest::WriteF32(base, block_, place.x);
  guest::WriteF32(base, block_ + 4, place.y);
  guest::WriteF32(base, block_ + 8, place.z);
  guest::WriteF32(base, block_ + kBlockAngles, place.pitch);
  guest::WriteF32(base, block_ + kBlockAngles + 4, place.yaw);
  guest::WriteF32(base, block_ + kBlockAngles + 8, 0.0f);
  guest::WriteU32(base, client + cheat::kClientNoclip, then == Then::kFloat ? 1 : 0);
  guest::Call call(ctx, base);
  call.Invoke(kMove, {soldier, block_});
  call.Invoke(kTurnView, {soldier, block_ + kBlockAngles});
  call.Invoke(kLink, {soldier});
  REXLOG_INFO("cod3: test: player {} at {:.1f} {:.1f} {:.1f}, yaw {:.1f}, pitch {:.1f}", number + 1, place.x, place.y,
              place.z, place.yaw, place.pitch);
  return true;
}

bool PlayerMover::Where(uint8_t* base, int number, Place* place) {
  const uint32_t soldier = SoldierOf(base, number);
  if (soldier == 0) return false;
  place->x = guest::ReadF32(base, soldier + kEntityPlace);
  place->y = guest::ReadF32(base, soldier + kEntityPlace + 4);
  place->z = guest::ReadF32(base, soldier + kEntityPlace + 8);
  place->pitch = guest::ReadF32(base, soldier + kEntityAngles);
  place->yaw = guest::ReadF32(base, soldier + kEntityAngles + 4);
  return true;
}

bool PlayerMover::HasBlock() {
  if (block_) return true;
  auto* state = rex::system::kernel_state();
  if (state && state->memory()) block_ = state->memory()->SystemHeapAlloc(kBlockBytes);
  return IsObject(block_);
}

}  // namespace cod3::test
