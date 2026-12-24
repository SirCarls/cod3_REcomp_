// cod3 - the test log of the sprint button (see sprint_log.h).

#include "game/movement/sprint_log.h"

#include <rex/cvar.h>
#include <rex/logging.h>

#include "game/movement/program.h"

REXCVAR_DEFINE_BOOL(cod3_debug_sprint, false, "cod3",
                    "Tests: log each player's sprint button, what a tap left behind and whether the game sprints, "
                    "whenever one of them changes");

namespace cod3::movement {

void SprintLog::Note(int player, const CommandView& command, const PlayerView& view, const SprintLatch& latch) {
  if (!REXCVAR_GET(cod3_debug_sprint) || player < 0 || player >= SprintChoice::kPlayers) return;
  const SprintMode mode = SprintChoice::For(player);
  const Shown now{(command.buttons & button::kSprint) ? 1 : 0, latch.on() ? 1 : 0,
                  view.valid && (view.pm_flags & pmf::kSprinting) ? 1 : 0, command.forwardmove > 0 ? 1 : 0, int(mode)};
  if (now == last_[size_t(player)]) return;
  last_[size_t(player)] = now;
  REXLOG_INFO("cod3: sprint: player {} t={} mode={} button={} tap={} sprinting={} forward={}", player + 1,
              command.server_time, mode == SprintMode::kTapOrHold ? "tap-or-hold" : "hold", now.button, now.tap,
              now.sprinting, now.moving);
}

}  // namespace cod3::movement
