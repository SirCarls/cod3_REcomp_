// [native-layout] 2026-12-15 iw::layout: native (PC-layout) copies of load-once guest assets.
//
// One converter per asset type builds a PC-layout object (host-endian values, real host pointers) from the guest's
// big-endian bytes at the type's load fix-up, once per load. The registry owns those objects and maps the guest
// address to them, so native code asks Find<NativeMesh>(guest_mesh) instead of reading the guest copy.
//
// The guest copy is never removed while any translated function still touches the type (layout_scan.py's
// accessors.tsv lists them). Until then:
//   * Mode::kShadow   native copy built and round-trip checked; nothing reads it (proof stage);
//   * Mode::kNative   native readers use it; guest copy kept and stays authoritative for guest code;
//   * Mode::kOnly     (later) the guest copy may be dropped: every accessor is native.
// Each type's guest writers after load (from the scan) must call Invalidate(guest) or a Sync hook; a type with a
// guest writer that has no hook cannot leave kShadow. That rule is enforced by AssetTypeState::CanUseNative().
//
// Thread safety: Register/Release happen on the loading thread; Find runs on any thread. A shared_mutex guards the
// map; objects are immutable after OnLoad (mutable per-frame fields live elsewhere, never in a NativeAsset) and are
// shared_ptr-owned, so a reader keeps its object alive across a concurrent unload.
// Frame rate: nothing here reads a clock; conversion happens at load and its cost is not per frame.
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <unordered_map>

#include "guest_view.h"

namespace iw::layout {

enum class Mode : uint8_t { kOff = 0, kShadow = 1, kNative = 2, kOnly = 3 };

// Base of every native asset. Holds what every type needs for the census and the check.
class NativeAsset {
 public:
  virtual ~NativeAsset() = default;
  uint32_t guest() const { return guest_; }
  uint32_t fourcc() const { return fourcc_; }

 protected:
  NativeAsset(uint32_t fourcc, uint32_t guest) : guest_(guest), fourcc_(fourcc) {}

 private:
  uint32_t guest_;
  uint32_t fourcc_;
};

// Counters one type keeps; printed in the exit report.
struct AssetTypeStats {
  std::atomic<uint64_t> converted{0}, refused{0}, mismatched{0}, released{0}, finds{0}, misses{0};
};

// One asset type's converter: reads guest bytes, builds the native object, and can write the guest image of what it
// read (round trip) so the check compares every byte it claims to understand.
class AssetConverter {
 public:
  virtual ~AssetConverter() = default;
  virtual uint32_t fourcc() const = 0;
  virtual const char* name() const = 0;
  // Builds the native object, or nullptr when the guest data is outside what this converter understands
  // (view.ok() false, unknown version, counts out of range). Never partially builds.
  virtual std::unique_ptr<NativeAsset> Convert(GuestView& view, uint32_t guest) const = 0;
  // Writes the guest bytes the native object stands for. FirstDifference against the guest must be 0.
  virtual void Encode(const NativeAsset& asset, GuestImage& image) const = 0;
};

class AssetTypeState {
 public:
  AssetTypeState(const AssetConverter& conv, Mode mode, bool all_writers_hooked)
      : conv_(conv), mode_(mode), writers_hooked_(all_writers_hooked) {}
  const AssetConverter& converter() const { return conv_; }
  Mode mode() const { return mode_; }
  // kNative needs every guest writer after load hooked (else the native copy could go stale).
  bool CanUseNative() const { return mode_ >= Mode::kNative && writers_hooked_; }
  AssetTypeStats& stats() { return stats_; }
  void Disable() { mode_ = Mode::kOff; }

 private:
  const AssetConverter& conv_;
  Mode mode_;
  bool writers_hooked_;
  AssetTypeStats stats_;
};

class AssetRegistry {
 public:
  // Called from the type's load fix-up hook after the game's own fix-up ran. host_lo is the host address of guest lo.
  // Returns the native object (empty when refused, mismatched or the type is off).
  std::shared_ptr<const NativeAsset> OnLoad(AssetTypeState& type, const uint8_t* host_lo, uint32_t lo, uint32_t hi, uint32_t guest,
                            bool check) {
    if (type.mode() == Mode::kOff) return nullptr;
    GuestView view(host_lo, lo, hi);
    std::unique_ptr<NativeAsset> obj = type.converter().Convert(view, guest);
    if (!obj || !view.ok()) {
      type.stats().refused++;
      return nullptr;
    }
    if (check) {
      GuestImage img(lo, hi - lo);
      type.converter().Encode(*obj, img);
      if (img.overflow() || img.FirstDifference(host_lo) != 0) {
        type.stats().mismatched++;
        type.Disable();  // the game's copy stays the only copy for the rest of the session
        return nullptr;
      }
    }
    std::shared_ptr<const NativeAsset> shared(std::move(obj));
    {
      std::unique_lock lk(mu_);
      map_[guest] = shared;
    }
    type.stats().converted++;
    return shared;
  }

  // Called from the type's unload hook before the game frees the guest copy.
  void OnUnload(AssetTypeState& type, uint32_t guest) {
    std::unique_lock lk(mu_);
    if (map_.erase(guest)) type.stats().released++;
  }

  // A reader holds the shared_ptr for as long as it uses the object, so an unload on the loading thread never frees
  // it under a reader (level changes while the render thread still has last frame's list).
  template <class T>
  std::shared_ptr<const T> Find(AssetTypeState& type, uint32_t guest) {
    if (!type.CanUseNative()) return nullptr;
    std::shared_lock lk(mu_);
    auto it = map_.find(guest);
    type.stats().finds++;
    if (it == map_.end() || it->second->fourcc() != type.converter().fourcc()) {
      type.stats().misses++;
      return nullptr;
    }
    return std::static_pointer_cast<const T>(it->second);
  }

  size_t size() const {
    std::shared_lock lk(mu_);
    return map_.size();
  }

 private:
  mutable std::shared_mutex mu_;
  std::unordered_map<uint32_t, std::shared_ptr<const NativeAsset>> map_;
};

}  // namespace iw::layout
