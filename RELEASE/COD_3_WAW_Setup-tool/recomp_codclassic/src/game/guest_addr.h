// codclassic - the host's pointer to a guest address. [codclassic] 2026-12-08
//
// The SDK's 0xE0000000 view of physical memory starts 4 KB into it. Linux maps the view at that offset, so
// base + address is the guest's byte; Windows maps views in 64 KB steps, so the SDK maps it 4 KB short and adds
// 0x1000 to every access at 0xE0000000 and above (Memory::TranslateVirtual, host_address_offset). A plain
// base + address there reads the data 4 KB before under Windows and Wine: Call of Duty 3's Wine start hung on it
// (its fix: HostOffset in recomp/src/game/guest.h, 2026-12-08). Every raw guest access in this port goes through At.
#pragma once

#include <cstdint>

namespace codclassic::guest {

constexpr uint32_t kPhysicalView = 0xE0000000u;
#if defined(_WIN32) || (defined(__APPLE__) && defined(__aarch64__))  // the SDK's rule
constexpr uint32_t kPhysicalViewHostOffset = 0x1000u;
#else
constexpr uint32_t kPhysicalViewHostOffset = 0u;
#endif

inline uint8_t* At(uint8_t* base, uint32_t address) {
  return base + address + (address >= kPhysicalView ? kPhysicalViewHostOffset : 0u);
}
inline const uint8_t* At(const uint8_t* base, uint32_t address) {
  return base + address + (address >= kPhysicalView ? kPhysicalViewHostOffset : 0u);
}

}  // namespace codclassic::guest
