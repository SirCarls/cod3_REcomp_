#include "growing_buffer.h"

namespace {

bool GrowingBuffer::make_room(VkDeviceSize bytes)
{
    if (bytes <= size_)
        return true;

    VkDeviceSize size = size_ ? size_ : LEAST_BYTES;

    while (size < bytes)
        size *= 2;
    destroy();
    if (gpu_.make_host_buffer(size, usage_, &buffer_)) {
        destroy();
        return false;
    }
    size_ = size;
    return true;
}

void GrowingBuffer::destroy()
{
    gpu_.destroy(&buffer_);
    size_ = 0;
}

}  // namespace
