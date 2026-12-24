// Tests of what the sprint button does (game/movement/sprint_latch.h), as real play: four players at once, each with
// their own choice, at every frame rate from 3 to 1000 a second. A small game stands in for the button and the server.
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

#include "game/movement/program.h"
#include "game/movement/sprint_latch.h"

using namespace cod3::movement;

namespace {
// Counts the checks and prints the ones that fail.
class Checks {
 public:
  static Checks& Get() {
    static Checks checks;
    return checks;
  }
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

void Check(bool ok, const std::string& what) { Checks::Get().That(ok, what); }

// One player: what their hands do in real time, the game's sprint button with its two holders, and a server that
// sprints while the button is down, the player moves forward and doesn't aim.
struct Hands {
  double sprint_from = -1, sprint_to = -1;    // the button, seconds
  double again_from = -1, again_to = -1;      // a second press
  double forward_from = 0, forward_to = 1e9;
  double aim_from = -1, aim_to = -1;
  bool Sprint(double t) const { return (t >= sprint_from && t < sprint_to) || (t >= again_from && t < again_to); }
  bool Forward(double t) const { return t >= forward_from && t < forward_to; }
  bool Aim(double t) const { return t >= aim_from && t < aim_to; }
};

// One player of the test: their hands on the buttons, and whether the game would let them sprint.
class Player {
 public:
  Player(Hands hands, SprintMode mode) : hands_(hands), mode_(mode) {}
  // One frame at real time `t`. The controller is read once a frame, as the game does; a press that came and went
  // between two reads is still shown for one (the input drivers' own promise).
  void Frame(double t, double last) {
    bool down = hands_.Sprint(t);
    for (double at : {hands_.sprint_from, hands_.again_from})
      if (at > last && at <= t) down = true;
    const int ms = int(t * 1000);
    if (down != real_) {
      real_ = down;
      Carry(down ? latch_.ButtonDown(ms, mode_) : latch_.ButtonUp(ms, mode_));
    }
    CommandView command;
    command.forwardmove = hands_.Forward(t) ? 127 : 0;
    command.buttons = (real_ || tap_ ? button::kSprint : 0) | (hands_.Aim(t) ? button::kAds : 0);
    command.server_time = ms;
    PlayerView view;
    view.valid = true;
    view.pm_flags = sprinting_ ? pmf::kSprinting : 0;
    const auto verdict = latch_.OnCommand(command, view, mode_, true, ms);
    Carry(verdict.step);
    if (verdict.clear_button) command.buttons &= ~button::kSprint;
    sprinting_ = (command.buttons & button::kSprint) && command.forwardmove > 0 && !(command.buttons & button::kAds);
  }
  bool sprinting() const { return sprinting_; }

