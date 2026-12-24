// A buffer that the CPU fills anew for each frame and the GPU reads, as large as a frame has needed so far.
#pragma once

#include "../vulkan_types.h"
#include "gpu_buffer.h"
#include "gpu_device.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

class GrowingBuffer {
public:
    constexpr GrowingBuffer(GpuDevice &gpu, VkBufferUsageFlags usage) : gpu_(gpu), usage_(usage) {}

    // Room for this many bytes; what was in it is lost when it has to grow. No frame may be using it. false: there is
    // no such room, and none at all is left.
    bool make_room(VkDeviceSize bytes);
    void destroy();

    const VkBuffer &handle() const { return buffer_.handle; }
    void *bytes() const { return buffer_.mapped; }

private:
    static constexpr VkDeviceSize LEAST_BYTES = 4096;

    GpuDevice &gpu_;
    VkBufferUsageFlags usage_;
    GpuBuffer buffer_;
    VkDeviceSize size_ = 0;
};

}  // namespace
