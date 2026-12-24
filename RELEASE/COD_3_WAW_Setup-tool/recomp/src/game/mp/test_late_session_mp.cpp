// cod3mp tests: [mp-teamdeath] 2026-12-22 a network session that comes late, for the wait in round_start_mp.cpp.
//
// While a level loads, a new session takes the steps that give this PC's players their places, one every 200 ms. So
// whether a match's first round has to wait for them depends on how quickly the PC gets the level loaded: the test PC,
// busy with other work, was never quick enough in 16 runs (2026-12-21 and 22), while two runs of 2026-12-07 with loads
// of 0.3 and 0.5 s lost their match that way.
//
// With cod3_test_late_session = N a session whose players are still to get their places takes no step while the level
// loads, as if the level were there at once, and none in the first N seconds after it. Then every game mode's first
// round comes before the players do, on any PC. It has to wait for them; without that wait the match ends itself.
// Runner: dev/tools/mpgate/team_gate.py, rows with @late.

#include <atomic>
#include <cstdint>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

#include "game/guest.h"
#include "game/mp/local_players_in_session.h"
#include "game/mp/test_autojoin_mp.h"

REXCVAR_DEFINE_INT32(cod3_test_late_session, 0, "cod3",
                     "Tests only: a new session gives this PC's players their places only when the level has been up "
                     "for this many seconds, so that a match's first round has to wait for them (0: off)")
    .range(0, 60)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REX_EXTERN(__imp__sub_82406C70);  // one step of the network and its session (r3 the network's object)

namespace {

constexpr uint32_t kLevelUp = 0x825D5160;  // 0 while the map command loads a level, 1 from then on

class LateSession {
 public:
  static LateSession& Get() {
    static LateSession session;
    return session;
  }

  // Asked before each of the session's steps, on the thread that takes it: the game's own, or the level load's helper.
  bool StandsStill(uint8_t* base) {
    const int64_t late_ms = int64_t(REXCVAR_GET(cod3_test_late_session)) * 1000;
    if (late_ms == 0) return false;
    const int64_t now = cod3::mp_test::TestClockMs();
    const cod3::mp::LocalPlayersInSession players(base);
    const bool joining = players.StillJoining();
    if (!joining || cod3::guest::ReadU32(base, kLevelUp) == 0) count_from_ms_ = now;
    const bool still = joining && now - count_from_ms_ < late_ms;
    if (stands_still_.exchange(still) != still)
      REXLOG_INFO("cod3mp: test late session: the session {} ({})", still ? "stands still from here" : "goes on",
                  players.Text());
    return still;
  }

 private:
  std::atomic<int64_t> count_from_ms_{0};  // the last time nobody was joining or the level was still loading
  std::atomic<bool> stands_still_{false};
};

}  // namespace

REX_HOOK_RAW(sub_82406C70) {
  if (LateSession::Get().StandsStill(base)) return;
  __imp__sub_82406C70(ctx, base);
}
