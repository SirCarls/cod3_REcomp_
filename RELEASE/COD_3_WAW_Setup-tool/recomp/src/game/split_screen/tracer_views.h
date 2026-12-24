// cod3mp - in split screen, the others on the screen see the tracers of a player's bullets.
//
// The game makes no tracer for a bullet of the player it works for, because nobody sees their own tracers. A bullet
// fired on this machine is handled once, while the game works for its shooter, so with two or more players on the
// screen none of their bullets had a tracer in anybody's view. Tracers of everybody else are drawn in every view.
//
// TracerViews lets the game handle such a bullet for one of the others, so that it leaves the gun in the soldier's
// hands with the game's own chance, and keeps the tracer out of the shooter's view.
#pragma once

#include <cstdint>
#include <unordered_map>

#include <rex/ppc.h>

#include "game/split_screen/local_players.h"

namespace cod3::split_screen {

// Has the tracers of the players' bullets made, and leaves them out of the shooter's own view.
class TracerViews {
 public:
  static TracerViews& Shared();

  // Around the game's function for a bullet that hit something (r3 names the shooter).
  void BulletHit(PPCContext& ctx, uint8_t* base);

  // The game has just made a tracer.
  void TracerMade(uint8_t* base);

  // Whether the view the game draws now shows this tracer.
  bool ViewShows(uint32_t tracer, uint8_t* base) const;

 private:
  static int AnotherPlayer(int player, uint8_t* base);  // kNotLocal: they are alone

  int shooter_ = kNotLocal;                        // of the bullet being handled, when their view must not show it
  std::unordered_map<uint32_t, int> hidden_from_;  // by the tracer's place in the game's memory; the game reuses these
};

}  // namespace cod3::split_screen
