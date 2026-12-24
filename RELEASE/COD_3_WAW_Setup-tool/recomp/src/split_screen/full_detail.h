// Shared by every Xbox 360 game's port - [split-detail] 2026-12-22: full detail for every player of a split screen.
//
// On the console the games draw less for each player when several share the screen: simpler models from nearer by,
// fewer objects, no heat haze. They decide that by asking whether the screen is split, or how many players share it.
// FullDetail answers in those places as for one player. The places that lay out the screen, or that give each player
// memory, keep the true answer: only the hooks a game names for detail ask this class.
#pragma once

namespace split_screen {

// What a game is told where it decides detail: with full detail on, that one player plays.
class FullDetail {
 public:
  // `on`: the game's setting, read once at the start, so that the game's server and its players always agree.
  explicit constexpr FullDetail(bool on) : on_(on) {}

  constexpr bool On() const { return on_; }
  constexpr int PlayersForDetail(int players) const { return on_ && players > 1 ? 1 : players; }
  constexpr bool SplitScreenForDetail(bool split) const { return split && !on_; }

 private:
  bool on_;
};

}  // namespace split_screen
