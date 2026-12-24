// cod3mp - full detail in split screen (see full_detail.h).

#include "game/split_screen/full_detail.h"

#include <rex/cvar.h>
#include <rex/ppc.h>

#include "game/split_screen/local_players.h"

REXCVAR_DEFINE_BOOL(cod3_split_screen_full_detail, true, "cod3/Video",
                    "Split screen: draw the players' muzzle flash and smoke, and the tracers of their bullets for the "
                    "others. Off: left out, as on the console")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

namespace cod3::split_screen {

bool FullDetail::Wanted() { return REXCVAR_GET(cod3_split_screen_full_detail); }

bool FullDetail::Restores(uint8_t* base) { return Wanted() && LocalPlayers(base).Count() >= 2; }

}  // namespace cod3::split_screen

// The game has just read how many people share the screen and is about to leave the shooter's own muzzle flash and smoke
// out for two or more (0x82554EF8, mp/config/codmp.toml). gun_effect_views.cpp shows each to the right players.
void Cod3MpPlayersForDetail(PPCRegister& players) {
  if (players.s32 > 1 && cod3::split_screen::FullDetail::Wanted()) players.s64 = 1;
}
