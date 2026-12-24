// Shared by every Xbox 360 game's port - [clock-effects-audit] 2026-12-22: see spare_memory.h.

#include "guest_memory/spare_memory.h"

#include <rex/system/kernel_state.h>
#include <rex/system/xmemory.h>

namespace guest_memory {

SpareMemory& SpareMemory::Shared() {
  static SpareMemory memory;
  return memory;
}

uint32_t SpareMemory::Take(uint32_t bytes) {
  constexpr uint32_t kPage = 64 * 1024;
  auto* kernel = rex::system::kernel_state();
  auto* memory = kernel ? kernel->memory() : nullptr;
  if (!memory) return 0;
  uint32_t address = 0;
  const bool taken = memory->LookupHeapByType(/*physical=*/true, kPage)
                         ->AllocSystemHeap(bytes, kPage,
                                           rex::memory::kMemoryAllocationReserve | rex::memory::kMemoryAllocationCommit,
                                           rex::memory::kMemoryProtectRead | rex::memory::kMemoryProtectWrite,
                                           /*top_down=*/true, &address);
  if (!taken) return 0;
  memory->Zero(address, bytes);
  return address;
}

}  // namespace guest_memory
