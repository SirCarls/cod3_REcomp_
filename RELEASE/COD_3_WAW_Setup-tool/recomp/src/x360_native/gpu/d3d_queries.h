// x360_native/gpu/d3d_queries.h - Shared Xbox 360 Direct3D occlusion/event query responder.
//
// Answers guest IDirect3DQuery9::Issue / GetData calls natively when no Xenos GPU command
// processor is emulated, preventing infinite GetData spin-waits and allowing ngl_vk to feed
// real native occlusion sample counts (e.g., for effects governors and sun flares).
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>

namespace iw::x360::gpu {

// Verified per-title D3DQuery_Issue guest addresses from GPU-MATRIX.md (0 = unmapped/not present).
struct QueryAddresses {
  const char* title = "";
  uint32_t query_issue_sp = 0;
  uint32_t query_issue_mp = 0;
};

inline constexpr QueryAddresses kQueriesCod3{"cod3", 0x822ED390u, 0u};
inline constexpr QueryAddresses kQueriesWaw{"waw", 0x82364248u, 0u};
inline constexpr QueryAddresses kQueriesBo1{"bo1", 0x824B7EE8u, 0u};
inline constexpr QueryAddresses kQueriesCod2{"cod2", 0x820A9958u, 0x820A88B8u};
inline constexpr QueryAddresses kQueriesCod4{"cod4", 0x8209CF10u, 0x820AC7F0u};
inline constexpr QueryAddresses kQueriesCodClassic{"codclassic", 0u, 0u};

enum class QueryIssueFlags : uint32_t {
  kEnd = 1u,    // D3DISSUE_END
  kBegin = 2u,  // D3DISSUE_BEGIN
};

struct QueryAnswer {
  bool ready = false;
  uint32_t samples = 0;
};

struct QueryStats {
  uint64_t begins = 0;
  uint64_t ends = 0;
  uint64_t answered_known = 0;
  uint64_t answered_default = 0;
};

class D3dQueries {
 public:
  static constexpr size_t kMaxTrackedQueries = 256u;

  explicit D3dQueries(uint32_t default_samples = 0u) : default_samples_(default_samples) {}

  // Records a guest IDirect3DQuery9::Issue(flags) call.
  void OnIssue(uint32_t query_addr, uint32_t flags);

  // Injects a native renderer sample count (e.g., from ngl_vk occlusion query) for `query_addr`.
  void SetNativeSamples(uint32_t query_addr, uint32_t samples);

  // Answers a guest IDirect3DQuery9::GetData call without blocking on an emulated GPU.
  QueryAnswer OnGetData(uint32_t query_addr, bool flush = false);

  // Removes a destroyed query from the tracking table.
  void OnDestroy(uint32_t query_addr);

  void Reset();
  QueryStats stats() const;

 private:
  struct Slot {
    uint32_t addr = 0;
    uint32_t samples = 0;
    bool active = false;
    bool completed = false;
    bool has_native_samples = false;
  };

  Slot* FindLocked(uint32_t query_addr);
  Slot* FindOrAllocLocked(uint32_t query_addr);

  uint32_t default_samples_ = 0;
  mutable std::mutex mutex_;
  std::array<Slot, kMaxTrackedQueries> slots_{};
  size_t next_evict_ = 0;

  std::atomic<uint64_t> begins_{0};
  std::atomic<uint64_t> ends_{0};
  std::atomic<uint64_t> answered_known_{0};
  std::atomic<uint64_t> answered_default_{0};
};

}  // namespace iw::x360::gpu
