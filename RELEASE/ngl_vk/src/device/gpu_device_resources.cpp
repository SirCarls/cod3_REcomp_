// The graphics device's buffers, images and shader modules (see gpu_device.h).
#include "gpu_device.h"

#include <stdio.h>

#include "../ngl_vk_functions.h"
#include "../picture_formats.h"
#include "../vulkan_check.h"

namespace {

int GpuDevice::find_memory(uint32_t type_bits, VkMemoryPropertyFlags wanted, uint32_t *index) const
{
    VkPhysicalDeviceMemoryProperties properties;

    vkGetPhysicalDeviceMemoryProperties(physical_device_, &properties);
    for (uint32_t i = 0; i < properties.memoryTypeCount; i++) {
        if ((type_bits & (1u << i)) && (properties.memoryTypes[i].propertyFlags & wanted) == wanted) {
            *index = i;
            return 0;
        }
    }
    return -1;
}

int GpuDevice::make_mapped_buffer(VkDeviceSize size, VkBufferUsageFlags usage, bool host_reads_it,
                                  GpuBuffer *buffer) const
{
    const VkMemoryPropertyFlags visible = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    VkBufferCreateInfo info = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
    VkMemoryAllocateInfo allocation = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
    VkMemoryRequirements needs;

    info.size = size;
    info.usage = usage;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    CHECK(vkCreateBuffer(device_, &info, NULL, &buffer->handle));
    vkGetBufferMemoryRequirements(device_, buffer->handle, &needs);
    allocation.allocationSize = needs.size;
    if ((!host_reads_it || find_memory(needs.memoryTypeBits, visible | VK_MEMORY_PROPERTY_HOST_CACHED_BIT,
                                       &allocation.memoryTypeIndex)) &&
        find_memory(needs.memoryTypeBits, visible, &allocation.memoryTypeIndex)) {
        fprintf(stderr, "[ngl_vk] no host-visible memory for a buffer\n");
        return -1;
    }
    CHECK(vkAllocateMemory(device_, &allocation, NULL, &buffer->memory));
    CHECK(vkBindBufferMemory(device_, buffer->handle, buffer->memory, 0));
    CHECK(vkMapMemory(device_, buffer->memory, 0, size, 0, &buffer->mapped));
    return 0;
}

int GpuDevice::make_host_buffer(VkDeviceSize size, VkBufferUsageFlags usage, GpuBuffer *buffer) const
{
    return make_mapped_buffer(size, usage, false, buffer);
}

int GpuDevice::make_host_buffer_to_read(VkDeviceSize size, VkBufferUsageFlags usage, GpuBuffer *buffer) const
{
    return make_mapped_buffer(size, usage, true, buffer);
}

int GpuDevice::make_device_buffer(VkDeviceSize size, VkBufferUsageFlags usage, GpuBuffer *buffer) const
{
    VkBufferCreateInfo info = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
    VkMemoryAllocateInfo allocation = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
    VkMemoryRequirements needs;

    info.size = size;
    info.usage = usage | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    CHECK(vkCreateBuffer(device_, &info, NULL, &buffer->handle));
    vkGetBufferMemoryRequirements(device_, buffer->handle, &needs);
    allocation.allocationSize = needs.size;
    if (find_memory(needs.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, &allocation.memoryTypeIndex) ||
        vkAllocateMemory(device_, &allocation, NULL, &buffer->memory) != VK_SUCCESS) {
        vkDestroyBuffer(device_, buffer->handle, NULL);
        *buffer = {};
        return -1;
    }
    CHECK(vkBindBufferMemory(device_, buffer->handle, buffer->memory, 0));
    return 0;
}

int GpuDevice::make_shaped_image(ImageShape shape, uint32_t width, uint32_t height, uint32_t levels, VkFormat format,
                                 VkImageUsageFlags usage, GpuImage *image) const
{
    const bool cube = shape == ImageShape::cube;
    const uint32_t layers = cube ? 6u : 1u;
    VkImageCreateInfo info = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
    VkImageViewCreateInfo view_info = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
    VkMemoryAllocateInfo allocation = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
    VkMemoryRequirements needs;

    info.flags = cube ? VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT : 0;
    info.imageType = VK_IMAGE_TYPE_2D;
    info.format = format;
    info.extent.width = width;
    info.extent.height = height;
    info.extent.depth = 1;
    info.mipLevels = levels;
    info.arrayLayers = layers;
    info.samples = VK_SAMPLE_COUNT_1_BIT;
    info.tiling = VK_IMAGE_TILING_OPTIMAL;
    info.usage = usage;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    CHECK(vkCreateImage(device_, &info, NULL, &image->handle));

    vkGetImageMemoryRequirements(device_, image->handle, &needs);
    allocation.allocationSize = needs.size;
    if (find_memory(needs.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, &allocation.memoryTypeIndex) &&
        find_memory(needs.memoryTypeBits, 0, &allocation.memoryTypeIndex)) {
        fprintf(stderr, "[ngl_vk] no memory for a %ux%u image\n", width, height);
        return -1;
    }
    CHECK(vkAllocateMemory(device_, &allocation, NULL, &image->memory));
    CHECK(vkBindImageMemory(device_, image->handle, image->memory, 0));

    view_info.image = image->handle;
    view_info.viewType = cube ? VK_IMAGE_VIEW_TYPE_CUBE : VK_IMAGE_VIEW_TYPE_2D;
    view_info.format = format;
    view_info.subresourceRange.aspectMask = format == DEPTH_FORMAT ? VK_IMAGE_ASPECT_DEPTH_BIT
                                                                   : VK_IMAGE_ASPECT_COLOR_BIT;
    view_info.subresourceRange.levelCount = levels;
    view_info.subresourceRange.layerCount = layers;
    CHECK(vkCreateImageView(device_, &view_info, NULL, &image->view));
    return 0;
}

int GpuDevice::make_image(uint32_t width, uint32_t height, uint32_t levels, VkFormat format, VkImageUsageFlags usage,
                          GpuImage *image) const
{
    return make_shaped_image(ImageShape::flat, width, height, levels, format, usage, image);
}

int GpuDevice::make_cube(uint32_t size, uint32_t levels, VkFormat format, VkImageUsageFlags usage,
                         GpuImage *image) const
{
    return make_shaped_image(ImageShape::cube, size, size, levels, format, usage, image);
}

void GpuDevice::destroy(GpuBuffer *buffer) const
{
    if (buffer->mapped)
        vkUnmapMemory(device_, buffer->memory);
    vkDestroyBuffer(device_, buffer->handle, NULL);
    vkFreeMemory(device_, buffer->memory, NULL);
    *buffer = {};
}

void GpuDevice::destroy(GpuImage *image) const
{
    vkDestroyImageView(device_, image->view, NULL);
    vkDestroyImage(device_, image->handle, NULL);
    vkFreeMemory(device_, image->memory, NULL);
    *image = {};
}

int GpuDevice::make_host_buffer(VkDeviceSize size, VkBufferUsageFlags usage, VkBuffer *buffer,
                                VkDeviceMemory *memory, void **mapped) const
{
    GpuBuffer whole = { *buffer, *memory, *mapped };
    const int result = make_host_buffer(size, usage, &whole);

    *buffer = whole.handle;
    *memory = whole.memory;
    *mapped = whole.mapped;
    return result;
}

int GpuDevice::make_host_buffer_to_read(VkDeviceSize size, VkBufferUsageFlags usage, VkBuffer *buffer,
                                        VkDeviceMemory *memory, void **mapped) const
{
    GpuBuffer whole = { *buffer, *memory, *mapped };
    const int result = make_host_buffer_to_read(size, usage, &whole);

    *buffer = whole.handle;
    *memory = whole.memory;
    *mapped = whole.mapped;
    return result;
}

int GpuDevice::make_image(uint32_t width, uint32_t height, uint32_t levels, VkFormat format, VkImageUsageFlags usage,
                          VkImage *image, VkDeviceMemory *memory, VkImageView *view) const
{
    GpuImage whole = { *image, *memory, *view };
    const int result = make_image(width, height, levels, format, usage, &whole);

    *image = whole.handle;
    *memory = whole.memory;
    *view = whole.view;
    return result;
}

int GpuDevice::make_shader(const uint32_t *code, size_t bytes, VkShaderModule *module) const
{
    VkShaderModuleCreateInfo info = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO };

