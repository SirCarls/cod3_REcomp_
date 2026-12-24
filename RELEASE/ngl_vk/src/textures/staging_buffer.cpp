#include "staging_buffer.h"

namespace {

bool StagingBuffer::fill(const TexturePixels &pixels)
{
    if (gpu_.make_host_buffer(pixels.bytes(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT, &buffer_))
        return false;
    pixels.copy_to(static_cast<uint8_t *>(buffer_.mapped));
    return true;
}

}  // namespace
