// The answers all threads share while they make one frame's solids.
//
// Six threads that each ask the renderer's caches for the same textures and meshes stand in line at its one lock, and
// a thread that has to wait there is put to sleep and woken again, which costs more than the answer. So the first
// thread to be given an answer puts it here, and the others take it from here. The table is cut into drawers with a
// lock each: two threads meet at a drawer only when they want nearly the same thing at the same moment.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>

#include "frame_answers.h"

namespace cod3::ngl_side {

// One table for all threads. Its answers last as long as those of FrameAnswers: one making of the solids.
template <typename Key, typename Value>
class SharedAnswers {
 public:
  std::optional<Value> Find(Key key) {
    Drawer& drawer = DrawerOf(key);
    const std::lock_guard<std::mutex> lock(drawer.mutex);
    const Value* known = drawer.answers.Find(key);
    return known ? std::optional<Value>(*known) : std::nullopt;
  }
  void Keep(Key key, const Value& value) {
    Drawer& drawer = DrawerOf(key);
    const std::lock_guard<std::mutex> lock(drawer.mutex);
    drawer.answers.Keep(key, value);
  }

 private:
  static constexpr size_t kDrawers = 32;
  static constexpr size_t kCacheLine = 64;  // each drawer on its own, or their locks would slow each other down
  struct alignas(kCacheLine) Drawer {
    std::mutex mutex;
    FrameAnswers<Key, Value> answers;
  };
  Drawer& DrawerOf(Key key) {
    const uint64_t mixed = static_cast<uint64_t>(std::hash<Key>{}(key)) * 0x9E3779B97F4A7C15ull;
    return drawers_[static_cast<size_t>(mixed >> 59)];  // the top five bits: 0 to 31
  }
  std::array<Drawer, kDrawers> drawers_;
};

// The answers to one question (Question is a name for it, each question has tables of its own): first this thread's,
// without a lock, then those of the other threads. Outside a making of solids nothing is found and nothing kept.
template <typename Question, typename Key, typename Value>
class SolidAnswers {
 public:
  static const Value* Find(Key key) {
    if (!SolidRunScope::Now()) return nullptr;
    if (const Value* known = Own().Find(key)) return known;
    const std::optional<Value> shared = Shared().Find(key);
    if (!shared) return nullptr;
    Own().Keep(key, *shared);
    return Own().Find(key);
  }
  static void Keep(Key key, const Value& value) {
    if (!SolidRunScope::Now()) return;
    Shared().Keep(key, value);
    Own().Keep(key, value);
  }

 private:
  static FrameAnswers<Key, Value>& Own() {
    static thread_local FrameAnswers<Key, Value> answers;
    return answers;
  }
  static SharedAnswers<Key, Value>& Shared() {
    static SharedAnswers<Key, Value>* const answers = new SharedAnswers<Key, Value>;  // the helpers never end
    return *answers;
  }
};

}  // namespace cod3::ngl_side
