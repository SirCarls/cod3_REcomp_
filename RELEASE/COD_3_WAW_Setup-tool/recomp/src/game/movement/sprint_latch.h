// cod3 - what a tap of the sprint button does, for one player.
//
// Sprint is the game's own button (kbutton 15 -> usercmd bit 2) and it is held while the player holds the key or the
// controller's button: that never changes, whatever the player picks. The player's choice is only about a short tap:
//   Hold         a tap is a very short sprint
//   Tap or hold  a tap keeps sprinting. It ends when the player stops moving forward, aims, fires, crouches or goes
//                prone, runs out of breath, dies, mounts a gun or gets into a vehicle, taps sprint again, or when the
//                game stops making commands (a menu, a pause, a level change)
//
// Root cause this replaces (owner 2026-12-22: "the hold XXms selection seems to break hold to sprint"): the old toggle
// threw a held button away. A press while standing, or one still held after aiming or firing, did nothing until it was
// let go and pressed again.
//
// The tap's sprint is one IN_KeyDown and one IN_KeyUp under a key number of its own (kKeyAux3), so the real button and
// the tap never let go of each other. Tap or hold is told by the clock, never by a number of frames.
//
// Plain logic: no game address, no allocation. One per player; tap_sprint.h carries out its answers.
#pragma once

#include <cstdint>

namespace cod3::movement {

enum class SprintMode { kHold, kTapOrHold };

// What the player's machine knows about the player now.
struct PlayerView {
  bool valid = false;
  uint32_t pm_flags = 0;
  int pm_type = 0;
  uint32_t flags2 = 0;
  bool in_binoculars = false;
};

// The finished usercmd, as the game built it.
struct CommandView {
  int forwardmove = 0;
  uint32_t buttons = 0;
  int server_time = 0;
};

// Turns a tap of one player's sprint button into a sprint that lasts until they stop, aim, fire or tap again.
class SprintLatch {
 public:
  enum class Step { kNone, kPress, kRelease };  // what to do with the tap's own holder

  // The button became sprint (not hold breath, not the binoculars) and went up again; `time` in milliseconds.
  Step ButtonDown(int time, SprintMode mode);
  Step ButtonUp(int time, SprintMode mode);

  struct Verdict {
    Step step = Step::kNone;
    bool clear_button = false;  // take sprint out of this same command: the end is immediate
  };
  // Once per usercmd, after the game finished it. `now_ms` is the PC's clock.
  Verdict OnCommand(const CommandView& command, const PlayerView& view, SprintMode mode, bool sprint_allowed,
                    int64_t now_ms);

  // A level starts or the player leaves.
  Step Reset();

  bool on() const { return on_; }
  int last_forwardmove() const { return last_forwardmove_; }

  // A press this short is a tap. The game's own line between a press and a hold (g_useholdtime with every layout).
  static constexpr int kTapMs = 250;
  // The server hasn't sprinted for this long although the button is held: it can't now, so the tap ends.
  static constexpr int kRefusedMs = 250;
  // No command for this long: a menu, a pause or a loading screen. A slow frame is never this long.
  static constexpr int64_t kCommandGapMs = 2000;

 private:
  bool MustEnd(const CommandView& command, const PlayerView& view);

  bool on_ = false;            // a tap keeps the button down
  bool was_on_ = false;        // it did when the button went down: this tap ends it
  bool down_ = false;
  int down_time_ = 0;
  int commands_while_down_ = 0;
  int last_forwardmove_ = 0;
  int64_t last_command_ms_ = 0;
  int refused_since_ = -1;     // server time since when the server doesn't sprint under the tap
};

}  // namespace cod3::movement
