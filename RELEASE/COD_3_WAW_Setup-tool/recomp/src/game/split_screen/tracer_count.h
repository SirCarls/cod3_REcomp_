// cod3 - counts the bullet tracers the game makes and draws (debug only).
//
// A tracer is two strips of the game's plain meshes: the streak and the shimmer round it. The renderer writes to the
// log how many strips it drew in each view ("pm1 frame"). This class counts at the game's own functions: the bullets
// that hit something, the tracers made for them, and the draws in each player's view. Two strips for each draw means
// that no tracer is missing.
#pragma once

#include <array>
#include <cstdint>
#include <string>

#include "game/split_screen/local_players.h"
#include "game/view_time.h"

namespace cod3::split_screen {

// Counts the bullet tracers the game makes and draws, for the log.
class TracerCount {
 public:
  static TracerCount& Shared();

  // What decides whether a bullet makes a tracer.
  struct Bullet {
    int shooter;         // the player on this screen who shot it, or kNotLocal
    int worked_for;      // the player the game works for: his own bullets make none
    uint32_t ammo_type;  // of the gun
    float chance;        // of this ammo type, 0 to 1
    float tracers_on;    // the game's setting: 0 turns all tracers off
  };

  void BulletHit(const Bullet& bullet);
  void Made(float distance, uint32_t ammo_type);
  void Drawn(int viewer) { ++draws_[PlaceOf(viewer)]; }

  // Told of each view as it is drawn: writes the counts when they have changed, at most every two seconds of the game.
  void SawView(const ViewTime& time);

  // What was counted since the game started, as one line.
  std::string Text() const;

 private:
  using PerPlayer = std::array<uint32_t, kMostPlayers + 1>;  // the last one: everybody who isn't on this screen

  static size_t PlaceOf(int player) { return player == kNotLocal ? kMostPlayers : static_cast<size_t>(player); }
  static std::string Text(const PerPlayer& counts);

  PerPlayer hits_{};
  PerPlayer draws_{};
  std::array<uint32_t, kMostPlayers + 1> described_{};  // for each shooter: the last ammo type in the log, plus one
  uint32_t made_ = 0;
  float longest_ = 0.0f;  // the farthest a tracer flew, in the game's units (inches)

  std::string written_;  // the last line in the log
  uint32_t line_ms_ = 0;
};

}  // namespace cod3::split_screen
