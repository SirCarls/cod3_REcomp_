// The renderer and the caches of its textures, cubes and meshes serve one thread at a time.
//
// A thread that calls the renderer, or reads or fills one of those caches, holds a RendererTurn while it does. A
// thread that already holds one may take another: making a texture can call back into the caches.
#pragma once

#include <mutex>

namespace cod3::ngl_side {

class RendererTurn {
 public:
  RendererTurn() : lock_(TheMutex()) {}

 private:
  static std::recursive_mutex& TheMutex() {
    static std::recursive_mutex mutex;
    return mutex;
  }
  std::lock_guard<std::recursive_mutex> lock_;
};

}  // namespace cod3::ngl_side
