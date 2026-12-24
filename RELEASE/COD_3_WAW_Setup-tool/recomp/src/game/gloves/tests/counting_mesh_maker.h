// A stand-in for the renderer's shapes in the tests: it draws nothing, it hands out numbers and remembers what it was
// given, and it can be told to have no room.
#pragma once

#include <cstdint>
#include <map>
#include <vector>

#include "game/gloves/mesh_maker.h"

namespace cod3::gloves::tests {

class CountingMeshMaker : public MeshMaker {
 public:
  uint32_t most_meshes = 1000;            // what the tests set: how many it holds
  uint32_t frame_corners_left = 1000000;  // and how many corners this frame still has room for

  struct Made {
    std::vector<DrawnCorner> corners;
    std::vector<uint16_t> triangles;
  };

  uint32_t Make(std::span<const DrawnCorner> corners, std::span<const uint16_t> triangles) override {
    if (live_.size() >= most_meshes) return 0;
    live_[next_] = {{corners.begin(), corners.end()}, {triangles.begin(), triangles.end()}};
    return next_++;
  }
  void Free(uint32_t mesh) override { wrong_frees_ += live_.erase(mesh) == 0; }
  uint32_t FrameCorners(std::span<const DrawnCorner> corners) override {
    if (corners.size() > frame_corners_left) return 0;
    frame_corners_left -= uint32_t(corners.size());
    this_frame_.emplace_back(corners.begin(), corners.end());
    return uint32_t(this_frame_.size());
  }

  void NextFrame() { this_frame_.clear(); }
  void ForgetAll() { live_.clear(); }   // the renderer forgot everything (a new level)

  const std::map<uint32_t, Made>& live() const { return live_; }
  const std::vector<DrawnCorner>& CornersOf(uint32_t number) const { return this_frame_.at(number - 1); }
  uint32_t wrong_frees() const { return wrong_frees_; }   // a number that was not live given back

 private:
  std::map<uint32_t, Made> live_;
  std::vector<std::vector<DrawnCorner>> this_frame_;
  uint32_t next_ = 1, wrong_frees_ = 0;
};

}  // namespace cod3::gloves::tests
