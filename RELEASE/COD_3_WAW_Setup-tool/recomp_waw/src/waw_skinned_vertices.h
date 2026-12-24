// waw - World at War's native renderer: the vertices of people and guns as they were when the game drew them.
//
// The game moves the corners of a skinned model itself, into a cache that it fills again and again. The console's GPU
// reads them soon after the draw. Our renderer draws the whole picture at the frame's end, and with two or more players
// the game has by then filled much of the cache with other models' corners. So a draw takes its vertices along.

#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "waw_native_textures.h"

namespace waw::native {

// One skinned draw's own copy of its vertices.
class SkinnedVertices {
 public:
  // Copies the vertices that `used` names from the GPU's memory, `stride` bytes each; vertex 0 lies at `vertices`.
  // Copies nothing when they don't lie in that memory.
  void Copy(const uint8_t* base, uint32_t vertices, uint32_t stride, const std::vector<uint32_t>& used) {
    bytes_.clear();
    if (used.empty()) return;
    const auto [lowest, highest] = std::minmax_element(used.begin(), used.end());
    first_ = *lowest;
    stride_ = stride;
    const size_t start = size_t{vertices} + size_t{first_} * stride, size = (size_t{*highest} - first_ + 1) * stride;
    if (start > UINT32_MAX || PhysicalRoom(start) < size) return;
    const uint8_t* source = GpuPointer(base, static_cast<uint32_t>(start));
    bytes_.assign(source, source + size);
  }

  bool Copied() const { return !bytes_.empty(); }

  // The big-endian word `offset` bytes into a vertex that was copied.
  uint32_t Word(uint32_t vertex, uint32_t offset) const {
    const uint8_t* p = bytes_.data() + size_t{vertex - first_} * stride_ + offset;
    return uint32_t{p[0]} << 24 | uint32_t{p[1]} << 16 | uint32_t{p[2]} << 8 | p[3];
  }

 private:
  std::vector<uint8_t> bytes_;
  uint32_t first_ = 0, stride_ = 0;
};

}  // namespace waw::native
