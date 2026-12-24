#include "game/camo/checksum.h"

#include <array>

namespace cod3::camo {

uint32_t Checksum::Crc32(const uint8_t* bytes, size_t size, uint32_t so_far) {
  static const std::array<uint32_t, 256> table = [] {
    std::array<uint32_t, 256> made{};
    for (uint32_t value = 0; value < 256; ++value) {
      uint32_t bits = value;
      for (int step = 0; step < 8; ++step) bits = (bits & 1) ? 0xEDB88320u ^ (bits >> 1) : bits >> 1;
      made[value] = bits;
    }
    return made;
  }();
  uint32_t crc = ~so_far;
  for (size_t at = 0; at < size; ++at) crc = table[(crc ^ bytes[at]) & 0xFF] ^ (crc >> 8);
  return ~crc;
}

}  // namespace cod3::camo
