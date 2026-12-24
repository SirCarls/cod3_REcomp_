// x360_native/mem/native_arena64.h - Cross-platform native 64-bit virtual memory arena.
//
// Moves expanded game/renderer assets (native-endian meshes, textures, expanded zones, audio)
// cleanly beyond the Xbox 360's 512 MiB / 32-bit guest ceiling into native 64-bit virtual
// address space on Linux (x86_64/ARM64), Windows (x86_64/ARM64), and macOS (Apple Silicon).
//
// Platform & hardware safeguards built in:
//  - Granularity: all reservations/commits align to max(OS allocation granularity, 64 KiB),
//    satisfying Linux 4 KiB, macOS Apple Silicon 16 KiB, and Windows VirtualAlloc 64 KiB.
//  - Strict W^X: data-only RW/NONE mappings (never executable; safe under macOS hardened runtime
//    and Windows ACG/CFG).
//  - Guard pages: optional leading/trailing PROT_NONE / PAGE_NOACCESS guard pages catch OOB bugs.
//  - Alignment: every sub-allocation aligns to at least 64 bytes (cache-line & AVX/NEON safe).
//  - Clean decommit: MADV_DONTNEED / VirtualFree(MEM_DECOMMIT) returns physical RAM on level unload
//    while preserving the 64-bit reservation; VirtualFree(0, MEM_RELEASE) only at destruction.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>

namespace iw::x360::mem {

struct PlatformMemoryInfo {
  size_t page_size = 4096u;
  size_t alloc_granularity = 65536u;
  bool is_64bit = sizeof(void*) == 8u;
};

// Queries the host OS page size and allocation granularity (always >= 64 KiB safe step).
PlatformMemoryInfo QueryPlatformMemoryInfo();

// Rounds `value` up to a power-of-two `alignment` (returns 0 on overflow).
inline size_t AlignUp(size_t value, size_t alignment) {
  if (alignment == 0u || (alignment & (alignment - 1u)) != 0u) return 0u;
  const size_t mask = alignment - 1u;
  if (value > (static_cast<size_t>(-1) - mask)) return 0u;
  return (value + mask) & ~mask;
}

struct Arena64Stats {
  uint64_t reserved_bytes = 0;
  uint64_t committed_bytes = 0;
  uint64_t used_bytes = 0;
  uint64_t peak_used_bytes = 0;
  uint64_t allocations = 0;
  uint64_t commit_ops = 0;
  uint64_t decommit_ops = 0;
  uint64_t failed_allocs = 0;
  bool guard_pages = false;
};

// Reserve-once, commit-on-demand, decommit-on-reset native 64-bit linear arena.
// Supports multi-GiB reservations (>4 GiB) with near-zero physical RAM overhead until touched.
class NativeArena64 {
 public:
  static constexpr size_t kMinGranularity = 65536u;  // 64 KiB: safe on Linux 4K, macOS 16K, Windows 64K
  static constexpr size_t kDefaultAlign = 64u;       // cache-line / SIMD alignment

  NativeArena64() = default;
  ~NativeArena64();

  NativeArena64(const NativeArena64&) = delete;
  NativeArena64& operator=(const NativeArena64&) = delete;

  // Reserves `reserve_bytes` of native 64-bit virtual address space (rounded to >= 64 KiB).
  // When `with_guard_pages` is true, reserves an inaccessible guard region before and after.
  bool Reserve(uint64_t reserve_bytes, bool with_guard_pages = true);

  // Releases the entire OS virtual reservation.
  void Release();

  // Allocates `bytes` aligned to `align` (power of two, clamped >= kDefaultAlign), committing
  // additional OS pages on demand. Returns nullptr on OOM or overflow. Thread-safe.
  void* Allocate(size_t bytes, size_t align = kDefaultAlign);

  // Resets the arena cursor to 0. When `decommit_physical` is true, returns committed physical
  // pages back to the OS (MADV_DONTNEED / MEM_DECOMMIT) while keeping the 64-bit reservation.
  void Reset(bool decommit_physical = true);

  bool IsReserved() const { return base_ != nullptr; }
  uintptr_t BaseAddress() const { return reinterpret_cast<uintptr_t>(base_); }
  uint64_t ReservedBytes() const { return reserved_bytes_; }
  Arena64Stats Stats() const;

 private:
  bool CommitToLocked(uint64_t needed_bytes);

  mutable std::mutex mutex_;
  uint8_t* raw_mapping_ = nullptr;  // includes leading guard page if enabled
  uint64_t raw_bytes_ = 0;
  uint8_t* base_ = nullptr;         // usable 64-bit base
  uint64_t reserved_bytes_ = 0;
  uint64_t committed_bytes_ = 0;
  uint64_t used_bytes_ = 0;
  uint64_t peak_used_bytes_ = 0;
  uint64_t allocations_ = 0;
  uint64_t commit_ops_ = 0;
  uint64_t decommit_ops_ = 0;
  uint64_t failed_allocs_ = 0;
  size_t commit_step_ = kMinGranularity;
  bool guard_pages_ = false;
};

}  // namespace iw::x360::mem
