// cod3 - what the campaign's sprint, hold breath and binoculars buttons mean at each press.
//
// The commands +sprint, +sprintbreath and their "-" halves are empty in the campaign's retail code; the port fills
// them in as the multiplayer program has them. This class says which of the game's buttons a press becomes; the glue
// (sprint_sp.cpp) carries the answer out with the game's IN_KeyDown / IN_KeyUp. What a short tap of sprint leaves
// behind is SprintLatch's (sprint_latch.h).
//
// Each key is its own holder, so a controller and a keyboard don't release each other.
//
// Plain logic: no game address (program.h has those), no allocation.

#pragma once

#include <cstdint>

#include "game/movement/sprint_latch.h"

namespace cod3::movement {

// One thing for the glue to do with the game's buttons.
struct KeyAction {
  enum Kind : uint8_t { kNone, kPress, kRelease, kHoldBreathPress, kHoldBreathRelease };
  Kind kind = kNone;
  int key = 0;
  int time = 0;
};

class SprintInput {
 public:
  // +sprint / -sprint (key: the key or pad button, -1 when typed; time: ms).
  KeyAction OnSprintDown(int key, int time, bool enabled);
  KeyAction OnSprintUp(int key, int time);
  // +sprintbreath / -sprintbreath (World at War's Shift): hold breath while
  // aiming, sprint otherwise.
  KeyAction OnSprintBreathDown(int key, int time, bool enabled, bool aiming);
  KeyAction OnSprintBreathUp(int key, int time);
  // The pad's L3 (+binoculars in layouts A, B and D): sprint while the stick
  // pushes forward (`forwardmove`, of 127) and the player isn't using the
  // binoculars; binoculars as before otherwise. `handled` is false when the
  // game's own binoculars should run.
  KeyAction OnBinocularsDown(int key, int time, bool enabled, const PlayerView& view, int forwardmove, bool* handled);
  KeyAction OnBinocularsUp(int key, int time, bool* handled);

  void Reset() { l3_sprint_ = false; }

 private:
  bool breath_held_ = false;    // +sprintbreath became hold breath
  int breath_key_ = 0;
  bool l3_sprint_ = false;      // the pad's L3 press became sprint
};

// Forward on the stick needed for the pad's L3 to mean sprint (of 127).
inline constexpr int kPadSprintForward = 64;

}  // namespace cod3::movement
