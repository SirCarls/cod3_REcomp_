// A buffer the CPU writes and the GPU copies from, for one copy: it is freed when this object ends, so the copy must
// have been waited for by then.
#pragma once

#include <stdint.h>

#include "../device/gpu_buffer.h"
#include "../device/gpu_device.h"
#include "../vulkan_types.h"
#include "texture_pixels.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

class StagingBuffer {
public:
    explicit StagingBuffer(const GpuDevice &gpu) : gpu_(gpu) {}
    ~StagingBuffer() { gpu_.destroy(&buffer_); }
    StagingBuffer(const StagingBuffer &) = delete;
    StagingBuffer &operator=(const StagingBuffer &) = delete;

    // Makes the buffer with these pixels in it; false when there is no memory for it.
    bool fill(const TexturePixels &pixels);

    VkBuffer handle() const { return buffer_.handle; }

private:
    const GpuDevice &gpu_;
    GpuBuffer buffer_;
};

}  // namespace
