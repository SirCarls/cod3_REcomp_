// cod3mp - [world-gaps] 2026-12-22 (tests only): lets a player of a split screen die, so a test can watch them come back.
//
//   cod3_test_fall N     (a console step of cod3_test_after_spawn, with sv_cheats 1)
//
// Player N is put high above where they stand and falls: the game's own damage kills them, and they come back the way
// any player does. The console's setviewpos can only move the first player.
#include <cstdlib>
#include <string>
#include <string_view>

#include <rex/cvar.h>
#include <rex/logging.h>

#include "game/engine.h"
#include "game/split_screen/local_players.h"
#include "game/test_player_mover.h"

REXCVAR_DEFINE_STRING(cod3_test_fall, "", "cod3",
                      "Tests only, with sv_cheats 1: player N (1 to 4) of the split screen falls to their death from "
                      "high above where they stand; empty: off");

namespace cod3::split_screen {
namespace {

using test::Place;
using test::PlayerMover;

// Puts the asked player above the level, on the game's own thread.
class FallTest {
 public:
  static FallTest& Shared() {
    static FallTest instance;
    return instance;
  }

  void Ask(std::string_view text) {
    if (text.empty()) return;
    const int player = std::atoi(std::string(text).c_str()) - 1;
    if (player < 0 || player >= kMostPlayers) {
      REXLOG_WARN("cod3: test fall: \"{}\" is not a player from 1 to {}", text, kMostPlayers);
      return;
    }
    Engine::Get().QueueGuestTask([this, player](PPCContext& ctx, uint8_t* base) { Drop(ctx, base, player); });
  }

 private:
  static constexpr float kHeight = 1500;  // game units (inches), several times what a soldier survives

  void Drop(PPCContext& ctx, uint8_t* base, int player) {
    Place place;
    if (!PlayerMover::Where(base, player, &place)) {
      REXLOG_WARN("cod3: test fall: player {} is not there", player + 1);
      return;
    }
    place.z += kHeight;
    mover_.Put(ctx, base, player, place, PlayerMover::Then::kStand);
  }

  PlayerMover mover_;
};

// Connects the setting to the test when the program starts.
struct FallSetting {
  FallSetting() {
    rex::cvar::RegisterChangeCallback("cod3_test_fall", [](std::string_view, std::string_view text) {
      FallTest::Shared().Ask(text);
    });
  }
};
const FallSetting g_fall_setting;

}  // namespace
}  // namespace cod3::split_screen
