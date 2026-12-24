// x360_native/gpu/d3d_skip_draws.h - Shared Xbox 360 Direct3D draw-skip gate for native renderers.
//
// Once the native Vulkan/DX12 renderer is presenting, guest Direct3D draw/clear/resolve calls
// produce work that is never shown. This lock-free gate lets any Xbox 360 title drop those calls
// cleanly while tracking per-category skip counts for diagnostics.
#pragma once

#include <atomic>
#include <cstdint>

namespace iw::x360::gpu {

// Verified per-title D3D draw/resolve addresses from GPU-MATRIX.md lines 46-48.
struct DrawAddresses {
  const char* title = "";
  uint32_t swap_sp = 0;
  uint32_t swap_mp = 0;
  uint32_t draw_indexed_sp = 0;
  uint32_t draw_indexed_mp = 0;
  uint32_t resolve_sp = 0;
  uint32_t resolve_mp = 0;
};

inline constexpr DrawAddresses kDrawsCod3{"cod3", 0x822F4C28u, 0u, 0x822F3A28u, 0u, 0x822EFFF0u, 0u};
inline constexpr DrawAddresses kDrawsWaw{"waw", 0x8235E6D8u, 0u, 0x82352F00u, 0u, 0x8235F4F0u, 0u};
inline constexpr DrawAddresses kDrawsBo1{"bo1", 0x824B4F60u, 0u, 0x824A40C8u, 0u, 0x824AEF58u, 0u};
inline constexpr DrawAddresses kDrawsCod2{"cod2", 0x820A7F98u, 0x820A6EF8u, 0x820A7228u, 0x820A6188u, 0x820AD6E0u, 0x820AC640u};
inline constexpr DrawAddresses kDrawsCod4{"cod4", 0x820A0FF0u, 0x820B08D0u, 0x8209BD80u, 0x820AB660u, 0x820A8B20u, 0x820B8410u};
inline constexpr DrawAddresses kDrawsCodClassic{"codclassic", 0x82217A28u, 0x82225958u, 0x8221D110u, 0x8222B040u, 0x8221DCC8u, 0x8222BBF8u};

enum class D3dDrawKind : uint8_t {
  kDrawIndexed = 0,
  kDrawUp = 1,
  kDraw = 2,
  kClear = 3,
  kResolve = 4,
};

struct SkipDrawStats {
  uint64_t draw_indexed = 0;
  uint64_t draw_up = 0;
  uint64_t draw = 0;
  uint64_t clear = 0;
  uint64_t resolve = 0;

  uint64_t total() const { return draw_indexed + draw_up + draw + clear + resolve; }
};

class D3dSkipDraws {
 public:
  explicit D3dSkipDraws(DrawAddresses addrs = {}) : addrs_(addrs) {}

  const DrawAddresses& addresses() const { return addrs_; }

  void SetNativePresenting(bool active) { native_presenting_.store(active, std::memory_order_release); }
  bool NativePresenting() const { return native_presenting_.load(std::memory_order_acquire); }

  // Returns true if the guest D3D call should be skipped (and increments its skip counter).
  bool ShouldSkip(D3dDrawKind kind);

  SkipDrawStats stats() const;
  void ResetStats();

 private:
  DrawAddresses addrs_;
  std::atomic<bool> native_presenting_{false};
  std::atomic<uint64_t> skipped_indexed_{0};
  std::atomic<uint64_t> skipped_up_{0};
  std::atomic<uint64_t> skipped_draw_{0};
  std::atomic<uint64_t> skipped_clear_{0};
  std::atomic<uint64_t> skipped_resolve_{0};
};

}  // namespace iw::x360::gpu
