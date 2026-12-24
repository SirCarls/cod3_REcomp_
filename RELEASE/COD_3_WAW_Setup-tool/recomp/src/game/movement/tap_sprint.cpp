// cod3 - one local player's sprint button, joined to the game (see tap_sprint.h).

#include "game/movement/tap_sprint.h"

#include <chrono>

#include "game/guest.h"
#include "game/movement/sprint_choice.h"
#include "game/movement/sprint_log.h"

namespace cod3::movement {

namespace g = cod3::guest;

void TapSprint::ButtonDown(PPCContext& ctx, uint8_t* base, int time) {
  Carry(ctx, base, latch_.ButtonDown(time, SprintChoice::For(player_)), time);
}

void TapSprint::ButtonUp(PPCContext& ctx, uint8_t* base, int time) {
  Carry(ctx, base, latch_.ButtonUp(time, SprintChoice::For(player_)), time);
}

bool TapSprint::StartsAfresh(PPCContext& ctx, uint8_t* base, uint32_t cmd) {
  const int time = g::ReadS32(base, cmd + program_.cmd.server_time);
  const bool afresh = time < last_time_;
  last_time_ = time;
  if (afresh) Carry(ctx, base, latch_.Reset(), 0);
  return afresh;
}

void TapSprint::Finish(PPCContext& ctx, uint8_t* base, uint32_t cmd, const PlayerView& view, bool sprint_allowed,
                       SprintLog& log) {
  using namespace std::chrono;
  CommandView command;
  command.forwardmove = static_cast<int8_t>(g::ReadU8(base, cmd + program_.cmd.forwardmove));
  command.buttons = g::ReadU32(base, cmd + program_.cmd.buttons);
  command.server_time = g::ReadS32(base, cmd + program_.cmd.server_time);
  const int64_t now_ms = duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
  const SprintLatch::Verdict verdict =
      latch_.OnCommand(command, view, SprintChoice::For(player_), sprint_allowed, now_ms);
  Carry(ctx, base, verdict.step, command.server_time);
  if (verdict.clear_button) {
    command.buttons &= ~button::kSprint;
    g::WriteU32(base, cmd + program_.cmd.buttons, command.buttons);
  }
  log.Note(player_, command, view, latch_);
}

// The tap holds the button under a key number of its own, so it and the real button never let go of each other.
void TapSprint::Carry(PPCContext& ctx, uint8_t* base, SprintLatch::Step step, int time) const {
  if (step == SprintLatch::Step::kNone) return;
  const bool press = step == SprintLatch::Step::kPress;
  const uint32_t sprint_button = program_.kbuttons + kKbuttonSize * kSprintKbutton;
  g::Call(ctx, base).Invoke(press ? program_.in_key_down : program_.in_key_up,
                            {sprint_button, static_cast<uint32_t>(kKeyAux3), static_cast<uint32_t>(time)});
}

}  // namespace cod3::movement
