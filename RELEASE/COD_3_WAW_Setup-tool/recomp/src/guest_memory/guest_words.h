// Shared by every Xbox 360 game's port - [clock-effects-audit] 2026-12-22: single values of the game's memory, which
// keeps them big-endian as on the console.
#pragma once

#include <bit>
#include <cstdint>
#include <cstring>
#include <optional>

#include <rex/platform.h>

namespace guest_memory {

// Where a game keeps a value: at `address`, or `offset` bytes into the record that the pointer at `address` points to.
struct GuestPlace {
  uint32_t address = 0;                              // 0: this game doesn't have the value
  std::optional<uint32_t> offset = std::nullopt;
};

class GuestWords {
 public:
  // `base` is what a hook gets with the game's registers: where address 0 of the game's memory is on the PC.
  explicit GuestWords(uint8_t* base) : base_(base) {}

  uint32_t Word(uint32_t address) const {
    uint32_t value;
    std::memcpy(&value, OnThePc(address), sizeof(value));
    return __builtin_bswap32(value);
  }
  void SetWord(uint32_t address, uint32_t value) const {
    value = __builtin_bswap32(value);
    std::memcpy(OnThePc(address), &value, sizeof(value));
  }
  uint8_t Byte(uint32_t address) const { return *OnThePc(address); }
  int32_t Int(uint32_t address) const { return int32_t(Word(address)); }
  void SetInt(uint32_t address, int32_t value) const { SetWord(address, uint32_t(value)); }
  float Float(uint32_t address) const { return std::bit_cast<float>(Word(address)); }
  void SetFloat(uint32_t address, float value) const { SetWord(address, std::bit_cast<uint32_t>(value)); }

  // The address of a value now; 0 when the game doesn't have it, or its record isn't made yet.
  uint32_t AddressOf(const GuestPlace& place) const {
    if (!place.address || !place.offset) return place.address;
    const uint32_t record = Word(place.address);
    return record ? record + *place.offset : 0;
  }

 private:
  // The same place as the translated game's REX_RAW_ADDR: some PCs can only map the console's last memory range one 4 KB
  // page further on.
  uint8_t* OnThePc(uint32_t address) const {
#if REX_PLATFORM_WIN32 || (REX_PLATFORM_MAC && REX_ARCH_ARM64)
    if (address >= 0xE0000000u) return base_ + address + 0x1000u;
#endif
    return base_ + address;
  }

  uint8_t* base_;
};

}  // namespace guest_memory
