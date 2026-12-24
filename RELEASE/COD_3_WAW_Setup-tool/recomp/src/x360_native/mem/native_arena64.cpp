// x360_native/mem/native_arena64.cpp - Cross-platform native 64-bit virtual memory arena.

#include "native_arena64.h"

#include <algorithm>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <sys/mman.h>
#include <unistd.h>
#endif

namespace iw::x360::mem {

PlatformMemoryInfo QueryPlatformMemoryInfo() {
  PlatformMemoryInfo info;
#if defined(_WIN32)
  SYSTEM_INFO si{};
  GetSystemInfo(&si);
  info.page_size = si.dwPageSize ? static_cast<size_t>(si.dwPageSize) : 4096u;
  info.alloc_granularity = si.dwAllocationGranularity ? static_cast<size_t>(si.dwAllocationGranularity) : 65536u;
#else
  const long ps = sysconf(_SC_PAGESIZE);
  info.page_size = ps > 0 ? static_cast<size_t>(ps) : 4096u;
  info.alloc_granularity = std::max(info.page_size, static_cast<size_t>(65536u));
#endif
  info.is_64bit = (sizeof(void*) == 8u);
  return info;
}

NativeArena64::~NativeArena64() { Release(); }

bool NativeArena64::Reserve(uint64_t reserve_bytes, bool with_guard_pages) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (base_ != nullptr || reserve_bytes == 0u) return false;

  const PlatformMemoryInfo info = QueryPlatformMemoryInfo();
  commit_step_ = std::max(info.alloc_granularity, kMinGranularity);
  const size_t guard_bytes = with_guard_pages ? commit_step_ : 0u;

  const uint64_t aligned_reserve = AlignUp(static_cast<size_t>(reserve_bytes), commit_step_);
  if (aligned_reserve == 0u) return false;
  if (aligned_reserve > (static_cast<uint64_t>(-1) - 2u * guard_bytes)) return false;
  const uint64_t total_bytes = aligned_reserve + 2u * guard_bytes;

  void* mapping = nullptr;
#if defined(_WIN32)
  mapping = VirtualAlloc(nullptr, static_cast<SIZE_T>(total_bytes), MEM_RESERVE, PAGE_NOACCESS);
  if (mapping == nullptr) return false;
#else
  mapping = mmap(nullptr, static_cast<size_t>(total_bytes), PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (mapping == MAP_FAILED) return false;
#endif

  raw_mapping_ = static_cast<uint8_t*>(mapping);
  raw_bytes_ = total_bytes;
  base_ = raw_mapping_ + guard_bytes;
  reserved_bytes_ = aligned_reserve;
  committed_bytes_ = 0u;
  used_bytes_ = 0u;
  peak_used_bytes_ = 0u;
  allocations_ = 0u;
  commit_ops_ = 0u;
  decommit_ops_ = 0u;
  failed_allocs_ = 0u;
  guard_pages_ = with_guard_pages;
  return true;
}

void NativeArena64::Release() {
  std::lock_guard<std::mutex> lock(mutex_);
  if (raw_mapping_ != nullptr) {
#if defined(_WIN32)
    // Windows requires dwSize == 0 for MEM_RELEASE (releases the whole reservation).
    VirtualFree(raw_mapping_, 0, MEM_RELEASE);
#else
    munmap(raw_mapping_, static_cast<size_t>(raw_bytes_));
#endif
  }
  raw_mapping_ = nullptr;
  raw_bytes_ = 0u;
  base_ = nullptr;
  reserved_bytes_ = 0u;
  committed_bytes_ = 0u;
  used_bytes_ = 0u;
  guard_pages_ = false;
}

bool NativeArena64::CommitToLocked(uint64_t needed_bytes) {
  if (needed_bytes <= committed_bytes_) return true;
  if (needed_bytes > reserved_bytes_) return false;
  const uint64_t target = std::min(reserved_bytes_, static_cast<uint64_t>(AlignUp(static_cast<size_t>(needed_bytes), commit_step_)));
  if (target <= committed_bytes_) return true;
  const uint64_t delta = target - committed_bytes_;
  uint8_t* ptr = base_ + committed_bytes_;

#if defined(_WIN32)
  if (VirtualAlloc(ptr, static_cast<SIZE_T>(delta), MEM_COMMIT, PAGE_READWRITE) == nullptr) {
    return false;
  }
#else
  if (mprotect(ptr, static_cast<size_t>(delta), PROT_READ | PROT_WRITE) != 0) {
    return false;
  }
#endif
  committed_bytes_ = target;
  ++commit_ops_;
  return true;
}

void* NativeArena64::Allocate(size_t bytes, size_t align) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (base_ == nullptr || bytes == 0u) {
    ++failed_allocs_;
    return nullptr;
  }
  if (align < kDefaultAlign) align = kDefaultAlign;
  if ((align & (align - 1u)) != 0u) {
    ++failed_allocs_;
    return nullptr;
  }
  const uint64_t offset = AlignUp(static_cast<size_t>(used_bytes_), align);
  if (offset < used_bytes_ || bytes > (reserved_bytes_ - offset)) {
    ++failed_allocs_;
    return nullptr;
  }
  const uint64_t next_used = offset + bytes;
  if (!CommitToLocked(next_used)) {
    ++failed_allocs_;
    return nullptr;
  }
  used_bytes_ = next_used;
  if (used_bytes_ > peak_used_bytes_) peak_used_bytes_ = used_bytes_;
  ++allocations_;
  return base_ + offset;
}

void NativeArena64::Reset(bool decommit_physical) {
  std::lock_guard<std::mutex> lock(mutex_);
  used_bytes_ = 0u;
  if (decommit_physical && base_ != nullptr && committed_bytes_ > 0u) {
#if defined(_WIN32)
    VirtualFree(base_, static_cast<SIZE_T>(committed_bytes_), MEM_DECOMMIT);
#else
    madvise(base_, static_cast<size_t>(committed_bytes_), MADV_DONTNEED);
    mprotect(base_, static_cast<size_t>(committed_bytes_), PROT_NONE);
#endif
    committed_bytes_ = 0u;
    ++decommit_ops_;
  }
}

Arena64Stats NativeArena64::Stats() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return Arena64Stats{
      reserved_bytes_,
      committed_bytes_,
      used_bytes_,
      peak_used_bytes_,
      allocations_,
      commit_ops_,
      decommit_ops_,
      failed_allocs_,
      guard_pages_,
  };
}

}  // namespace iw::x360::mem
