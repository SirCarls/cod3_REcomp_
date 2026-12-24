// cod3mp - what a view remembers from picture to picture is its own player's, with up to four players on one screen.
//
// The fault (owner, 2026-12-22: "double check split-screen clocks too"; found by reading the game's code). The game
// remembers these three things in one place of its memory for all players, although it works them out for each view:
//
//   the sprinting gun (0x824535A8)    how far the gun has moved to where it is held while sprinting, 0 to 1. While one
//                                     player sprints and another walks, each picture moves it up for the one and down
//                                     again for the other, so the sprinting player's gun never gets there.
//   the concussion fade (0x82449E68)  how white the picture still is in the last quarter of a concussion. While another
//                                     player's concussion is younger, it is set back to full in every picture.
//   the mounted gun tint (0x8244C818) a pale tint that each shot of a mounted machine gun raises (0x82592690 and
//                                     0x82592840, for a gun in the world and one on a vehicle) and each view lowers by
//                                     the picture's time. Every view showed it, and it faded once per view: twice as
//                                     fast with two players, four times as fast with four.
//
// The vehicle camera's height is a fourth such value: game/vehicle_camera.cpp.
//
// The fix: each is an OwnValue, so a view finds what its own player left there, and a shot raises the tint of the
// player who fires. The game's own functions do the rest, unchanged. This differs from the console, where the fault
// is the same; cod3_split_screen_own_values off gives the console's picture. The campaign has one player and none of
// this.

#include <cstdint>

#include <rex/cvar.h>
#include <rex/hook.h>

#include "game/guest.h"
#include "game/split_screen/local_players.h"
#include "game/split_screen/own_value.h"
#include "game/split_screen/tracer_count.h"
#include "game/split_screen/view_clock_watch.h"
#include "game/view_time.h"

#if defined(COD3_MP)  // only the multiplayer program has these functions and addresses

REXCVAR_DECLARE(bool, cod3_debug_split_screen_values);  // own_value.cpp

namespace {

using cod3::split_screen::LocalPlayers;
using cod3::split_screen::OwnValue;
using cod3::split_screen::TracerCount;
using cod3::split_screen::ViewClockWatch;

constexpr uint32_t kGunnerOfMountedGun = 0x1B0;  // a mounted gun on a vehicle: the handle of the soldier at it

// The views' values, one of each for the program.
struct ViewValues {
  static ViewValues& Get() {
    static ViewValues values;
    return values;
  }

  OwnValue sprinting_gun{"sprinting gun", {{0x82C9DFC8, 0}}};
  // the white's strength (1 at first), and the milliseconds that were left when it began to fade (0: not begun)
  OwnValue concussion_fade{"concussion fade", {{0x825D6A1C, 0x3F800000}, {0x82BCC850, 0}}};
  OwnValue mounted_gun_tint{"mounted gun tint", {{0x82BCC854, 0}}};
  ViewClockWatch clocks;
};

}  // namespace

// The held gun's place while sprinting, once per view.
REX_EXTERN(__imp__sub_824535A8);
REX_HOOK_RAW(sub_824535A8) {
  ViewValues::Get().sprinting_gun.RunFor(LocalPlayers(base).Current(), __imp__sub_824535A8, ctx, base);
}

// The concussion's white, once per view.
REX_EXTERN(__imp__sub_82449E68);
REX_HOOK_RAW(sub_82449E68) {
  ViewValues::Get().concussion_fade.RunFor(LocalPlayers(base).Current(), __imp__sub_82449E68, ctx, base);
}

// The mounted gun's tint: fades it and draws it, once per view.
REX_EXTERN(__imp__sub_8244C818);
REX_HOOK_RAW(sub_8244C818) {
  ViewValues& values = ViewValues::Get();
  const int player = LocalPlayers(base).Current();
  if (REXCVAR_GET(cod3_debug_split_screen_values)) {
    const cod3::ViewTime time(base);
    values.clocks.SawView(player, time);
    TracerCount::Shared().SawView(time);
  }
  values.mounted_gun_tint.RunFor(player, __imp__sub_8244C818, ctx, base);
}

// A mounted gun in the world works for its gunner (r4) and raises the tint when it fires.
REX_EXTERN(__imp__sub_82592690);
REX_HOOK_RAW(sub_82592690) {
  const int gunner = LocalPlayers(base).WhoIs(ctx.r4.u32);
  ViewValues::Get().mounted_gun_tint.RunFor(gunner, __imp__sub_82592690, ctx, base);
}

// The same for a gun (r3) that names its gunner itself.
REX_EXTERN(__imp__sub_82592840);
REX_HOOK_RAW(sub_82592840) {
  const int gunner = LocalPlayers(base).WhoHas(cod3::guest::ReadU32(base, ctx.r3.u32 + kGunnerOfMountedGun));
  ViewValues::Get().mounted_gun_tint.RunFor(gunner, __imp__sub_82592840, ctx, base);
}

#endif  // COD3_MP
