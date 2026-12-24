// Shared by every Xbox 360 title's port - [x360-native-gpu-mem] 2026-12-16
// Native Direct3D "no graphics hardware" bypass state machine (generalized from CoD3's d3d_bypass.cpp).
// Offsets come from W/results/native-convert/GPU-MATRIX.md (verified per title against each game's D3D device layout).
// Header + source have zero SDK dependency so they can be host-tested across Linux and Windows.
#pragma once

#include <atomic>
#include <cstdint>

namespace iw::x360::gpu {

// Verified Direct3D device field offsets for one Xbox 360 title (decimal offsets from GPU-MATRIX.md).
struct D3dRingLayout {
  const char* title = "";
  uint32_t bypass_byte_offset = 0;       // u8 flags byte holding the no-hardware bit
  uint8_t bypass_mask = 0;               // bit mask inside bypass_byte_offset (0x02 or 0x04)
  uint32_t writeback_offset = 0;         // u32 guest pointer to write-back block (wb[0] = completed fence)
  uint32_t next_fence_offset = 0;        // u32 next fence id issued by CPU
  uint32_t deferred_submits_offset = 0;  // u32 deferred-submit list length (0 = empty)
  uint32_t pix_capture_offset = 0;       // u32 PIX capture object pointer (non-zero makes bypass partial)

  constexpr bool valid() const {
    return bypass_byte_offset != 0 && bypass_mask != 0 && writeback_offset != 0 && next_fence_offset != 0 &&
           deferred_submits_offset != 0 && pix_capture_offset != 0;
  }
};

// Verified per-title presets (GPU-MATRIX.md lines 52-56).
inline constexpr D3dRingLayout kRingCod3{"cod3", 10809u, 0x02u, 10768u, 10780u, 10868u, 19956u};
inline constexpr D3dRingLayout kRingWaw{"waw", 10941u, 0x02u, 10896u, 10908u, 11008u, 21532u};
inline constexpr D3dRingLayout kRingBo1{"bo1", 10941u, 0x02u, 10896u, 10908u, 11012u, 21748u};
inline constexpr D3dRingLayout kRingCod2{"cod2", 10433u, 0x04u, 10384u, 10396u, 10492u, 20416u};
inline constexpr D3dRingLayout kRingCod4{"cod4", 10941u, 0x02u, 10896u, 10908u, 11000u, 21516u};
inline constexpr D3dRingLayout kRingCodClassic{"codclassic", 10941u, 0x02u, 10896u, 10908u, 11012u, 21532u};

struct FenceSnapshot {
  bool readable = false;
  bool bypass_active = false;
  uint32_t writeback_ptr = 0;
  uint32_t writeback_fence = 0;
  uint32_t next_fence = 0;
  uint32_t deferred_submits = 0;
  uint32_t pix_capture = 0;
};

struct BypassStats {
  uint64_t ring_inits = 0;
  uint64_t already_bypassed = 0;
  uint64_t pix_detected = 0;
  uint64_t unload_fences = 0;
  uint64_t deferred_cleared = 0;
};

// Manages Xbox 360 Direct3D's no-hardware mode so native Vulkan/DX12 renderers write zero packets to the Xenos ring.
class D3dNoHardware {
 public:
  explicit D3dNoHardware(D3dRingLayout layout) : layout_(layout) {}

  const D3dRingLayout& layout() const { return layout_; }

  // Called immediately after D3D's ring-buffer initialization completes for `device_addr`.
  // Sets the no-hardware bit and clears any pending deferred-submit count. Returns true if applied.
  bool OnRingInit(uint8_t* base, uint32_t device_addr, bool clear_deferred = true);

  // Called during level unload / shutdown fences: ensures the CPU write-back fence catches up to next_fence
  // and clears deferred submits so no guest wait loops on an unemulated Xenos command processor.
  bool OnUnloadFence(uint8_t* base, uint32_t device_addr);

  // Non-mutating diagnostic snapshot of the D3D device's ring/fence state.
  FenceSnapshot Snapshot(const uint8_t* base, uint32_t device_addr) const;

  BypassStats stats() const;

 private:
  D3dRingLayout layout_;
  std::atomic<uint64_t> ring_inits_{0};
  std::atomic<uint64_t> already_bypassed_{0};
  std::atomic<uint64_t> pix_detected_{0};
  std::atomic<uint64_t> unload_fences_{0};
  std::atomic<uint64_t> deferred_cleared_{0};
};

}  // namespace iw::x360::gpu
