// guest_memory - [overnight-1215] 2026-12-15 DRAFT, not built into any title yet.
//
// One class for the question every title's native renderer asks about a word the game keeps for graphics data (the
// address in a texture, vertex buffer or index buffer header): which guest address does it mean, and how many bytes
// may be read there?
//
// On the console the answer is always "the low 29 bits, in the 512 MB of physical memory", and each port's renderer
// has that written out by hand (word & 0x1FFFF000, word & 0x1FFFFFFC, ...). That is the one thing that keeps a block
// of game data inside the console's 512 MB: move it to guest virtual memory and the cut-down word points at the wrong
// place. CoD3 solved it for its streaming pool (cod3::native_memory::GpuName / GpuRoom, native_memory_shadow.cpp);
// this is the same rule for any number of moved ranges and any title, so the IW ports' zone blocks
// (guest_memory/iw_zone) and CoD3's pool can share it.
//
// The rule (CoD3's, unchanged): a word that lies in a listed range is kept as it is (only the mask's low bits are
// cut); every other word is the 29-bit address in the port's physical view. While no range is listed the answer is
// exactly what the renderers compute today, so adopting the class changes nothing until a port lists a range.
//
// Guardrails this class enforces by itself:
//  - A range must lie in 0x20000000-0x7FFFFFFF. Below that a full address could be mistaken for a cut-down physical
//    one; above it are the physical views. Add() refuses anything else, an empty range, and an overlap.
//  - Nothing here moves memory or decides what may move. Memory the console's graphics or sound chip is given by
//    physical address (write-combined blocks, command buffers, XMA input) is never listed by this class's users.
//  - A failed Add() leaves the table as it was; there is no "assume it worked" state.
//
// Threads: Name / Room / Holds from any thread, a few relaxed loads (one when nothing is listed). Add / Remove from
// any thread, serialised by the class. A range's two ends are one 64-bit word, so a reader never sees the start of
// one range with the end of another.

#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>

namespace guest_memory {

class GraphicsNames {
 public:
  static constexpr size_t kMaxRanges = 8;
  static constexpr uint32_t kLowest = 0x20000000u;   // first address that cannot be a 29-bit physical one
  static constexpr uint32_t kHighest = 0x80000000u;  // one past the last guest virtual address a range may hold
  static constexpr uint32_t kViewBytes = 0x20000000u;

  // `view`: where the port reads physical memory from (CoD3: 0xA0000000). Its low 29 bits must be zero.
  explicit constexpr GraphicsNames(uint32_t view = 0xA0000000u) : view_(view & ~(kViewBytes - 1)) {}
  GraphicsNames(const GraphicsNames&) = delete;
  GraphicsNames& operator=(const GraphicsNames&) = delete;

  // Lists [lo, hi): guest virtual memory that is mapped and may be read as it is. False (and nothing changes) when
  // the range is not inside kLowest-kHighest, is empty, overlaps a listed range, or the table is full.
  bool Add(uint32_t lo, uint32_t hi) {
    if (lo < kLowest || hi <= lo || hi > kHighest) return false;
    std::lock_guard lock(write_);
    size_t free_slot = kMaxRanges;
    for (size_t i = 0; i < kMaxRanges; ++i) {
      const uint64_t r = ranges_[i].load(std::memory_order_relaxed);
      if (!r) {
        if (free_slot == kMaxRanges) free_slot = i;
        continue;
      }
      if (lo < End(r) && Start(r) < hi) return false;
    }
    if (free_slot == kMaxRanges) return false;
    ranges_[free_slot].store(Pack(lo, hi), std::memory_order_release);
    if (free_slot >= used_.load(std::memory_order_relaxed)) used_.store(free_slot + 1, std::memory_order_release);
    return true;
  }

  // Takes the range that starts at `lo` off the list. False when there is none.
  bool Remove(uint32_t lo) {
    std::lock_guard lock(write_);
    for (size_t i = 0; i < kMaxRanges; ++i) {
      const uint64_t r = ranges_[i].load(std::memory_order_relaxed);
      if (r && Start(r) == lo) {
        ranges_[i].store(0, std::memory_order_release);
        return true;
      }
    }
    return false;
  }

  // Whether a full guest address is in a listed range.
  bool Holds(uint32_t address) const { return Find(address) != 0; }

  // The guest address a graphics word means, with `mask` kept (the mask a renderer uses today for that header field,
  // e.g. 0x1FFFF000 for a texture's page address). In a listed range: the word as it is, less the mask's cut low
  // bits. Otherwise: the 29-bit address in the physical view.
  uint32_t Name(uint32_t word, uint32_t mask) const {
    if (Find(word)) return word & (mask | ~(kViewBytes - 1));
    return view_ | (word & mask & (kViewBytes - 1));
  }

  // The bytes that may be read from a name Name() gave: to the end of its range, or to the end of the physical view.
  // 0 for any other address.
  size_t Room(uint32_t name) const {
    if (const uint64_t r = Find(name)) return End(r) - name;
    if (name >= view_ && name - view_ < kViewBytes) return kViewBytes - (name - view_);
    return 0;
  }

  uint32_t view() const { return view_; }

 private:
  static constexpr uint64_t Pack(uint32_t lo, uint32_t hi) { return (uint64_t{lo} << 32) | hi; }
  static constexpr uint32_t Start(uint64_t r) { return static_cast<uint32_t>(r >> 32); }
  static constexpr uint32_t End(uint64_t r) { return static_cast<uint32_t>(r); }

  uint64_t Find(uint32_t address) const {
    const size_t used = used_.load(std::memory_order_acquire);
    for (size_t i = 0; i < used; ++i) {
      const uint64_t r = ranges_[i].load(std::memory_order_relaxed);
      if (r && address >= Start(r) && address < End(r)) return r;
    }
    return 0;
  }

  const uint32_t view_;
  std::mutex write_;
  std::atomic<size_t> used_{0};  // slots ever used: the readers' loop bound (0 while nothing was ever listed)
  std::array<std::atomic<uint64_t>, kMaxRanges> ranges_{};
};

}  // namespace guest_memory
