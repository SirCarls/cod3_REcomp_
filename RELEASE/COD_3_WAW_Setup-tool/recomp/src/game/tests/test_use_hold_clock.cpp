// Tests of how long Use was really held (game/use_hold_clock.h), as real play: four players at once, each with their own
// hold time, at every frame rate from 3 to 1000 a second. The game hands a press over in the next frame, keeps a tapped
// key down for two frames, and looks at Use once a frame.
#include <cstdio>
#include <string>

#include "game/use_hold_clock.h"

using cod3::use_hold::HoldClock;

namespace {
// Counts the checks and prints the ones that fail.
class Checks {
 public:
  void That(bool ok, const std::string& what) {
    ++done_;
    if (ok) return;
    ++failed_;
    std::printf("FAILED: %s\n", what.c_str());
  }
  int Report() const {  // the program's exit code
    std::printf("%d checks, %d failed\n", done_, failed_);
    return failed_ ? 1 : 0;
  }

 private:
  int done_ = 0, failed_ = 0;
};

// One player's finger on their Use button, and what the game sees of it.
struct Finger {
  int player, needed_ms;
  int32_t down_ms, up_ms;
  int32_t frames_down = 0;
  int32_t taken_ms = -1;  // when the check first said the hold was over

  void Frame(HoldClock& clock, int32_t frame_start, int32_t frame_end) {
    const int key = 200 + player;
    if (down_ms >= frame_start && down_ms < frame_end) clock.ButtonDown(player, key, down_ms, frame_end), frames_down = 1;
    if (frames_down == 0) return;
    if (up_ms < frame_end && frames_down > 2) {  // the game lets go: at least two frames after the press
      clock.ButtonUp(player, key, up_ms);
      frames_down = 0;
      return;
    }
    if (up_ms < frame_end) clock.ButtonUp(player, key, up_ms);  // its time is known before the game lets go
    ++frames_down;
    if (taken_ms < 0 && clock.HeldMs(player, frame_end) >= needed_ms) taken_ms = frame_end;
  }
};

void PlayAt(int fps, Checks& checks) {
  HoldClock clock;
  constexpr int32_t kStart = 100000;
  Finger fingers[] = {{0, 0, kStart + 7, kStart + 107}, {1, 250, kStart + 3, kStart + 2003},
                      {2, 400, kStart + 11, kStart + 2011}, {3, 250, kStart + 5, kStart + 105}};
  for (int frame = 0; frame * 1000 / fps < 3000; ++frame)
    for (Finger& finger : fingers)
      finger.Frame(clock, kStart + frame * 1000 / fps, kStart + (frame + 1) * 1000 / fps);
  const std::string at = " at " + std::to_string(fps) + " fps";
  const int longest_frame = 1000 / fps + 1;
  for (const Finger& finger : fingers) {
    const std::string who = "player " + std::to_string(finger.player + 1) + ", hold " + std::to_string(finger.needed_ms);
    if (finger.up_ms - finger.down_ms < finger.needed_ms) {
      checks.That(finger.taken_ms < 0, who + ": a tap takes nothing" + at);
      continue;
    }
    const int took = finger.taken_ms - finger.down_ms;
    checks.That(took >= finger.needed_ms, who + ": never early" + at);
    checks.That(took <= finger.needed_ms + longest_frame, who + ": at most one frame late" + at);
  }
}
}  // namespace

int main() {
  Checks checks;
  for (int fps = 3; fps <= 1000; ++fps) PlayAt(fps, checks);

  HoldClock clock;
  checks.That(clock.HeldMs(0, 500) == 0, "nothing was pressed");
  clock.ButtonDown(0, 211, 1000, 1010);
  checks.That(clock.HeldMs(0, 1250) == 250 && clock.HeldMs(1, 1250) == 0, "only the player who pressed");
  clock.ButtonUp(0, 239, 1300);
  checks.That(clock.HeldMs(0, 1400) == 400, "another button's release changes nothing");
  checks.That(clock.KeyHeld(0) == 211 && !clock.KeyHeld(1), "the key that is held");
  clock.ButtonUp(0, 211, 1500);
  checks.That(!clock.KeyHeld(0), "no key is held after the release");
  checks.That(clock.HeldMs(0, 9000) == 500, "a press lasts until its release");
  clock.ButtonDown(0, 211, 0, 90000);
  checks.That(clock.HeldMs(0, 90100) == 100, "a press without a time of its own counts from when it came");
  clock.ButtonDown(9, 211, 0, 0);
  checks.That(clock.HeldMs(9, 100) == 0, "no such player");
  return checks.Report();
}
