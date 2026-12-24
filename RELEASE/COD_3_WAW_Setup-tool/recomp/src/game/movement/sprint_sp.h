// cod3 (campaign) - the player's sprint button (sprint_sp.cpp).
#pragma once

#include <cstdint>

namespace cod3::movement {

// A movement step of the player ended with playerState `ps`: what the sprint button needs to know about them.
void NotePlayerForSprint(uint8_t* base, uint32_t ps);

// Whether a tap keeps the player sprinting now (for the movement log).
bool TapKeepsSprinting();

}  // namespace cod3::movement
