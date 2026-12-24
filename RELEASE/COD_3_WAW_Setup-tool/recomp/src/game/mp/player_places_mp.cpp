// cod3mp - [online-tests] 2026-12-22 damaged network messages are refused.
//
// A player's record in the messages 0x1F, 0x20 and 0x21 names the player's place (player_places.h). The game's reader
// takes the number 24 for a place, and the handler of 0x21 (0x82405158) then writes behind the last one. A record without
// a place gets the reader's own answer for one it can't read, and the game drops the message.

#include "game/mp/player_places.h"

#include <cstdint>

#include <rex/hook.h>
#include <rex/logging.h>

#include "game/guest.h"
#include "x360_native/network/first_warnings.h"

// Reads a player's record: (the message's bits, the record); the record's first byte is the place.
REX_EXTERN(__imp__sub_823DC0A0);
REX_HOOK_RAW(sub_823DC0A0) {
  static x360_native::network::FirstWarnings warnings(8);
  const uint32_t record = ctx.r4.u32;
  __imp__sub_823DC0A0(ctx, base);
  const bool readable = ctx.r3.u8 != 0;
  if (!readable || cod3::mp::PlayerPlaces::Has(cod3::guest::ReadU8(base, record))) return;
  if (warnings.Next()) REXLOG_WARN("cod3mp: a damaged message refused: it names a player's place that doesn't exist");
  ctx.r3.u64 = 0;
}