 private:
  void Carry(SprintLatch::Step step) {
    if (step == SprintLatch::Step::kPress) tap_ = true;
    if (step == SprintLatch::Step::kRelease) tap_ = false;
  }
  Hands hands_;
  SprintMode mode_;
  SprintLatch latch_;
  bool real_ = false, tap_ = false, sprinting_ = false;
};

struct Want { double at; bool sprinting; };
struct Case { const char* name; Hands hands; SprintMode mode; std::vector<Want> wants; };

// Whether the player sprints at the times wanted; an answer may come up to `late` after the hands (one frame to read
// them, one for the server).
void Play(const std::vector<Case>& players, double fps) {
  std::vector<Player> all;
  for (const Case& c : players) all.emplace_back(c.hands, c.mode);
  std::vector<size_t> next(players.size(), 0);
  double last = -1;
  for (long frame = 0;; ++frame) {
    const double t = double(frame) / fps;
    for (size_t p = 0; p < all.size(); ++p) {
      while (next[p] < players[p].wants.size() && players[p].wants[next[p]].at < t) {
        const Want w = players[p].wants[next[p]++];
        char what[200];
        std::snprintf(what, sizeof(what), "%s at %g fps, t=%.2f: %s", players[p].name, fps, w.at,
                      w.sprinting ? "should sprint" : "should not sprint");
        Check(all[p].sprinting() == w.sprinting, what);
      }
      all[p].Frame(t, last);
    }
    last = t;
    if (t > 12) break;
  }
}
}  // namespace

int main() {
  const SprintMode hold = SprintMode::kHold, tap = SprintMode::kTapOrHold;
  Hands tapped;                        // a 0.1 s tap at 1 s while running, stops at 6 s
  tapped.sprint_from = 1.03; tapped.sprint_to = 1.13; tapped.forward_to = 6.0;
  Hands held;                          // held from 1 s to 5 s
  held.sprint_from = 1.03; held.sprint_to = 5.0;
  Hands held_through_aim = held;       // aims from 2 s to 3 s with the button held
  held_through_aim.aim_from = 2.0; held_through_aim.aim_to = 3.0;
  Hands held_standing = held;          // presses while standing, starts to run at 2 s
  held_standing.forward_from = 2.0;
  Hands tapped_twice = tapped;         // the second tap at 4 s ends it
  tapped_twice.again_from = 4.03; tapped_twice.again_to = 4.13;
  Hands tapped_aim = tapped;           // aiming ends a tap's sprint, and it stays ended
  tapped_aim.aim_from = 3.0; tapped_aim.aim_to = 4.0;
  Hands tapped_then_held = tapped;     // a tap, then a hold from 3 s to 5 s: letting go ends it
  tapped_then_held.again_from = 3.03; tapped_then_held.again_to = 5.0;
  Hands tapped_standing = tapped;      // a tap while standing leaves nothing armed
  tapped_standing.forward_from = 3.0;

  const std::vector<Case> cases = {
      {"hold: a tap is a short sprint", tapped, hold, {{0.9, false}, {2.2, false}, {5, false}}},
      {"hold: held", held, hold, {{0.9, false}, {2.2, true}, {4.9, true}, {6, false}}},
      {"tap or hold: a tap keeps on", tapped, tap, {{0.9, false}, {2.2, true}, {5.9, true}, {7, false}, {9, false}}},
      {"tap or hold: held", held, tap, {{2.2, true}, {4.9, true}, {6, false}}},
      {"hold: held through aiming", held_through_aim, hold, {{1.95, true}, {2.95, false}, {4.2, true}, {6, false}}},
      {"tap or hold: held through aiming", held_through_aim, tap,
       {{1.95, true}, {2.95, false}, {4.2, true}, {6, false}}},
      {"tap or hold: pressed while standing", held_standing, tap, {{1.9, false}, {3.2, true}, {4.9, true}, {6, false}}},
      {"tap or hold: a second tap ends it", tapped_twice, tap, {{3.9, true}, {5.2, false}, {5.9, false}}},
      {"tap or hold: aiming ends it", tapped_aim, tap, {{2.9, true}, {3.95, false}, {5.5, false}}},
      {"tap or hold: a tap, then a hold", tapped_then_held, tap, {{2.9, true}, {4.9, true}, {6, false}}},
      {"tap or hold: a tap while standing", tapped_standing, tap, {{2.9, false}, {4.5, false}}},
  };
  for (double fps : {3.0, 5.0, 10.0, 20.0, 30.0, 60.0, 144.0, 250.0, 1000.0}) {
    // every pair of neighbours together as 2, 3 and 4 players with different hands and choices
    for (size_t players : {2, 3, 4})
      for (size_t first = 0; first < cases.size(); ++first) {
        std::vector<Case> group;
        for (size_t k = 0; k < players; ++k) group.push_back(cases[(first + k * 3) % cases.size()]);
        Play(group, fps);
      }
  }
  // The clock around: no usercmd for longer than a slow frame (a menu) ends a tap's sprint.
  SprintLatch latch;
  CommandView run{127, button::kSprint, 1000};
  PlayerView view{true, pmf::kSprinting, 0, 0, false};
  latch.OnCommand(run, view, tap, true, 1000);
  latch.ButtonDown(1000, tap);
  Check(latch.ButtonUp(1100, tap) == SprintLatch::Step::kPress, "a tap presses");
  Check(latch.OnCommand(run, view, tap, true, 1200).step == SprintLatch::Step::kNone, "a tap goes on");
  Check(latch.OnCommand(run, view, tap, true, 9000).step == SprintLatch::Step::kRelease, "a menu ends it");
  // Choosing Hold while a tap sprints ends it.
  latch.ButtonDown(9100, tap);
  latch.ButtonUp(9150, tap);
  Check(latch.on(), "tapped again");
  Check(latch.OnCommand(run, view, hold, true, 9200).step == SprintLatch::Step::kRelease, "choosing Hold ends it");
  return Checks::Get().Report();
}
