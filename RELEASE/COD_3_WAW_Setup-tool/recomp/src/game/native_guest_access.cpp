// cod3 - native_guest_access.h's address check.

#include "game/native_guest_access.h"

#include <rex/system/kernel_state.h>

namespace cod3::native {
namespace {

constexpr uint64_t kNullPages = 0x10000;
constexpr uint64_t kRegistersBegin = 0x7F000000;  // memory-mapped device registers
constexpr uint64_t kRegistersEnd = 0x80000000;
constexpr uint64_t kPhysicalView = 0xE0000000;

// Whether the runtime maps the view above 0xE0000000 where guest::Ptr looks for it.
bool PhysicalViewInPlace(uint8_t* base) {
  static const bool in_place = [base] {
    constexpr uint32_t kProbe = 0xE0010000u;
    auto* memory = rex::system::kernel_state()->memory();
    return memory && memory->TranslateVirtual<uint8_t*>(kProbe) == guest::Ptr(base, kProbe);
  }();
  return in_place;
}

}  // namespace

bool Plain(uint8_t* base, const Range& range) {
  if (range.end <= range.begin) return true;  // empty
  if (range.begin < kNullPages || range.end > 0x100000000ull) return false;
  if (range.begin < kRegistersEnd && range.end > kRegistersBegin) return false;
  if (range.end <= kPhysicalView) return true;
  return range.begin >= kPhysicalView && PhysicalViewInPlace(base);
}

}  // namespace cod3::native
