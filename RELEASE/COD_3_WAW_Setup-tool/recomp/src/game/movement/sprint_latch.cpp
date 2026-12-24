// cod3 - what a tap of the sprint button does (see sprint_latch.h).

#include "game/movement/sprint_latch.h"

#include "game/movement/program.h"

namespace cod3::movement {

SprintLatch::Step SprintLatch::ButtonDown(int time, SprintMode mode) {
  (void)mode;
  if (down_) return Step::kNone;  // a second key on the same button
  down_ = true;
  down_time_ = time;
  commands_while_down_ = 0;
  was_on_ = on_;
  if (!on_) return Step::kNone;
  on_ = false;  // the real button holds sprint from here on
  return Step::kRelease;
}

SprintLatch::Step SprintLatch::ButtonUp(int time, SprintMode mode) {
  if (!down_) return Step::kNone;
  down_ = false;
  if (mode != SprintMode::kTapOrHold || was_on_) return Step::kNone;
  // Below 4 frames a second one frame is longer than a tap, so a press that only one command saw is a tap too.
  const bool tap = time - down_time_ < kTapMs || commands_while_down_ <= 1;
  if (!tap || last_forwardmove_ <= 0) return Step::kNone;  // never waits armed while the player stands
  on_ = true;
  refused_since_ = -1;
  return Step::kPress;
}

bool SprintLatch::MustEnd(const CommandView& command, const PlayerView& view) {
  if (command.forwardmove <= 0) return true;
  if (command.buttons & (button::kAds | button::kAttack)) return true;
  if (!view.valid) return false;
  if (view.pm_flags & (pmf::kProne | pmf::kDucked)) return true;
  if (view.pm_type != kPmNormal) return true;          // dead, noclip, ufo
  if (view.flags2 & kFlags2NoMove) return true;        // a mounted gun or a vehicle
  if (view.pm_flags & pmf::kSprinting) {
    refused_since_ = -1;
  } else if (refused_since_ < 0) {
    refused_since_ = command.server_time;
  }
  return refused_since_ >= 0 && command.server_time - refused_since_ >= kRefusedMs;
}

SprintLatch::Verdict SprintLatch::OnCommand(const CommandView& command, const PlayerView& view, SprintMode mode,
                                            bool sprint_allowed, int64_t now_ms) {
  const bool gap = last_command_ms_ != 0 && now_ms - last_command_ms_ > kCommandGapMs;
  last_command_ms_ = now_ms;
  last_forwardmove_ = command.forwardmove;
  if (down_) ++commands_while_down_;
  if (!on_) return {};
  if (sprint_allowed && mode == SprintMode::kTapOrHold && !gap && !MustEnd(command, view)) return {};
  on_ = false;
  return {Step::kRelease, true};
}

SprintLatch::Step SprintLatch::Reset() {
  const bool was_on = on_;
  *this = SprintLatch{};
  return was_on ? Step::kRelease : Step::kNone;
}

}  // namespace cod3::movement
