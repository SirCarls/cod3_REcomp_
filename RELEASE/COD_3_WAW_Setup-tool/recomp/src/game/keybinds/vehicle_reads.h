// cod3 - which of a vehicle's controls the game has read lately. Both programs (campaign, cod3mp).
//
// A vehicle reads its controls in every game update while the player drives it, and nothing tells when that ends. So a
// control counts as in use from a read until kRememberedMs of play have gone by without another one.
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace cod3::binds {

// Remembers a vehicle's reads of its controls, by the game's clock. A picture can last longer than kRememberedMs, so a
// control read since the last controller poll stays in use whatever the time: a vehicle that is still driven keeps its
// controls at any frame rate, and one the player left gives them up after kRememberedMs, or at the second picture
// without it when pictures are longer. Reads and polls come from the game thread; any thread may ask.
class VehicleReads {
 public:
  static constexpr int kContexts = 2;  // the game's alias contexts: 0 Vehicle (the jeep), 1 VehicleTank
  static constexpr int kAliases = 8;   // alias ids answered (0 Gas ... 4 FireCoax; cod3mp reads a 5 too)
  static constexpr int64_t kRememberedMs = 250;

  static bool Known(int context, int alias) {
    return context >= 0 && context < kContexts && alias >= 0 && alias < kAliases;
  }

  // The vehicle read a control.
  void Note(int context, int alias) {
    if (!Known(context, alias)) return;
    Read& read = At(context, alias);
    read.since_poll = true;
    read.left_ms.store(kRememberedMs, std::memory_order_relaxed);
  }

  // A controller poll at `play_ms` of the game's clock (timing::FrameTime). Time without play (a menu, the pause)
  // doesn't count, so a key pressed right after it still goes to the vehicle.
  void Poll(int64_t play_ms, bool in_play) {
    const int64_t gone_ms = in_play ? std::max<int64_t>(play_ms - polled_ms_, 0) : 0;
    polled_ms_ = play_ms;
    if (!in_play) return;
    for (Read& read : reads_) {
      const int64_t left_ms = read.left_ms.load(std::memory_order_relaxed);
      const int64_t at_least_ms = read.since_poll ? 1 : 0;
      read.left_ms.store(std::max(left_ms - gone_ms, at_least_ms), std::memory_order_relaxed);
      read.since_poll = false;
    }
  }

  // No vehicle is driven any more (a level load): it has to read again first.
  void Forget() {
    for (Read& read : reads_) {
      read.since_poll = false;
      read.left_ms.store(0, std::memory_order_relaxed);
    }
  }

  bool Reading(int context, int alias) const {
    return Known(context, alias) && At(context, alias).left_ms.load(std::memory_order_relaxed) > 0;
  }

  // The controls of `context` in use (bit = alias id).
  uint32_t Mask(int context) const {
    uint32_t mask = 0;
    for (int alias = 0; alias < kAliases; ++alias)
      if (Reading(context, alias)) mask |= 1u << alias;
    return mask;
  }

 private:
  // One control's last read.
  struct Read {
    std::atomic<int64_t> left_ms{0};  // play time it still counts for
    bool since_poll = false;          // it came after the last poll
  };

  static size_t Index(int context, int alias) { return size_t(context) * kAliases + size_t(alias); }
  Read& At(int context, int alias) { return reads_[Index(context, alias)]; }
  const Read& At(int context, int alias) const { return reads_[Index(context, alias)]; }

  std::array<Read, size_t(kContexts) * kAliases> reads_{};
  int64_t polled_ms_ = 0;  // the game's clock at the last poll
};

}  // namespace cod3::binds
