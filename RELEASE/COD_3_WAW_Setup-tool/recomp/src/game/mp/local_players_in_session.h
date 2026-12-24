// cod3mp: [mp-teamdeath] 2026-12-22 the places this PC's players have in the network session.
//
// Every match runs in a session, one played alone too. A player takes part in it with a place, one of 24, which the
// session gives in a few steps of its own after it was made (dev/agents/mp-teamdeath/ROOT-CAUSE.md, "The other way to
// lose the team page"). round_start_mp.cpp waits for those places before it lets a match's first round start.
#pragma once

#include <cstdint>
#include <string>

#include "game/guest.h"

namespace cod3::mp {

// The session this PC is in and its players' places there, read from the game's memory as the game lays them out.
class LocalPlayersInSession {
 public:
  explicit LocalPlayersInSession(uint8_t* base) : base_(base) {
    const uint32_t network = guest::ReadU32(base, kNetworkPointer);
    manager_ = network != 0 ? guest::ReadU32(base, network) : 0;
  }

  // True while a player of this PC has no place yet and the session is still going to give one.
  bool StillJoining() const {
    if (!HostedHere() || Full() || Lost()) return false;
    for (uint32_t player = 0; player < kLocalPlayers; ++player)
      if (Plays(player) && !HasPlace(player)) return true;
    return false;
  }

  std::string Text() const {
    if (manager_ == 0) return "no session";
    std::string text = "session state " + std::to_string(State());
    for (uint32_t player = 0; player < kLocalPlayers; ++player)
      if (Plays(player))
        text += ", player " + std::to_string(player + 1) +
                (HasPlace(player) ? " has place " + std::to_string(Place(player)) : " has no place");
    return text;
  }

 private:
  static constexpr uint32_t kNetworkPointer = 0x82BCCAC0;  // -> the network's object, whose first word is the manager
  static constexpr uint32_t kLinkLost = 0x82BCCAE1, kHostLost = 0x82BCCAE3;  // bytes: the refill ends the match
  static constexpr uint32_t kMostPlayers = 0x82680D03;     // byte: the match's most players
  // The manager's session
  static constexpr uint32_t kSessionHost = 0xAE18 + 0x3C;   // 0 = this PC hosts it
  static constexpr uint32_t kSessionState = 0xAE18 + 0x40;  // 0 none, 3 starting, 5 ready, 6 and 7 failed
  // The manager's peers
  static constexpr uint32_t kPlayerCount = 0xAEB0 + 0x5990;   // byte: the places taken
  static constexpr uint32_t kFirstPlace = 0xAEB0 + 0x5991;    // a byte for each local player: its place
  static constexpr uint32_t kPlaces = 24;                     // a place is below this; 24 = none, 25 = asked for one
  // The local players' table
  static constexpr uint32_t kLocalPlayers = 4;
  static constexpr uint32_t kLocalPlayerState = 0x82C7A328, kLocalPlayerSize = 0xC88;
  static constexpr uint32_t kPlaying = 2;

  uint32_t State() const { return guest::ReadU32(base_, manager_ + kSessionState); }
  uint8_t Place(uint32_t player) const { return guest::ReadU8(base_, manager_ + kFirstPlace + player); }
  bool HasPlace(uint32_t player) const { return Place(player) < kPlaces; }
  bool Plays(uint32_t player) const {
    return guest::ReadU32(base_, kLocalPlayerState + player * kLocalPlayerSize) == kPlaying;
  }

  // On another machine's session this PC loads the level only when told to, after its players got their places.
  bool HostedHere() const { return manager_ != 0 && guest::ReadU32(base_, manager_ + kSessionHost) == 0; }
  bool Full() const { return guest::ReadU8(base_, manager_ + kPlayerCount) >= guest::ReadU8(base_, kMostPlayers); }
  bool Lost() const {
    const uint32_t state = State();
    return state == 0 || state >= 6 || guest::ReadU8(base_, kLinkLost) != 0 || guest::ReadU8(base_, kHostLost) != 0;
  }

  uint8_t* const base_;
  uint32_t manager_ = 0;
};

}  // namespace cod3::mp
