// waw - World at War's native renderer: the corners of the sea's moving tiles, as they were when the game drew them.
//
// The game works out the sea near the player on its own clock and writes each step's corners into one buffer that it
// goes around in. The console's GPU reads them soon after the draw; our renderer draws the whole picture at the
// frame's end. So a tile takes its corners along, both steps of them (SkinnedVertices does the same for people).

#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <utility>
#include <vector>

#include "waw_native_textures.h"

extern "C" {
#include "ngl_vk.h"
}

namespace waw::native {

// Where in the GPU's memory a tile's draw has its corners and indices.
struct SeaTilePlace {
  uint32_t older_corners = 0, newer_corners = 0;  // stream 0 and stream 1, kCornerBytes a corner each
  uint32_t corner_count = 0;
  uint32_t indices = 0, index_count = 0;          // 16 bits each
};

// A frame's tiles, in the arrays that ngl_vk_set_sea_water takes.
class SeaTiles {
 public:
  static constexpr uint32_t kCornerBytes = 16;  // of each stream

  void Clear() {
    corners_.clear();
    indices_.clear();
    index_runs_.clear();
  }

  // Copies a tile, and says in `draw` where in the arrays it is. false: it doesn't lie in the GPU's memory, or its
  // indices name corners that it doesn't have; nothing is kept of it then.
  bool Add(const uint8_t* base, const SeaTilePlace& place, ngl_vk_sea_water_draw& draw) {
    const size_t bytes = size_t{place.corner_count} * kCornerBytes;
    if (bytes == 0 || PhysicalRoom(place.older_corners) < bytes || PhysicalRoom(place.newer_corners) < bytes)
      return false;
    const IndexRun& run = IndicesOf(base, place);
    if (run.count == 0 || run.highest >= place.corner_count) return false;
    draw.kind = NGL_VK_SEA_TILE;
    draw.first_corner = static_cast<uint32_t>(corners_.size());
    draw.first_index = run.first;
    draw.index_count = run.count;
    const uint8_t* older = GpuPointer(base, place.older_corners);
    const uint8_t* newer = GpuPointer(base, place.newer_corners);
    corners_.reserve(corners_.size() + place.corner_count);
    for (uint32_t i = 0; i < place.corner_count; ++i)
      corners_.push_back(CornerFrom(older + size_t{i} * kCornerBytes, newer + size_t{i} * kCornerBytes));
    return true;
  }

  const std::vector<ngl_vk_sea_tile_corner>& corners() const { return corners_; }
  const std::vector<uint16_t>& indices() const { return indices_; }

 private:
  // The tiles share two index buffers, a fine one and a coarse one for those farther off: each is copied once a frame.
  struct IndexRun {
    uint32_t first = 0, count = 0;
    uint32_t highest = 0;  // the highest corner that it names
  };

  const IndexRun& IndicesOf(const uint8_t* base, const SeaTilePlace& place) {
    const auto [found, is_new] = index_runs_.try_emplace(std::pair{place.indices, place.index_count});
    IndexRun& run = found->second;
    if (!is_new || PhysicalRoom(place.indices) < size_t{place.index_count} * 2) return run;
    run.first = static_cast<uint32_t>(indices_.size());
    run.count = place.index_count;
    for (uint32_t i = 0; i < place.index_count; ++i) {
      const uint32_t corner = GpuU16(base, place.indices + 2u * i);
      run.highest = std::max(run.highest, corner);
      indices_.push_back(static_cast<uint16_t>(corner));
    }
    return run;
  }

  // Four bytes as the console's GPU hands them to the shader: the word's lowest byte, its last in memory, is x.
  static void CopyBytes(const uint8_t* word, uint8_t out[4]) {
    for (int k = 0; k < 4; ++k) out[k] = word[3 - k];
  }

  static ngl_vk_sea_tile_corner CornerFrom(const uint8_t* older, const uint8_t* newer) {
    ngl_vk_sea_tile_corner corner;
    CopyBytes(older, corner.older_place);
    CopyBytes(older + 4, corner.older_slopes);
    for (int k = 0; k < 4; ++k) corner.color[k] = older[8 + (k + 1) % 4];  // alpha, red, green, blue in memory
    CopyBytes(older + 12, corner.cell);
    CopyBytes(newer, corner.newer_place);
    CopyBytes(newer + 4, corner.newer_slopes);
    return corner;
  }

  std::vector<ngl_vk_sea_tile_corner> corners_;
  std::vector<uint16_t> indices_;
  std::map<std::pair<uint32_t, uint32_t>, IndexRun> index_runs_;  // by address and count
};

}  // namespace waw::native