    info.codeSize = bytes;
    info.pCode = code;
    CHECK(vkCreateShaderModule(device_, &info, NULL, module));
    return 0;
}

VkResult GpuDevice::make_color_pass(VkFormat format, VkAttachmentLoadOp old_contents,
                                    VkRenderPass *render_pass) const
{
    VkAttachmentDescription attachment = {};
    const VkAttachmentReference color = { 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
    VkSubpassDescription subpass = {};
    VkRenderPassCreateInfo info = { VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO };

    attachment.format = format;
    attachment.samples = VK_SAMPLE_COUNT_1_BIT;
    attachment.loadOp = old_contents;
    attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachment.initialLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    attachment.finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &color;
    info.attachmentCount = 1;
    info.pAttachments = &attachment;
    info.subpassCount = 1;
    info.pSubpasses = &subpass;
    return vkCreateRenderPass(device_, &info, nullptr, render_pass);
}

VkResult GpuDevice::make_framebuffer(VkRenderPass render_pass, VkImageView view, VkExtent2D size,
                                     VkFramebuffer *framebuffer) const
{
    VkFramebufferCreateInfo info = { VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO };

    info.renderPass = render_pass;
    info.attachmentCount = 1;
    info.pAttachments = &view;
    info.width = size.width;
    info.height = size.height;
    info.layers = 1;
    return vkCreateFramebuffer(device_, &info, nullptr, framebuffer);
}

void GpuDevice::point_image(VkDescriptorSet set, uint32_t binding, VkSampler sampler, VkImageView view,
                            VkImageLayout layout) const
{
    VkDescriptorImageInfo image_info = {};
    VkWriteDescriptorSet write = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };

    if (!set || !view)
        return;
    image_info.sampler = sampler;
    image_info.imageView = view;
    image_info.imageLayout = layout;
    write.dstSet = set;
    write.dstBinding = binding;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.pImageInfo = &image_info;
    vkUpdateDescriptorSets(device_, 1, &write, 0, NULL);
}

float GpuDevice::highest_anisotropy() const
{
    VkPhysicalDeviceProperties properties;

    vkGetPhysicalDeviceProperties(physical_device_, &properties);
    return properties.limits.maxSamplerAnisotropy;
}

bool GpuDevice::can_sample_blocks(VkFormat format) const
{
    VkFormatFeatureFlags wanted =
        VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
    VkPhysicalDeviceProperties gpu;
    VkFormatProperties properties;

    vkGetPhysicalDeviceProperties(physical_device_, &gpu);
    if (gpu.apiVersion >= VK_MAKE_VERSION(1, 1, 0))
        wanted |= VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
    vkGetPhysicalDeviceFormatProperties(physical_device_, format, &properties);
    return (properties.optimalTilingFeatures & wanted) == wanted;
}

}  // namespace
