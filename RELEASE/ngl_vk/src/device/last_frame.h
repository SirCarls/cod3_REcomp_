// The frame the GPU may still be drawing.
//
// One frame is on its way at a time (frame_commands.h), so the CPU can already build the next one. Whoever writes
// memory that this frame may be reading, or records into the command buffer, finishes it first.
#pragma once

#include "../probes/depth_probe.h"
#include "../probes/pixel_probe.h"
#include "frame_commands.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

class LastFrame {
public:
    constexpr LastFrame(FrameCommands &commands, DepthProbe &depth_probe, PixelProbe &pixel_probe)
        : commands_(commands), depth_probe_(depth_probe), pixel_probe_(pixel_probe) {}

    // Waits until the GPU has done it, then lets the probes take what it wrote for them. Nothing when there is none.
    void finish();

private:
    FrameCommands &commands_;
    DepthProbe &depth_probe_;
    PixelProbe &pixel_probe_;
};

}  // namespace
