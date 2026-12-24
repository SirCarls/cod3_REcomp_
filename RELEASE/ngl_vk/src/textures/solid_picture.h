// A picture of a single texel, all one color: what a shader reads where a draw has no picture of its own.
#pragma once

#include "../device/frame_commands.h"
#include "../device/gpu_device.h"
#include "../device/gpu_image.h"
#include "../vulkan_types.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

class SolidPicture {
public:
    enum class Shape { flat, cube };

    constexpr SolidPicture(GpuDevice &gpu, FrameCommands &commands) : gpu_(gpu), commands_(commands) {}

    // Made, filled and waited for. read_in: the shader stages that will read it. The last frame must be finished (this
    // records into its command buffer). false: it can't be made; destroy() frees what there is of it.
    bool make(Shape shape, const VkClearColorValue &color, VkPipelineStageFlags read_in);
    void destroy() { gpu_.destroy(&image_); }

    VkImageView view() const { return image_.view; }    // VK_NULL_HANDLE: not made

private:
    GpuDevice &gpu_;
    FrameCommands &commands_;
    GpuImage image_;
};

}  // namespace
