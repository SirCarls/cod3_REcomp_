// x360_native/gpu/d3d_skip_draws.cpp - Shared Xbox 360 Direct3D draw-skip gate for native renderers.

#include "d3d_skip_draws.h"

namespace iw::x360::gpu {

bool D3dSkipDraws::ShouldSkip(D3dDrawKind kind) {
  if (!native_presenting_.load(std::memory_order_acquire)) {
    return false;
  }
  switch (kind) {
    case D3dDrawKind::kDrawIndexed:
      skipped_indexed_.fetch_add(1, std::memory_order_relaxed);
      break;
    case D3dDrawKind::kDrawUp:
      skipped_up_.fetch_add(1, std::memory_order_relaxed);
      break;
    case D3dDrawKind::kDraw:
      skipped_draw_.fetch_add(1, std::memory_order_relaxed);
      break;
    case D3dDrawKind::kClear:
      skipped_clear_.fetch_add(1, std::memory_order_relaxed);
      break;
    case D3dDrawKind::kResolve:
      skipped_resolve_.fetch_add(1, std::memory_order_relaxed);
      break;
  }
  return true;
}

SkipDrawStats D3dSkipDraws::stats() const {
  return SkipDrawStats{
      skipped_indexed_.load(std::memory_order_relaxed),
      skipped_up_.load(std::memory_order_relaxed),
      skipped_draw_.load(std::memory_order_relaxed),
      skipped_clear_.load(std::memory_order_relaxed),
      skipped_resolve_.load(std::memory_order_relaxed),
  };
}

void D3dSkipDraws::ResetStats() {
  skipped_indexed_.store(0, std::memory_order_relaxed);
  skipped_up_.store(0, std::memory_order_relaxed);
  skipped_draw_.store(0, std::memory_order_relaxed);
  skipped_clear_.store(0, std::memory_order_relaxed);
  skipped_resolve_.store(0, std::memory_order_relaxed);
}

}  // namespace iw::x360::gpu
