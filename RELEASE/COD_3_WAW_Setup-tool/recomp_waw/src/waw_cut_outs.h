// waw - World at War's native renderer: a frame's closed shapes that the sea stays out of (the boxes in the landing
// craft), handed to the renderer (ngl_vk/cut_outs.h).
#pragma once

#include <cstdint>
#include <vector>

#include "ngl_vk.h"

namespace waw::native {

// Hands a frame's shapes that the sea stays out of to the renderer.
class CutOuts {
 public:
  // The frame's shapes, each already in its view's part of the picture. A level without any never calls the renderer.
  void Show(const std::vector<ngl_vk_mesh_draw>& shapes) {
    if (shapes.empty() && !shown_before_) return;
    ngl_vk_set_cut_outs(shapes.data(), static_cast<uint32_t>(shapes.size()));
    shown_before_ = !shapes.empty();
  }

 private:
  bool shown_before_ = false;  // the renderer has some from the last frame
};

}  // namespace waw::native
