// The places for players in a match, by number. [online-tests] 2026-12-22
// No game in here: tests/player_places_test.cpp checks it on its own.

#pragma once

#include <cstdint>

namespace cod3::mp {

// The game keeps 24 places, numbers 0 to 23. In its own records 24 stands for "no place yet".
class PlayerPlaces {
 public:
  static bool Has(uint32_t number) { return number < kPlaces; }

 private:
  static constexpr uint32_t kPlaces = 24;
};

}  // namespace cod3::mp
