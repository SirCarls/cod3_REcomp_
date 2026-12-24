#include "depth_direction.h"

namespace {

const VkSpecializationInfo *DepthDirection::shader_constants() const
{
    static const int32_t on = 1;
    static const VkSpecializationMapEntry entry = { SHADER_CONSTANT_ID, 0, sizeof on };
    static const VkSpecializationInfo reversed = { 1, &entry, sizeof on, &on };

    return reversed_ ? &reversed : nullptr;
}

}  // namespace
