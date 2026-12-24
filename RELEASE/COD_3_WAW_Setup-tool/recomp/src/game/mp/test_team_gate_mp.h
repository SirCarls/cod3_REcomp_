// cod3mp tests: [mp-teamspawn] 2026-12-15 the permanent guard against "the player is alive behind the team menu".
//
// Owner 2026-12-15: "Booting into MP loads the player behind the title/menu. This can sometime cause the user to die
// even before selecting a team ... We cannot have a regression from this again." (Also reported 2026-12-08.)
//
// With cod3_test_team_gate = N, every local player's team page (side_select) is left unanswered for N seconds after it
// opens, on every level start. The run fails (exit 5) when the player is in play (session state 3 or 4) while its team
// or class page is open, when it plays without the team page having opened at all, or when its health drops meanwhile.
// Then cod3_test_autojoin answers the pages as usual and the player must be in play with health.
// [mp-teamdeath] 2026-12-21 (owner: "dying right after or before selecting a team"): once in play, the player must
// stay in play and unhurt for cod3_test_team_gate_alive seconds, so a death right after the choice fails the run too.
// [mp-teamdeath] 2026-12-22 (owner: "make sure you're testing eder damn too for the death screen, it seems like the
// player is spawning in even before selecting a team"): the log says where in the world each player's body is, every
// level start gives two pictures (behind the open team page, and in play), and cod3_test_team_gate_follow keeps a
// failed run going, so that its log and pictures show what a player at the screen would have seen next.
// A match that ends itself before everyone has chosen and played is a failure too (round_start_mp.cpp).
// In a match of two copies of the game over system link each copy has its own gate; the host stays in the match for
// cod3_test_team_gate_linger seconds after it has passed, because the match ends with it.
// Runner: dev/tools/mpgate/team_gate.py.
#pragma once

#include <array>
#include <cstdint>
#include <string>

namespace cod3::mp_test {

// What one frame shows of a local player, read from the game's memory.
struct PlayerView {
  int32_t page = -1;             // its open in-match page, -1 for none
  int32_t state = -1;            // its session state
  int32_t health = 0;
  std::array<float, 3> place{};  // where its body is in the world

  static PlayerView Read(uint8_t* base, int player);
  bool InPlay() const;
  bool ChoosingTeamOrClass() const;
  bool SameAs(const PlayerView& other) const;  // the place left out: a falling body changes it every frame
  std::string Text() const;
};

// What happens to the players after a failure (cod3_test_team_gate_follow seconds, 0: the run ends at once). In the
// first half their pages stay open, as when nobody touches the pad; in the second half they are answered as usual.
class AfterFailure {
 public:
  bool Started() const { return start_ms_ >= 0; }
  bool PagesStayOpen() const { return Started() && !answering_; }
  void Start(int64_t now);
  void Frame(uint8_t* base, int players, int64_t now);

 private:
  struct Seen {
    PlayerView view;
    int64_t logged_ms = -1;
  };

  int64_t start_ms_ = -1;
  int64_t picture_ms_ = -1;
  bool answering_ = false;
  std::array<Seen, 4> seen_{};
};

class TeamGate {
 public:
  static TeamGate& Get();

  bool Enabled() const;
  // True while this local player's pages must stay unanswered (test_autojoin_mp.cpp asks before it answers one).
  bool Holding(int player) const;
  // Once a drawn frame in a match: `level` counts the level starts, `players` the local players.
  void Frame(uint8_t* base, uint32_t level, int players);
  // Once a drawn frame while the game is neither in a match nor loading one.
  void OutOfMatch();

 private:
  static constexpr int kPlayers = 4;
  enum class Step { kWaitTeamPage, kHold, kWaitSpawn, kStayAlive, kPassed };

  struct Player {
    Step step = Step::kWaitTeamPage;
    int64_t step_ms = 0;        // when the step began
    int64_t playing_ms = -1;    // since when it plays without a team page (-1: it doesn't)
    int32_t lowest_health = 0;  // its health when the team page opened
    int32_t spawn_health = 0;   // its health when it was first in play after its choice
    bool pictured = false;      // the picture of it in play was taken
  };

  void StartLevel(uint32_t level, int64_t now);
  // What is wrong with the player now, in words; empty when nothing is.
  std::string Fault(const Player& player, const PlayerView& view, int64_t now) const;
  void Advance(int index, const PlayerView& view, int64_t now);
  void Enter(Player& player, Step step, int64_t now);
  void FinishLevel(int players, int64_t now);
  // Ends the run that has passed, once it has stayed in the match for as long as it was asked to.
  void EndPassedRun(int64_t now) const;

  std::array<Player, kPlayers> players_{};
  AfterFailure after_failure_;
  uint32_t level_ = 0;
  int levels_passed_ = 0;
  int64_t passed_ms_ = -1;      // when the last wanted level start had passed
  int64_t out_since_ms_ = -1;   // since when there is no match (-1: there is one)
  bool level_done_ = false;
};

}  // namespace cod3::mp_test
