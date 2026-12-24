// Corners that a game hands over for one frame only: a skinned mesh's, moved by its bones (ngl_vk_frame_corners).
//
// side214: the corners' buffer has room for two frames of them after the meshes' own. The frame being built writes one
// half while the GPU may still draw the last frame from the other, so nothing has to wait.
#pragma once

#include <stdint.h>

#include "geometry_buffers.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

class FrameCorners {
public:
    constexpr explicit FrameCorners(GeometryBuffers &geometry) : geometry_(geometry) {}

    // The number a draw takes them by (its `corners`, from 1); 0 when this frame's half is full.
    uint32_t add(const float *corners, uint32_t count);
    // The frame's meshes are drawn: its room is free for the next frame's.
    void meshes_drawn() { used_ = 0; }
    // The GPU has a frame that reads this half, if anything went into it: the next frame takes the other one.
    void frame_submitted();
    // At ngl_vk_shutdown.
    void forget_this_start() { half_ = used_ = 0; half_is_read_ = false; }

private:
    GeometryBuffers &geometry_;
    uint32_t half_ = 0;             // the one this frame writes: 0 or 1
    uint32_t used_ = 0;             // the corners in it
    bool half_is_read_ = false;     // this frame wrote some
};

}  // namespace
