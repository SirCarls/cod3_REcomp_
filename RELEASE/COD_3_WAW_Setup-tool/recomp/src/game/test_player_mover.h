// cod3 and cod3mp - [world-gaps] 2026-12-22 (tests only): puts a player of this screen at an exact place.
//
// It makes the three calls the game's own setviewpos command makes (campaign Cmd_SetViewpos_f 0x82543048, cod3mp
// 0x82565688: move the player, turn the view, link the player into the world). Like setviewpos it does nothing while
// sv_cheats is 0. Used on the game's own thread only.
#pragma once

#include <cstdint>

#include "game/guest.h"

namespace cod3::test {

// Where a player stands and which way they look.
struct Place {
  float x = 0, y = 0, z = 0;  // the feet, in game units
  float yaw = 0, pitch = 0;   // degrees; pitch down is positive
};

// Moves a player of this screen the way the game's own setviewpos command does.
class PlayerMover {
 public:
  enum class Then { kStand, kFloat };  // fall to the ground and walk again, or stay in the air (the game's noclip)

  // Moves player `number` (from 0). False, with a line in the log, when cheats are off or there is no such player.
  bool Put(PPCContext& ctx, uint8_t* base, int number, const Place& place, Then then);

  // Where that player stands and looks; false when there is no such player.
  static bool Where(uint8_t* base, int number, Place* place);

 private:
  bool HasBlock();

  uint32_t block_ = 0;  // game memory for the place and the angles, taken once
};

}  // namespace cod3::test
