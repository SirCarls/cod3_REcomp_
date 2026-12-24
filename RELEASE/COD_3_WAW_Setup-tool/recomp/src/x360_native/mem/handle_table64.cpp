// x360_native/mem/handle_table64.cpp - Generation-checked 32-bit guest handle <-> 64-bit native pointer bridge.

#include "handle_table64.h"

namespace iw::x360::mem {

HandleTable64::HandleTable64() : entries_(kMaxSlots + 1u) {
  free_slots_.reserve(kMaxSlots);
  for (uint32_t i = kMaxSlots; i >= 1u; --i) {
    free_slots_.push_back(i);
    entries_[i].generation.store(2u, std::memory_order_relaxed);  // bit 0 == 0 -> free, gen = 1
  }
}

uint32_t HandleTable64::Register(void* native_ptr, uint64_t size_bytes, uint32_t kind, uint32_t owner_tag) {
  if (native_ptr == nullptr) return 0u;
  std::lock_guard<std::mutex> lock(write_mutex_);
  if (free_slots_.empty()) return 0u;

  const uint32_t slot = free_slots_.back();
  free_slots_.pop_back();
  Entry& e = entries_[slot];

  const uint32_t prev = e.generation.load(std::memory_order_relaxed);
  uint32_t gen12 = (prev >> 1) & 0xFFFu;
  if (gen12 == 0u) gen12 = 1u;

  e.ptr_bits.store(reinterpret_cast<uint64_t>(native_ptr), std::memory_order_relaxed);
  e.size_bytes.store(size_bytes, std::memory_order_relaxed);
  e.kind.store(kind, std::memory_order_relaxed);
  e.owner_tag.store(owner_tag, std::memory_order_relaxed);
  // Release fence: readers acquiring `generation` with bit 0 == 1 are guaranteed to see all fields above.
  e.generation.store((gen12 << 1) | 1u, std::memory_order_release);

  ++live_;
  if (live_ > peak_) peak_ = live_;
  ++total_registered_;
  return MakeHandle(slot, gen12);
}

bool HandleTable64::Resolve(uint32_t handle, NativeBlock64* out) const {
  if (!IsNativeHandle(handle)) {
    stale_lookups_.fetch_add(1, std::memory_order_relaxed);
    return false;
  }
  const uint32_t slot = HandleSlot(handle);
  if (slot == 0u || slot > kMaxSlots) {
    stale_lookups_.fetch_add(1, std::memory_order_relaxed);
    return false;
  }
  const uint32_t want_gen = HandleGen(handle);
  const Entry& e = entries_[slot];
  const uint32_t g1 = e.generation.load(std::memory_order_acquire);
  if ((g1 & 1u) == 0u || ((g1 >> 1) & 0xFFFu) != want_gen) {
    stale_lookups_.fetch_add(1, std::memory_order_relaxed);
    return false;
  }
  const uint64_t ptr = e.ptr_bits.load(std::memory_order_relaxed);
  const uint64_t sz = e.size_bytes.load(std::memory_order_relaxed);
  const uint32_t k = e.kind.load(std::memory_order_relaxed);
  const uint32_t owner = e.owner_tag.load(std::memory_order_relaxed);
  // Seqlock-style recheck: ensure slot wasn't recycled while we read its fields.
  const uint32_t g2 = e.generation.load(std::memory_order_acquire);
  if (g1 != g2 || ptr == 0u) {
    stale_lookups_.fetch_add(1, std::memory_order_relaxed);
    return false;
  }
  if (out != nullptr) {
    out->ptr = reinterpret_cast<void*>(ptr);
    out->size_bytes = sz;
    out->kind = k;
    out->owner_tag = owner;
  }
  return true;
}

bool HandleTable64::Unregister(uint32_t handle) {
  if (!IsNativeHandle(handle)) return false;
  const uint32_t slot = HandleSlot(handle);
  if (slot == 0u || slot > kMaxSlots) return false;
  const uint32_t want_gen = HandleGen(handle);

  std::lock_guard<std::mutex> lock(write_mutex_);
  Entry& e = entries_[slot];
  const uint32_t cur = e.generation.load(std::memory_order_relaxed);
  if ((cur & 1u) == 0u || ((cur >> 1) & 0xFFFu) != want_gen) {
    return false;
  }
  uint32_t next_gen12 = (want_gen + 1u) & 0xFFFu;
  if (next_gen12 == 0u) next_gen12 = 1u;
  // Clear live bit & bump generation with release ordering before clearing payload.
  e.generation.store(next_gen12 << 1, std::memory_order_release);
  e.ptr_bits.store(0u, std::memory_order_relaxed);
  e.size_bytes.store(0u, std::memory_order_relaxed);
  e.kind.store(0u, std::memory_order_relaxed);
  e.owner_tag.store(0u, std::memory_order_relaxed);
  free_slots_.push_back(slot);
  --live_;
  ++total_released_;
  return true;
}

uint32_t HandleTable64::UnregisterOwner(uint32_t owner_tag) {
  std::lock_guard<std::mutex> lock(write_mutex_);
  uint32_t released = 0u;
  for (uint32_t slot = 1u; slot <= kMaxSlots; ++slot) {
    Entry& e = entries_[slot];
    const uint32_t cur = e.generation.load(std::memory_order_relaxed);
    if ((cur & 1u) == 0u) continue;
    if (e.owner_tag.load(std::memory_order_relaxed) != owner_tag) continue;
    uint32_t next_gen12 = (((cur >> 1) & 0xFFFu) + 1u) & 0xFFFu;
    if (next_gen12 == 0u) next_gen12 = 1u;
    e.generation.store(next_gen12 << 1, std::memory_order_release);
    e.ptr_bits.store(0u, std::memory_order_relaxed);
    e.size_bytes.store(0u, std::memory_order_relaxed);
    e.kind.store(0u, std::memory_order_relaxed);
    e.owner_tag.store(0u, std::memory_order_relaxed);
    free_slots_.push_back(slot);
    --live_;
    ++total_released_;
    ++released;
  }
  return released;
}

void HandleTable64::Clear() {
  std::lock_guard<std::mutex> lock(write_mutex_);
  free_slots_.clear();
  for (uint32_t slot = kMaxSlots; slot >= 1u; --slot) {
    Entry& e = entries_[slot];
    const uint32_t cur = e.generation.load(std::memory_order_relaxed);
    uint32_t next_gen12 = (((cur >> 1) & 0xFFFu) + 1u) & 0xFFFu;
    if (next_gen12 == 0u) next_gen12 = 1u;
    e.generation.store(next_gen12 << 1, std::memory_order_release);
    e.ptr_bits.store(0u, std::memory_order_relaxed);
    e.size_bytes.store(0u, std::memory_order_relaxed);
    e.kind.store(0u, std::memory_order_relaxed);
    e.owner_tag.store(0u, std::memory_order_relaxed);
    free_slots_.push_back(slot);
  }
  live_ = 0u;
}

HandleTableStats HandleTable64::Stats() const {
  std::lock_guard<std::mutex> lock(write_mutex_);
  return HandleTableStats{
      live_,
      peak_,
      total_registered_,
      total_released_,
      stale_lookups_.load(std::memory_order_relaxed),
  };
}

}  // namespace iw::x360::mem
