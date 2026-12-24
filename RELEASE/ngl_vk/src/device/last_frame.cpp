#include "last_frame.h"

namespace {

void LastFrame::finish()
{
    if (!commands_.wait_for_frame())
        return;
    depth_probe_.frame_finished();
    pixel_probe_.frame_finished();
}

}  // namespace
