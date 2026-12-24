// cod3mp - in split screen, a gun's flash and smoke are seen by the shooter on their own gun and by the others on the
// gun in the soldier's hands.
//
// The game has two sets of effects for a shot: one for the gun the shooter holds in front of the camera, one for the
// gun a soldier in the world holds. For a shooter on this screen it picks the first set only, and puts it into every
// player's view, because its effects belong to no view. With one player that is right. With two or more the console
// makes no picture at all for such a shot (Cod3MpPlayersForDetail in full_detail.cpp), so nobody saw the flash.
//
// GunEffectViews makes both sets for such a shot, and notes on each particle effect whose view must not show it.
#pragma once

#include <cstdint>
#include <optional>
#include <unordered_map>

#include <rex/ppc.h>

#include "game/split_screen/local_players.h"

namespace cod3::split_screen {

// Some of the players on this screen.
class PlayerSet {
 public:
  void Add(int player) { bits_ |= 1u << player; }
  bool Has(int player) const { return player != kNotLocal && (bits_ >> player & 1u) != 0; }
  bool Empty() const { return bits_ == 0; }
  int First() const;  // kNotLocal when empty
  uint32_t Bits() const { return bits_; }
  static PlayerSet FromBits(uint32_t bits);

 private:
  uint32_t bits_ = 0;
};

// Makes a shot's flash and smoke for the shooter and for the others, and shows each set only to its own players.
class GunEffectViews {
 public:
  static GunEffectViews& Shared();

  // Around the game's function that makes everything a weapon event asks for (r3 its maker, r4 the event).
  void MakeEffects(PPCContext& ctx, uint8_t* base);

  // Whether the effects being made now are the second set, of which only the picture is wanted: the first set has
  // brought the shot's sound, shake and light.
  bool PictureOnly() const { return picture_only_; }

  // The game makes a particle effect at this place of its memory.
  void ParticleMade(uint32_t particle);

  // Around the game's function that starts a particle effect when its time has come (r3 the effect).
  void StartParticle(PPCContext& ctx, uint8_t* base);

  // Whether the view the game draws now shows this running particle effect.
  static bool ViewShows(uint32_t running, uint8_t* base);

 private:
  // How a set of effects is made: for whose camera, and who must not see it.
  struct Look {
    int camera_of = 0;
    PlayerSet hidden_from;
  };

  void MakeWorldEffects(PPCContext& ctx, uint8_t* base, uint32_t maker, uint32_t event, uint32_t sound_holder,
                        const Look& look);
  void LogShot(const Look& own, uint32_t shooter, uint8_t* base);

  std::optional<Look> look_;                     // of the set being made now
  bool picture_only_ = false;
  std::unordered_map<uint32_t, Look> waiting_;   // particle effects that haven't started, by their place
  uint32_t shots_ = 0;                           // counted for the log
  uint32_t started_ = 0;
};

}  // namespace cod3::split_screen
