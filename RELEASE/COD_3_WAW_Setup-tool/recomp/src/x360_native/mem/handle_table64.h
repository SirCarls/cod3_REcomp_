// x360_native/mem/handle_table64.h - Generation-checked 32-bit guest handle <-> 64-bit native pointer bridge.
//
// Allows 32-bit recompiled Xbox 360 PowerPC code to reference arbitrarily large native 64-bit
// allocations (meshes, textures, expanded fastfile zones > 4 GiB, native audio) without ever
// truncating a 64-bit pointer or colliding with Xbox 360 guest RAM.
//
// Handle bit layout (32-bit):
//   [31..28] kSentinelTag = 0xE (guest range 0xE0000000..0xEFFFFFFF, disjoint from X360 RAM/VM)
//   [27..16] 12-bit generation counter (1..4095, rejects ABA / use-after-free cleanly)
//   [15..0]  16-bit slot index (up to 65,535 live 64-bit native objects per table)
//
// Cross-CPU safety: uses acquire/release atomics so ARM64 (macOS Apple Silicon / Windows ARM64)
// and x86_64 observe identical visibility without TSO assumptions.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <vector>

namespace iw::x360::mem {

struct NativeBlock64 {
  void* ptr = nullptr;
  uint64_t size_bytes = 0;
  uint32_t kind = 0;
  uint32_t owner_tag = 0;
};

struct HandleTableStats {
  uint32_t live_handles = 0;
  uint32_t peak_handles = 0;
  uint64_t total_registered = 0;
  uint64_t total_released = 0;
  uint64_t stale_lookups = 0;
};

class HandleTable64 {
 public:
  static constexpr uint32_t kSentinelMask = 0xF0000000u;
  static constexpr uint32_t kSentinelTag = 0xE0000000u;
  static constexpr uint32_t kMaxSlots = 65535u;

  HandleTable64();

  // Returns true if `handle` carries the native 64-bit handle sentinel tag (0xE.......).
  static constexpr bool IsNativeHandle(uint32_t handle) {
    return (handle & kSentinelMask) == kSentinelTag && (handle & 0xFFFFu) != 0u;
  }

  // Registers a 64-bit native pointer and returns a generation-checked 32-bit guest handle (0 on full/null).
  uint32_t Register(void* native_ptr, uint64_t size_bytes, uint32_t kind = 0u, uint32_t owner_tag = 0u);

  // Resolves a 32-bit handle back to its 64-bit native block. Returns false on invalid/stale/freed handle.
  // Lock-free fast path (acquire load on generation) safe on x86_64 and ARM64.
  bool Resolve(uint32_t handle, NativeBlock64* out) const;

  // Releases a handle, bumping its generation so all stale copies immediately fail Resolve().
  bool Unregister(uint32_t handle);

  // Unregisters every handle belonging to `owner_tag` (e.g., on zone/level unload). Returns count released.
  uint32_t UnregisterOwner(uint32_t owner_tag);

  void Clear();
  HandleTableStats Stats() const;

 private:
  struct Entry {
    std::atomic<uint32_t> generation{1u};  // odd = free, even = live? No: low bit 1 = live, upper 12 bits = gen
    std::atomic<uint64_t> ptr_bits{0u};
    std::atomic<uint64_t> size_bytes{0u};
    std::atomic<uint32_t> kind{0u};
    std::atomic<uint32_t> owner_tag{0u};
  };

  static constexpr uint32_t MakeHandle(uint32_t slot, uint32_t gen12) {
    return kSentinelTag | ((gen12 & 0xFFFu) << 16) | (slot & 0xFFFFu);
  }
  static constexpr uint32_t HandleSlot(uint32_t h) { return h & 0xFFFFu; }
  static constexpr uint32_t HandleGen(uint32_t h) { return (h >> 16) & 0xFFFu; }

  mutable std::mutex write_mutex_;
  std::vector<Entry> entries_;  // indexed 1..kMaxSlots
  std::vector<uint32_t> free_slots_;
  uint32_t live_ = 0;
  uint32_t peak_ = 0;
  uint64_t total_registered_ = 0;
  uint64_t total_released_ = 0;
  mutable std::atomic<uint64_t> stale_lookups_{0};
};

}  // namespace iw::x360::mem
