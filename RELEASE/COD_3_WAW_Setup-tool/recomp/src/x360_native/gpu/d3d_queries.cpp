// x360_native/gpu/d3d_queries.cpp - Shared Xbox 360 Direct3D occlusion/event query responder.

#include "d3d_queries.h"

namespace iw::x360::gpu {

D3dQueries::Slot* D3dQueries::FindLocked(uint32_t query_addr) {
  if (query_addr == 0u) return nullptr;
  for (auto& s : slots_) {
    if (s.active && s.addr == query_addr) return &s;
  }
  return nullptr;
}

D3dQueries::Slot* D3dQueries::FindOrAllocLocked(uint32_t query_addr) {
  if (query_addr == 0u) return nullptr;
  if (auto* existing = FindLocked(query_addr)) return existing;
  for (auto& s : slots_) {
    if (!s.active) {
      s = Slot{query_addr, default_samples_, true, false, false};
      return &s;
    }
  }
  Slot& victim = slots_[next_evict_ % kMaxTrackedQueries];
  ++next_evict_;
  victim = Slot{query_addr, default_samples_, true, false, false};
  return &victim;
}

void D3dQueries::OnIssue(uint32_t query_addr, uint32_t flags) {
  if (query_addr == 0u) return;
  std::lock_guard<std::mutex> lock(mutex_);
  Slot* s = FindOrAllocLocked(query_addr);
  if (!s) return;
  if ((flags & static_cast<uint32_t>(QueryIssueFlags::kBegin)) != 0u) {
    s->completed = false;
    begins_.fetch_add(1, std::memory_order_relaxed);
  }
  if ((flags & static_cast<uint32_t>(QueryIssueFlags::kEnd)) != 0u) {
    s->completed = true;
    ends_.fetch_add(1, std::memory_order_relaxed);
  }
}

void D3dQueries::SetNativeSamples(uint32_t query_addr, uint32_t samples) {
  if (query_addr == 0u) return;
  std::lock_guard<std::mutex> lock(mutex_);
  Slot* s = FindOrAllocLocked(query_addr);
  if (!s) return;
  s->samples = samples;
  s->has_native_samples = true;
  s->completed = true;
}

QueryAnswer D3dQueries::OnGetData(uint32_t query_addr, bool /*flush*/) {
  if (query_addr == 0u) {
    answered_default_.fetch_add(1, std::memory_order_relaxed);
    return QueryAnswer{true, default_samples_};
  }
  std::lock_guard<std::mutex> lock(mutex_);
  Slot* s = FindLocked(query_addr);
  if (!s) {
    answered_default_.fetch_add(1, std::memory_order_relaxed);
    return QueryAnswer{true, default_samples_};
  }
  answered_known_.fetch_add(1, std::memory_order_relaxed);
  return QueryAnswer{true, s->has_native_samples ? s->samples : default_samples_};
}

void D3dQueries::OnDestroy(uint32_t query_addr) {
  if (query_addr == 0u) return;
  std::lock_guard<std::mutex> lock(mutex_);
  if (Slot* s = FindLocked(query_addr)) {
    *s = Slot{};
  }
}

void D3dQueries::Reset() {
  std::lock_guard<std::mutex> lock(mutex_);
  slots_.fill(Slot{});
  next_evict_ = 0;
}

QueryStats D3dQueries::stats() const {
  return QueryStats{
      begins_.load(std::memory_order_relaxed),
      ends_.load(std::memory_order_relaxed),
      answered_known_.load(std::memory_order_relaxed),
      answered_default_.load(std::memory_order_relaxed),
  };
}

}  // namespace iw::x360::gpu
