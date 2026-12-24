// cod3mp tests: [mp-teamspawn] 2026-12-15, [mp-teamdeath] 2026-12-21 and 12-22: see test_team_gate_mp.h. Reads guest
// memory only; its times are the tests' real time (TestClockMs), so the test is the same at any frame rate.

#include "game/mp/test_team_gate_mp.h"

#include <algorithm>

#include <fmt/format.h>

#include <rex/cvar.h>
#include <rex/logging.h>

#include "game/guest.h"
#include "game/mp/test_autojoin_mp.h"
#include "game/screenshot.h"

REXCVAR_DEFINE_INT32(cod3_test_team_gate, 0, "cod3",
                     "Tests only: leave every local player's team page open this many seconds and fail the run "
                     "(exit 5) if the player is in play or hurt before it chose a team (0: off; needs "
                     "cod3_test_autojoin)")
    .range(0, 300)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_INT32(cod3_test_team_gate_alive, 6, "cod3",
                     "Tests only: with cod3_test_team_gate, seconds a player must stay in play and unhurt after its "
                     "first spawn (a death right after choosing a team fails the run)")
    .range(0, 120)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_INT32(cod3_test_team_gate_levels, 1, "cod3",
                     "Tests only: with cod3_test_team_gate, end the run (exit 0) after this many level starts passed")
    .range(1, 100)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_INT32(cod3_test_team_gate_follow, 0, "cod3",
                     "Tests only: with cod3_test_team_gate, a failed run goes on this many seconds, logging each "
                     "player and taking a picture a second: the first half with the pages left open, then with them "
                     "answered (0: a failed run ends at once)")
    .range(0, 300)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_INT32(cod3_test_team_gate_linger, 0, "cod3",
                     "Tests only: with cod3_test_team_gate, seconds a passed run stays in the match before it ends "
                     "(for the host of a system link match that another copy is still being tested in)")
    .range(0, 300)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

