// cod3 - one local player's sprint button, joined to the game: SprintLatch (sprint_latch.h) decides what a tap leaves
// behind, this carries it out on the game's own button (kbutton 15) and on the finished usercmd. Both programs.
//
// The game's thread only.
#pragma once

#include <cstdint>

#include <rex/hook.h>

#include "game/movement/program.h"
#include "game/movement/sprint_latch.h"

namespace cod3::movement {

class SprintLog;

// Carries out one player's taps on the game's own sprint button.
class TapSprint {
 public:
  // `player` is the local player, 0 to 3; `program` the game program this build is.
  TapSprint(int player, const Program& program) : player_(player), program_(program) {}

  // The game has just pressed or let go of its sprint button for a key or a controller's button.
  void ButtonDown(PPCContext& ctx, uint8_t* base, int time);
  void ButtonUp(PPCContext& ctx, uint8_t* base, int time);

  // The game finished usercmd `cmd`, first of the two: true when its clock went back (a new level or match), which ends
  // the tap's sprint and starts everything afresh.
  bool StartsAfresh(PPCContext& ctx, uint8_t* base, uint32_t cmd);
  // Then keeps or ends the tap's sprint.
  void Finish(PPCContext& ctx, uint8_t* base, uint32_t cmd, const PlayerView& view, bool sprint_allowed,
              SprintLog& log);

  bool on() const { return latch_.on(); }
  int last_forwardmove() const { return latch_.last_forwardmove(); }

 private:
  void Carry(PPCContext& ctx, uint8_t* base, SprintLatch::Step step, int time) const;

  int player_;
  const Program& program_;
  SprintLatch latch_;
  int last_time_ = 0;  // the last usercmd's server time
};

}  // namespace cod3::movement
