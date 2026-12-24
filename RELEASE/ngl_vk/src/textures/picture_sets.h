// Descriptor sets that each hand a shader one picture, together with the sampler it is read through.
//
// Every texture has one, and so has every picture that one of the renderer's passes reads (the tint's copy of the
// target, the blurred pictures and so on). They all have the same layout. A pool holds a fixed number of them and never
// takes one back.
#pragma once

#include <stdint.h>

#include "../device/gpu_device.h"
#include "../vulkan_types.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

// The layout of a descriptor set that hands a shader one picture; PictureSets makes its sets with it.
class PictureSetLayout {
public:
    constexpr explicit PictureSetLayout(GpuDevice &gpu) : gpu_(gpu) {}

    int make();     // 0, or -1 (said on stderr)
    void destroy();

    const VkDescriptorSetLayout &handle() const { return layout_; }

private:
    GpuDevice &gpu_;
    VkDescriptorSetLayout layout_ = VK_NULL_HANDLE;
};

class PictureSets {
public:
    constexpr PictureSets(GpuDevice &gpu, PictureSetLayout &layout) : gpu_(gpu), layout_(layout) {}

    // The pool, with room for this many sets.
    VkResult make(uint32_t most_sets);
    bool is_made() const { return pool_ != VK_NULL_HANDLE; }
    // The pool and every set from it.
    void destroy();

    // One more set, not pointing at anything yet; VK_NULL_HANDLE when it can't be had.
    VkResult allocate(VkDescriptorSet *set) const { return allocate(1, &layout_.handle(), set); }
    // As many as the array holds, or none of them.
    template <uint32_t COUNT>
    VkResult allocate_all(VkDescriptorSet (&sets)[COUNT]) const
    {
        VkDescriptorSetLayout layouts[COUNT];

        for (VkDescriptorSetLayout &layout : layouts)
            layout = layout_.handle();
        return allocate(COUNT, layouts, sets);
    }

    // The set gives the shaders this picture, read through this sampler. No frame may be using the set.
    void point(VkDescriptorSet set, VkSampler sampler, VkImageView view) const;

private:
    VkResult allocate(uint32_t count, const VkDescriptorSetLayout *layouts, VkDescriptorSet *sets) const;

    GpuDevice &gpu_;
    PictureSetLayout &layout_;
    VkDescriptorPool pool_ = VK_NULL_HANDLE;
};

}  // namespace
