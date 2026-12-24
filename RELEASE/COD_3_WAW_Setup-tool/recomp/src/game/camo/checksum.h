// The checksum a .c3camo file carries for its header and for its data (CRC-32, the one zip and PNG use).
#pragma once

#include <cstddef>
#include <cstdint>

namespace cod3::camo {

class Checksum {
 public:
  // The CRC-32 of `size` bytes. Pass an earlier result as `so_far` to carry on over a second piece.
  static uint32_t Crc32(const uint8_t* bytes, size_t size, uint32_t so_far = 0);
};

}  // namespace cod3::camo
