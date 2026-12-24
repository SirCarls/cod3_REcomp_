// cod3mp - [world-gaps] 2026-12-22 (tests only): brings the players of a split screen together, so each of them has the
// others in view and a picture shows what one player's view draws of another: the soldier, the shadow, the gun's flash.
//
//   cod3_test_meeting N       (a console step of cod3_test_after_spawn, with sv_cheats 1)
//   cod3_test_meeting N@20    the others stand 20 game units (inches) away instead of 90: right in front of the camera
//
// Everyone meets where player N stood when the first meeting was asked for (after the spawn, so on open ground the
// level's makers chose). Player N looks the way they looked then; the others stand in front of them and look back. All
// of them look a little past each other, so a burst from one of them hits nobody.
#include <array>
#include <cmath>
#include <cstdlib>
#include <numbers>
#include <string>
#include <string_view>

#include <rex/cvar.h>
#include <rex/logging.h>

#include "game/engine.h"
#include "game/split_screen/local_players.h"
#include "game/test_player_mover.h"

REXCVAR_DEFINE_STRING(cod3_test_meeting, "", "cod3",
                      "Tests only, with sv_cheats 1: bring all players of the split screen together where player N "
                      "(1 to 4) spawned, in view of each other; N@20 puts them 20 game units apart instead of 90; "
                      "empty: off");

namespace cod3::split_screen {
namespace {

using test::Place;
using test::PlayerMover;

// Brings the players together, on the game's own thread.
class MeetingTest {
 public:
  static MeetingTest& Shared() {
    static MeetingTest instance;
    return instance;
  }

  // The setting changed: the meeting itself waits for the game's own thread.
  void Ask(std::string_view text) {
    if (text.empty()) return;
    const size_t at = text.find('@');
    const int host = std::atoi(std::string(text.substr(0, at)).c_str()) - 1;
    const float distance =
        at == std::string_view::npos ? kDistance : std::strtof(std::string(text.substr(at + 1)).c_str(), nullptr);
    if (host < 0 || host >= kMostPlayers) {
      REXLOG_WARN("cod3: test meeting: \"{}\" is not a player from 1 to {}", text, kMostPlayers);
      return;
    }
    Engine::Get().QueueGuestTask([this, host, distance](PPCContext& ctx, uint8_t* base) {
      Meet(ctx, base, host, distance);
    });
  }

 private:
  static constexpr float kDistance = 90;       // game units (inches) between the host and each guest, unless asked
  static constexpr float kDropHeight = 16;     // guests start this much higher, for ground that rises
  static constexpr float kLookDown = 8;        // degrees, so the ground with the shadows is in the picture
  static constexpr float kLookPast = 20;       // degrees a guest looks beside the host
  static constexpr std::array<float, kMostPlayers - 1> kGuestSides = {20, -20, 36};  // degrees off the host's view

  void Meet(PPCContext& ctx, uint8_t* base, int host, float distance) {
    const int players = LocalPlayers(base).Count();
    if (host >= players || !KnowStarts(base, players)) {
      REXLOG_WARN("cod3: test meeting: player {} of {} is not there", host + 1, players);
      return;
    }
    Place middle = starts_[host];
    middle.pitch = kLookDown;
    mover_.Put(ctx, base, host, middle, PlayerMover::Then::kStand);
    int guests = 0;
    for (int player = 0; player < players && player < kMostPlayers; ++player) {
      if (player != host) mover_.Put(ctx, base, player, GuestPlace(middle, guests++, distance), PlayerMover::Then::kStand);
    }
  }

  static Place GuestPlace(const Place& host, int guest, float distance) {
    const float direction = host.yaw + kGuestSides[guest];
    const float radians = direction * std::numbers::pi_v<float> / 180;
    return {host.x + distance * std::cos(radians), host.y + distance * std::sin(radians), host.z + kDropHeight,
            direction + 180 + kLookPast, kLookDown};
  }

  // Remembers once where everyone stood before the first meeting.
  bool KnowStarts(uint8_t* base, int players) {
    if (known_) return true;
    for (int player = 0; player < players && player < kMostPlayers; ++player) {
      if (!PlayerMover::Where(base, player, &starts_[player])) return false;
    }
    known_ = true;
    return true;
  }

  PlayerMover mover_;
  std::array<Place, kMostPlayers> starts_{};
  bool known_ = false;
};

// Connects the setting to the test when the program starts.
struct MeetingSetting {
  MeetingSetting() {
    rex::cvar::RegisterChangeCallback("cod3_test_meeting", [](std::string_view, std::string_view text) {
      MeetingTest::Shared().Ask(text);
    });
  }
};
const MeetingSetting g_meeting_setting;

}  // namespace
}  // namespace cod3::split_screen
