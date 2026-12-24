// A copy of the picture as it is when only the opaque scene has been drawn, for what shows that scene through itself
// while it is drawn over it (water).
#pragma once

#include "../device/frame_commands.h"
#include "../device/gpu_device.h"
#include "../device/gpu_image.h"
#include "../vulkan_types.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

class SceneCopy {
public:
    constexpr SceneCopy(GpuDevice &gpu, FrameCommands &commands) : gpu_(gpu), commands_(commands) {}

    // Made for a picture of this size, or made again when the size is another. No frame may be using it. false: it
    // can't be made (said on stderr).
    bool fit(VkExtent2D size);
    void destroy();

    // Records the copy, between two render passes: the picture is a color attachment before it and after it. After it
    // the fragment shaders can read view().
    void record(VkImage picture) const;

    VkImageView view() const { return image_.view; }

private:
    GpuDevice &gpu_;
    FrameCommands &commands_;
    GpuImage image_;
    VkExtent2D size_ = {};
};

}  // namespace
