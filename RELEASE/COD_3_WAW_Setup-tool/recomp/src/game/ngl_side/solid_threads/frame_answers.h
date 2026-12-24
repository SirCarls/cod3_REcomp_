// The answers a drawing thread has already been given while it makes one frame's solids.
//
// Four split-screen views ask for the same textures, meshes and shader facts thousands of times a frame. The first
// time a thread asks, the shared cache answers behind its lock. From then on the thread looks here, without a lock.
// Outside a run of solids nothing is kept, so every other caller works as before.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

namespace cod3::ngl_side {

// Tells this thread's FrameAnswers which making of the solids it works on. Answers from another making are never
// taken: each one has its own number.
class SolidRunScope {
 public:
  explicit SolidRunScope(uint64_t making) : before_(Current()) { Current() = making; }
  ~SolidRunScope() { Current() = before_; }
  SolidRunScope(const SolidRunScope&) = delete;
  SolidRunScope& operator=(const SolidRunScope&) = delete;

  static uint64_t NewMaking() {
    static std::atomic<uint64_t> makings{0};
    return makings.fetch_add(1, std::memory_order_relaxed) + 1;
  }
  static uint64_t Now() { return Current(); }  // 0: this thread makes no solids at the moment

 private:
  static uint64_t& Current() {
    static thread_local uint64_t making = 0;
    return making;
  }
  const uint64_t before_;
};

// A small table from keys to answers, for one thread. A place whose number is not the present making's counts as
// empty, so a new frame needs no clearing, and the room is reused from frame to frame.
template <typename Key, typename Value>
class FrameAnswers {
 public:
  const Value* Find(Key key) const {
    const uint64_t making = SolidRunScope::Now();
    if (!making || places_.empty()) return nullptr;
    for (size_t at = FirstPlace(key); places_[at].making == making; at = NextPlace(at)) {
      if (places_[at].key == key) return &places_[at].value;
    }
    return nullptr;
  }

  void Keep(Key key, Value value) {
    const uint64_t making = SolidRunScope::Now();
    if (!making) return;
    if (making != counted_making_) {
      counted_making_ = making;
      count_ = 0;
    }
    if (2 * (count_ + 1) > places_.size()) Grow();
    size_t at = FirstPlace(key);
    while (places_[at].making == making && !(places_[at].key == key)) at = NextPlace(at);
    if (places_[at].making != making) ++count_;
    places_[at] = Place{making, key, std::move(value)};
  }

 private:
  static constexpr size_t kFirstRoom = 256;  // a power of two, as every later size
  struct Place {
    uint64_t making = 0;
    Key key{};
    Value value{};
  };

  size_t FirstPlace(Key key) const {
    const uint64_t mixed = static_cast<uint64_t>(std::hash<Key>{}(key)) * 0x9E3779B97F4A7C15ull;
    return static_cast<size_t>(mixed >> 32) & (places_.size() - 1);
  }
  size_t NextPlace(size_t at) const { return (at + 1) & (places_.size() - 1); }

  void Grow() {
    std::vector<Place> before(places_.empty() ? kFirstRoom : 2 * places_.size());
    before.swap(places_);
    for (Place& place : before) {
      if (place.making != counted_making_) continue;
      size_t at = FirstPlace(place.key);
      while (places_[at].making == counted_making_) at = NextPlace(at);
      places_[at] = std::move(place);
    }
  }

  std::vector<Place> places_;
  size_t count_ = 0;  // the present making's answers
  uint64_t counted_making_ = 0;
};

}  // namespace cod3::ngl_side
