// Tests game/mp/player_places.h: every place there is, and the numbers a message can bring that aren't one.
// [online-tests] 2026-12-22 Run by test_player_places.py.

#include <cstdint>
#include <string>

#include "checks.h"
#include "game/mp/player_places.h"

int main() {
  Checks checks("player_places");
  for (uint32_t number = 0; number < 24; ++number)
    checks.That(cod3::mp::PlayerPlaces::Has(number), "place " + std::to_string(number) + " exists");
  for (uint32_t number = 24; number < 256; ++number)
    checks.That(!cod3::mp::PlayerPlaces::Has(number), "place " + std::to_string(number) + " is refused");
  return checks.Report();
}
