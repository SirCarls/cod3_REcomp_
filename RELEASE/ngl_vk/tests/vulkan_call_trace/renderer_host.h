// What a game brings along when it starts the renderer: a device of its own, a window. Shared by the programs that
// exercise the renderer without a game (every_start.cpp, made_up_game.cpp).
#pragma once

#include <dlfcn.h>

#include <cstdint>
#include <cstdio>

#include <vulkan/vulkan.h>

#include "ngl_vk.h"

const uint32_t WIDTH = 320, HEIGHT = 240;       // the game's picture

// The system's Vulkan loader, opened by the name the renderer opens it by (so both get the tracing one).
class Loader {
public:
    Loader()
    {
        void *library = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);

        get_function_ = library ? (PFN_vkGetInstanceProcAddr)dlsym(library, "vkGetInstanceProcAddr") : nullptr;
    }
    template <typename Function> Function function(VkInstance instance, const char *name) const
    {
        return get_function_ ? (Function)get_function_(instance, name) : nullptr;
    }

private:
    PFN_vkGetInstanceProcAddr get_function_ = nullptr;
};

// The device a game makes for itself, as Call of Duty 3's does, with an image the finished frame is put in.
class GameDevice {
public:
    explicit GameDevice(const Loader &loader) : loader_(loader) {}

    bool make()
    {
        VkInstanceCreateInfo instance_info = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO };
        VkDeviceCreateInfo device_info = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO };
        VkDeviceQueueCreateInfo queue_info = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO };
        VkPhysicalDeviceFeatures features = {};
        const float priority = 1.0f;
        uint32_t gpus = 1;

        const auto create_instance = loader_.function<PFN_vkCreateInstance>(VK_NULL_HANDLE, "vkCreateInstance");
        if (!create_instance || create_instance(&instance_info, nullptr, &instance_) != VK_SUCCESS)
            return false;
        call<PFN_vkEnumeratePhysicalDevices>("vkEnumeratePhysicalDevices")(instance_, &gpus, &gpu_);
        if (!gpu_)
            return false;
        features.samplerAnisotropy = features.occlusionQueryPrecise = VK_TRUE;
        features.textureCompressionBC = features.fragmentStoresAndAtomics = VK_TRUE;
        queue_info.queueCount = 1;                      // (a software driver's only queue family can do everything)
        queue_info.pQueuePriorities = &priority;
        device_info.queueCreateInfoCount = 1;
        device_info.pQueueCreateInfos = &queue_info;
        device_info.pEnabledFeatures = &features;
        return call<PFN_vkCreateDevice>("vkCreateDevice")(gpu_, &device_info, nullptr, &device_) == VK_SUCCESS &&
               make_image();
    }
    int start_renderer()
    {
        return ngl_vk_init_on_device(WIDTH, HEIGHT, instance_, gpu_, device_, 0, 0, lock_queue, unlock_queue, this);
    }
    // The finished frame into the game's image, through a color table of 256 words when there is one.
    bool show_frame(const uint32_t *table = nullptr) const
    {
        return ngl_vk_output((uint64_t)image_, (uint64_t)view_, FORMAT, WIDTH, HEIGHT,
                             VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                             VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT, table) == 0;
    }
    int times_locked() const { return times_locked_; }

private:
    static const VkFormat FORMAT = VK_FORMAT_R8G8B8A8_UNORM;

    template <typename Function> Function call(const char *name) const
    {
        return loader_.function<Function>(instance_, name);
    }
    bool make_image()
    {
        VkImageCreateInfo image_info = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
        VkImageViewCreateInfo view_info = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
        VkMemoryAllocateInfo memory_info = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
        VkMemoryRequirements needs;

        image_info.imageType = VK_IMAGE_TYPE_2D;
        image_info.format = FORMAT;
        image_info.extent = { WIDTH, HEIGHT, 1 };
        image_info.mipLevels = image_info.arrayLayers = 1;
        image_info.samples = VK_SAMPLE_COUNT_1_BIT;
        image_info.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        if (call<PFN_vkCreateImage>("vkCreateImage")(device_, &image_info, nullptr, &image_) != VK_SUCCESS)
            return false;
        call<PFN_vkGetImageMemoryRequirements>("vkGetImageMemoryRequirements")(device_, image_, &needs);
        memory_info.allocationSize = needs.size;
        while (!(needs.memoryTypeBits >> memory_info.memoryTypeIndex & 1))
            memory_info.memoryTypeIndex++;
        if (call<PFN_vkAllocateMemory>("vkAllocateMemory")(device_, &memory_info, nullptr, &memory_) != VK_SUCCESS ||
            call<PFN_vkBindImageMemory>("vkBindImageMemory")(device_, image_, memory_, 0) != VK_SUCCESS)
            return false;
        view_info.image = image_;
        view_info.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view_info.format = FORMAT;
        view_info.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
        return call<PFN_vkCreateImageView>("vkCreateImageView")(device_, &view_info, nullptr, &view_) == VK_SUCCESS;
    }
    // The renderer asks for the game's queue around each use of it.
    static void *lock_queue(void *game_device)
    {
        GameDevice *self = (GameDevice *)game_device;

        self->times_locked_++;
        if (!self->queue_)
            self->call<PFN_vkGetDeviceQueue>("vkGetDeviceQueue")(self->device_, 0, 0, &self->queue_);
        return self->queue_;
    }
    static void unlock_queue(void *) {}

    const Loader &loader_;
    VkInstance instance_ = VK_NULL_HANDLE;
    VkPhysicalDevice gpu_ = VK_NULL_HANDLE;
    VkDevice device_ = VK_NULL_HANDLE;
    VkQueue queue_ = VK_NULL_HANDLE;
    VkImage image_ = VK_NULL_HANDLE;
    VkDeviceMemory memory_ = VK_NULL_HANDLE;
    VkImageView view_ = VK_NULL_HANDLE;
    int times_locked_ = 0;
};

// A window nobody sees: VK_EXT_headless_surface's.
inline int make_hidden_surface(void *instance, void *surface, void *loader)
{
    const auto create = ((const Loader *)loader)->function<PFN_vkCreateHeadlessSurfaceEXT>(
        (VkInstance)instance, "vkCreateHeadlessSurfaceEXT");
    VkHeadlessSurfaceCreateInfoEXT info = { VK_STRUCTURE_TYPE_HEADLESS_SURFACE_CREATE_INFO_EXT };

    return create && create((VkInstance)instance, &info, nullptr, (VkSurfaceKHR *)surface) == VK_SUCCESS ? 0 : -1;
}

inline int make_no_surface(void *, void *, void *) { return -1; }

// A hash of the drawn frame, which must not change either.
inline void say_frame(int frame)
{
    uint32_t width = 0, height = 0;
    const uint8_t *pixels = ngl_vk_target_pixels(&width, &height);
    uint64_t hash = 0xCBF29CE484222325ull;

    for (size_t i = 0; pixels && i < (size_t)width * height * 4; i++)
        hash = (hash ^ pixels[i]) * 0x100000001B3ull;
    printf("frame %d: %u x %u, %016llx\n", frame, width, height, (unsigned long long)hash);
}