namespace cod3::mp_test {

namespace {

namespace g = cod3::guest;

constexpr uint32_t kMenuSystems = 0x82C6B2CC;   // + 4 * local player: the in-match menu system
constexpr uint32_t kMenuCurrent = 0x1C;         // its open page's id, -1 none
constexpr int32_t kPageClass = 1;               // "weapon"
constexpr int32_t kPageTeam = 10;               // "side_select"
constexpr uint32_t kGentities = 0x82BCC7FC;     // *(it) + 4 * (client + 1): the player's entity
constexpr uint32_t kEntPlace = 0x150;           // entity: where its body is, three floats (0x82593608 reads them)
constexpr uint32_t kEntGclient = 0x200;         // entity: its gclient
constexpr uint32_t kGclientHealth = 0x130;      // written with the entity's health by 0x824BB2E0 (import +0x2F4)
constexpr uint32_t kGclientState = 0x784;       // the session state (import +0x1350 sets it, 0x820CE608 reads it)
constexpr int32_t kStatePlaying = 3;            // 0 joined, 1 local spectator, 2 remote spectator, 5 dead
constexpr int32_t kStateDowned = 4;

constexpr int64_t kTeamPageLimitMs = 60000;     // the team page must have opened by then
constexpr int64_t kSpawnLimitMs = 45000;        // and, once it was answered, the player must be in play by then
constexpr int64_t kPlayingWithoutPageMs = 3000;  // in play this long with no team page on this level: it was skipped
constexpr int64_t kMatchGoneMs = 5000;          // no match for this long before its level start passed: it is over
constexpr int64_t kLineEveryMs = 1000;          // after a failure: a line for each player at least this often
constexpr int64_t kPictureEveryMs = 1000;       // and a picture

constexpr int kExitPassed = 0;
constexpr int kExitFailed = 5;

bool Valid(uint32_t p) { return p >= 0x10000 && (p & 3) == 0; }

// Saves the game's own picture (userdata/logs/screenshots); the log says which file shows what.
void TakePicture(const std::string& shows) {
  const std::string file = cod3::shot::Request(cod3::shot::Kind::kAsked, "team gate: " + shows);
  REXLOG_INFO("cod3mp: TEAMGATE: picture {}: {}", file.empty() ? std::string("(not taken)") : file, shows);
}

}  // namespace

// --- PlayerView --------------------------------------------------------------------------------------------------

PlayerView PlayerView::Read(uint8_t* base, int player) {
  PlayerView view;
  const uint32_t system = g::ReadU32(base, kMenuSystems + 4 * uint32_t(player));
  if (Valid(system)) view.page = g::ReadS32(base, system + kMenuCurrent);
  const uint32_t table = g::ReadU32(base, kGentities);
  const uint32_t entity = Valid(table) ? g::ReadU32(base, table + 4 * uint32_t(player + 1)) : 0;
  if (!Valid(entity)) return view;
  for (uint32_t axis = 0; axis < 3; ++axis) view.place[axis] = g::ReadF32(base, entity + kEntPlace + 4 * axis);
  const uint32_t gclient = g::ReadU32(base, entity + kEntGclient);
  if (!Valid(gclient)) return view;
  view.state = g::ReadS32(base, gclient + kGclientState);
  view.health = g::ReadS32(base, gclient + kGclientHealth);
  return view;
}

bool PlayerView::InPlay() const { return state == kStatePlaying || state == kStateDowned; }

bool PlayerView::ChoosingTeamOrClass() const { return page == kPageTeam || page == kPageClass; }

bool PlayerView::SameAs(const PlayerView& other) const {
  return page == other.page && state == other.state && health == other.health;
}

std::string PlayerView::Text() const {
  return fmt::format("page {}, session state {}, health {}, at ({:.0f}, {:.0f}, {:.0f})", page, state, health, place[0],
                     place[1], place[2]);
}

// --- AfterFailure ------------------------------------------------------------------------------------------------

void AfterFailure::Start(int64_t now) {
  if (REXCVAR_GET(cod3_test_team_gate_follow) == 0) EndTestProcess(kExitFailed);
  start_ms_ = now;
}

void AfterFailure::Frame(uint8_t* base, int players, int64_t now) {
  const int64_t since_ms = now - start_ms_;
  const int64_t follow_ms = int64_t(REXCVAR_GET(cod3_test_team_gate_follow)) * 1000;
  const std::string when = fmt::format("{:.1f} s after the failure", double(since_ms) / 1000.0);
  if (!answering_ && since_ms >= follow_ms / 2) {
    answering_ = true;
    REXLOG_INFO("cod3mp: TEAMGATE: {}: the open pages may be answered from now on", when);
  }
  for (int i = 0; i < players && i < int(seen_.size()); ++i) {
    const PlayerView view = PlayerView::Read(base, i);
    Seen& seen = seen_[i];
    if (seen.logged_ms >= 0 && view.SameAs(seen.view) && now - seen.logged_ms < kLineEveryMs) continue;
    seen = Seen{view, now};
    REXLOG_INFO("cod3mp: TEAMGATE: {}: player {}: {}", when, i + 1, view.Text());
  }
  if (picture_ms_ < 0 || now - picture_ms_ >= kPictureEveryMs) {
    picture_ms_ = now;
    TakePicture(when);
  }
  if (since_ms >= follow_ms) EndTestProcess(kExitFailed);
}

// --- TeamGate ----------------------------------------------------------------------------------------------------

TeamGate& TeamGate::Get() {
  static TeamGate gate;
  return gate;
}

bool TeamGate::Enabled() const { return REXCVAR_GET(cod3_test_team_gate) > 0; }

bool TeamGate::Holding(int player) const {
  if (!Enabled() || player < 0 || player >= kPlayers) return false;
  if (after_failure_.Started()) return after_failure_.PagesStayOpen();
  const Step step = players_[player].step;
  return step == Step::kWaitTeamPage || step == Step::kHold;
}

void TeamGate::Enter(Player& player, Step step, int64_t now) {
  player.step = step;
  player.step_ms = now;
}

void TeamGate::StartLevel(uint32_t level, int64_t now) {
  level_ = level;
  level_done_ = false;
  players_.fill(Player{});
  for (Player& player : players_) player.step_ms = now;
}

std::string TeamGate::Fault(const Player& player, const PlayerView& view, int64_t now) const {
  const int64_t in_step_ms = now - player.step_ms;
  if (player.step != Step::kPassed && view.ChoosingTeamOrClass() && view.InPlay())
    return "the player is in play behind its team or class page";
  switch (player.step) {
    case Step::kWaitTeamPage:
      if (view.page == kPageTeam) return {};
      if (view.InPlay() && player.playing_ms >= 0 && now - player.playing_ms >= kPlayingWithoutPageMs)
        return "the player is in play and its team page never opened";
      return in_step_ms >= kTeamPageLimitMs ? "the team page did not open in 60 s" : "";
    case Step::kHold:
      if (view.page != kPageTeam) return "the team page closed though nobody answered it";
      if (view.health >= player.lowest_health) return {};
      return fmt::format("health fell from {} before a team was chosen", player.lowest_health);
    case Step::kWaitSpawn:
      if ((view.InPlay() && view.health > 0) || in_step_ms < kSpawnLimitMs) return {};
      return "the player was not in play 45 s after its team page could be answered";
    case Step::kStayAlive:
      if (view.InPlay() && view.health >= player.spawn_health) return {};
      return fmt::format("the player died or was hurt {} ms after its first spawn (health was {})", in_step_ms,
                         player.spawn_health);
    case Step::kPassed:
      return {};
  }
  return {};
}

void TeamGate::Advance(int index, const PlayerView& view, int64_t now) {
  Player& player = players_[index];
  const std::string who = fmt::format("player {}, level start {}", index + 1, level_);
  const std::string fault = Fault(player, view, now);
  if (!fault.empty()) {
    REXLOG_ERROR("cod3mp: TEAMGATE FAIL: {}: {} ({})", who, fault, view.Text());
    after_failure_.Start(now);
    return;
  }
  const int64_t in_step_ms = now - player.step_ms;
  switch (player.step) {
    case Step::kWaitTeamPage:
      if (!view.InPlay()) {
        player.playing_ms = -1;
      } else if (player.playing_ms < 0) {
        player.playing_ms = now;
        REXLOG_WARN("cod3mp: TEAMGATE: {}: already in play, and its team page hasn't opened ({})", who, view.Text());
        if (index == 0) TakePicture(fmt::format("level start {}, in play before any team page", level_));
      }
      if (view.page != kPageTeam) return;
      player.lowest_health = view.health;
      Enter(player, Step::kHold, now);
      REXLOG_INFO("cod3mp: TEAMGATE: {}: team page open, left unanswered {} s ({})", who,
                  REXCVAR_GET(cod3_test_team_gate), view.Text());
      return;

    case Step::kHold:
      if (in_step_ms < int64_t(REXCVAR_GET(cod3_test_team_gate)) * 1000) return;
      Enter(player, Step::kWaitSpawn, now);
      REXLOG_INFO("cod3mp: TEAMGATE: {}: held {} ms, never in play, never hurt ({}); the team may be chosen now", who,
                  in_step_ms, view.Text());
      if (index == 0) TakePicture(fmt::format("level start {}, behind the open team page", level_));
      return;

    case Step::kWaitSpawn:
      if (!view.InPlay() || view.health <= 0) return;
      player.spawn_health = view.health;
      Enter(player, Step::kStayAlive, now);
      REXLOG_INFO("cod3mp: TEAMGATE: {}: in play after its choice ({})", who, view.Text());
      return;

    case Step::kStayAlive: {
      const int64_t alive_ms = int64_t(REXCVAR_GET(cod3_test_team_gate_alive)) * 1000;
      if (index == 0 && !player.pictured && in_step_ms >= alive_ms / 2) {
        player.pictured = true;
        TakePicture(fmt::format("level start {}, in play", level_));
      }
      if (in_step_ms < alive_ms) return;
      Enter(player, Step::kPassed, now);
      REXLOG_INFO("cod3mp: TEAMGATE: {}: still in play and unhurt {} s after its spawn ({})", who, alive_ms / 1000,
                  view.Text());
      return;
    }

    case Step::kPassed:
      return;
  }
}

void TeamGate::EndPassedRun(int64_t now) const {
  if (now - passed_ms_ >= int64_t(REXCVAR_GET(cod3_test_team_gate_linger)) * 1000) EndTestProcess(kExitPassed);
}

void TeamGate::FinishLevel(int players, int64_t now) {
  level_done_ = true;
  ++levels_passed_;
  const int wanted = REXCVAR_GET(cod3_test_team_gate_levels);
  REXLOG_INFO("cod3mp: TEAMGATE: level start {} passed for {} local players ({} of {})", level_, players,
              levels_passed_, wanted);
  if (levels_passed_ < wanted) return;
  REXLOG_INFO("cod3mp: TEAMGATE PASS: {} level starts, {} local players", levels_passed_, players);
  passed_ms_ = now;
  EndPassedRun(now);
}

void TeamGate::OutOfMatch() {
  if (!Enabled() || level_ == 0 || level_done_ || after_failure_.Started()) return;
  const int64_t now = TestClockMs();
  if (out_since_ms_ < 0) out_since_ms_ = now;
  if (now - out_since_ms_ < kMatchGoneMs) return;
  REXLOG_ERROR("cod3mp: TEAMGATE FAIL: level start {}: the match ended itself before every player had chosen a team "
               "and played", level_);
  EndTestProcess(kExitFailed);
}

void TeamGate::Frame(uint8_t* base, uint32_t level, int players) {
  if (!Enabled() || level == 0) return;
  const int64_t now = TestClockMs();
  out_since_ms_ = -1;
  const int count = std::min(players, kPlayers);
  if (after_failure_.Started()) {
    after_failure_.Frame(base, count, now);
    return;
  }
  if (passed_ms_ >= 0) {
    EndPassedRun(now);
    return;
  }
  if (level != level_) StartLevel(level, now);
  if (level_done_) return;
  if (count <= 0) {
    if (now - players_[0].step_ms < kTeamPageLimitMs) return;
    REXLOG_ERROR("cod3mp: TEAMGATE FAIL: level start {}: no player of this PC was in the match after 60 s", level_);
    after_failure_.Start(now);
    return;
  }
  for (int i = 0; i < count && !after_failure_.Started(); ++i) Advance(i, PlayerView::Read(base, i), now);
  if (after_failure_.Started()) return;
  if (std::all_of(players_.begin(), players_.begin() + count, [](const Player& p) { return p.step == Step::kPassed; }))
    FinishLevel(count, now);
}

}  // namespace cod3::mp_test
