#include "picture_sets.h"

#include "../ngl_vk_functions.h"
#include "../vulkan_check.h"

namespace {

int PictureSetLayout::make()
{
    VkDescriptorSetLayoutBinding picture = {};
    VkDescriptorSetLayoutCreateInfo info = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };

    picture.binding = 0;
    picture.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    picture.descriptorCount = 1;
    // (the grass reads two of its pictures in its vertex shader)
    picture.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    info.bindingCount = 1;
    info.pBindings = &picture;
    CHECK(vkCreateDescriptorSetLayout(gpu_.device(), &info, nullptr, &layout_));
    return 0;
}

void PictureSetLayout::destroy()
{
    vkDestroyDescriptorSetLayout(gpu_.device(), layout_, nullptr);
    layout_ = VK_NULL_HANDLE;
}

VkResult PictureSets::make(uint32_t most_sets)
{
    const VkDescriptorPoolSize pictures = { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, most_sets };
    VkDescriptorPoolCreateInfo info = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };

    info.maxSets = most_sets;
    info.poolSizeCount = 1;
    info.pPoolSizes = &pictures;
    const VkResult result = vkCreateDescriptorPool(gpu_.device(), &info, nullptr, &pool_);

    if (result != VK_SUCCESS)
        pool_ = VK_NULL_HANDLE;
    return result;
}

void PictureSets::destroy()
{
    vkDestroyDescriptorPool(gpu_.device(), pool_, nullptr);
    pool_ = VK_NULL_HANDLE;
}

VkResult PictureSets::allocate(uint32_t count, const VkDescriptorSetLayout *layouts, VkDescriptorSet *sets) const
{
    VkDescriptorSetAllocateInfo info = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };

    info.descriptorPool = pool_;
    info.descriptorSetCount = count;
    info.pSetLayouts = layouts;
    const VkResult result = vkAllocateDescriptorSets(gpu_.device(), &info, sets);

    for (uint32_t i = 0; i < count && result != VK_SUCCESS; i++)
        sets[i] = VK_NULL_HANDLE;
    return result;
}

void PictureSets::point(VkDescriptorSet set, VkSampler sampler, VkImageView view) const
{
    gpu_.point_image(set, 0, sampler, view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
}

}  // namespace
