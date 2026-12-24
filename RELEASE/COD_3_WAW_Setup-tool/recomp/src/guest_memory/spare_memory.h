// Shared by every Xbox 360 game's port - [clock-effects-audit] 2026-12-22: the console's memory that a game's own pool
// leaves over.
//
// An Infinity Ward game takes one pool of the console's 512 MB when it starts, 407 to 431 MB, and loads everything into
// it. Its biggest levels fill that pool almost to the end. What the PC version needs on top of the console game (bigger
// pictures, more water tiles) must come from somewhere else, or those levels stop with "Need N more bytes".
//
// At least 32 MB are always left over: the console kept that much for its own system, and the PC version doesn't.
//
// It is the pool's kind of memory, pages of 64 KB that the GPU reads too, so the game's code can treat an address in it
// like one in its pool.

#pragma once

#include <cstdint>

namespace guest_memory {

// Where memory outside the game's pool comes from. A test puts a made-up one in its place.
class MemorySource {
 public:
  virtual ~MemorySource() = default;

  // The guest address of `bytes` of memory, all zeros, that stay taken until the program ends. 0 when there is no room.
  virtual uint32_t Take(uint32_t bytes) = 0;
};

class SpareMemory final : public MemorySource {
 public:
  static SpareMemory& Shared();
  uint32_t Take(uint32_t bytes) override;
};

}  // namespace guest_memory
