// cod3mp - the one hook on CL_FinishMove, the last step of making a player's usercmd. Everything the port adds to a
// finished command of a local player is called from here, in order.

#include <cstdint>

#include <rex/hook.h>

#include "game/guest.h"
#include "game/movement/program_mp.h"
#include "game/movement/sprint_mp.h"
#include "game/sticky_aim.h"

// CL_FinishMove(usercmd_t* cmd), once per command, with the local client it is for in client_active_index.
REX_EXTERN(__imp__CL_FinishMove);
REX_HOOK_RAW(CL_FinishMove) {
  const uint32_t cmd = ctx.r3.u32;
  __imp__CL_FinishMove(ctx, base);
  if (!cmd) return;
  const uint32_t player = cod3::guest::ReadU32(base, cod3::movement::kMultiplayer.client_active_index);
  cod3::movement::FinishSprint(ctx, base, cmd);
  cod3::sticky_aim::MarkCommand(base, cmd, player);
}
