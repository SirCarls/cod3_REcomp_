#include "frame_corners.h"

namespace {

uint32_t FrameCorners::add(const float *corners, uint32_t count)
{
    const uint32_t first = GeometryBuffers::MESH_CORNERS + half_ * GeometryBuffers::FRAME_CORNERS + used_;

    if (!geometry_.are_made() || !corners || !count || count > GeometryBuffers::FRAME_CORNERS - used_ ||
        !geometry_.write_corners(first, corners, count))
        return 0;
    used_ += count;
    half_is_read_ = true;
    return first + 1;
}

void FrameCorners::frame_submitted()
{
    if (half_is_read_)
        half_ ^= 1;
    half_is_read_ = false;
}

}  // namespace
