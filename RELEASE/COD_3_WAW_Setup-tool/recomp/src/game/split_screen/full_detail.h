// cod3mp - full detail in split screen: what the console left out with two or more players is drawn again.
//
// The console saved time by leaving things out of the picture when people share the screen. With
// cod3_split_screen_full_detail on (as it is unless changed) two things are restored; off gives the console's picture.
//
// The players' muzzle flash and smoke: where the game leaves them out it asks how many people share the screen, and
// makes no picture for two or more. That question is answered with "one" (gun_effect_views.h says who sees them).
// The tracers of the players' bullets, in the views of the others (tracer_views.h).
#pragma once

#include <cstdint>

namespace cod3::split_screen {

// Says whether what the console left out for two or more players is shown.
class FullDetail {
 public:
  // The setting.
  static bool Wanted();

  // Whether something is being restored now: the setting is on and two or more people share the screen.
  static bool Restores(uint8_t* base);
};

}  // namespace cod3::split_screen
