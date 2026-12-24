// cod3 - guest memory for the native versions of game functions: big-endian loads and stores, and the checks a native
// version makes before it touches an address.

#pragma once

#include <cstdint>
#include <cstring>

#include "game/guest.h"

namespace cod3::native {

inline uint8_t* Host(uint8_t* base, uint32_t address) { return guest::Ptr(base, address); }

// Guest addresses from begin up to (not including) end; 64-bit, so nothing wraps.
struct Range {
  uint64_t begin = 0;
  uint64_t end = 0;
};

// An empty range overlaps nothing.
inline bool Overlap(const Range& a, const Range& b) {
  return a.begin < b.end && b.begin < a.end && a.end > a.begin && b.end > b.begin;
}

// Whether all of the range is ordinary guest memory: not the null page, not device registers.
bool Plain(uint8_t* base, const Range& range);

// Loads and stores at a host pointer into guest memory.
inline uint32_t LoadWord(const uint8_t* p) {
  uint32_t value;
  std::memcpy(&value, p, 4);
  return __builtin_bswap32(value);
}
inline uint16_t LoadHalf(const uint8_t* p) {
  uint16_t value;
  std::memcpy(&value, p, 2);
  return __builtin_bswap16(value);
}
inline uint64_t LoadDoubleword(const uint8_t* p) {
  uint64_t value;
  std::memcpy(&value, p, 8);
  return __builtin_bswap64(value);
}
inline void StoreWord(uint8_t* p, uint32_t value) {
  value = __builtin_bswap32(value);
  std::memcpy(p, &value, 4);
}
inline void StoreDoubleword(uint8_t* p, uint64_t value) {
  value = __builtin_bswap64(value);
  std::memcpy(p, &value, 8);
}

inline float FloatFromBits(uint32_t bits) {
  float value;
  std::memcpy(&value, &bits, 4);
  return value;
}
inline uint32_t BitsOf(float value) {
  uint32_t bits;
  std::memcpy(&bits, &value, 4);
  return bits;
}
// lfs: the float at p, widened to the double a register holds.
inline double LoadFloat(const uint8_t* p) { return double(FloatFromBits(LoadWord(p))); }
// stfs: a register's double, narrowed.
inline void StoreFloat(uint8_t* p, double value) { StoreWord(p, BitsOf(float(value))); }

inline bool NanOrInfinity(uint32_t bits) { return (bits & 0x7F800000u) == 0x7F800000u; }

// A NaN or an infinity among count floats.
inline bool AnyNanOrInfinity(const uint8_t* p, uint32_t count) {
  uint32_t found = 0;
  for (uint32_t i = 0; i < count; ++i) {
    uint32_t swapped;
    std::memcpy(&swapped, p + 4 * i, 4);
    found |= ((swapped & 0x0000807Fu) == 0x0000807Fu) ? 1u : 0u;  // the exponent bits, before the byte swap
  }
  return found != 0;
}

}  // namespace cod3::native
