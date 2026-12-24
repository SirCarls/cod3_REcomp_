// The graphics device (see gpu_device.h): choosing or borrowing it, its queue, and its end.
#include "gpu_device.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../ngl_vk_functions.h"
#include "../vulkan_check.h"

namespace {

VkResult GpuDevice::make_instance(const char *const *extensions, uint32_t extension_count)
{
    VkApplicationInfo application = { VK_STRUCTURE_TYPE_APPLICATION_INFO };
    VkInstanceCreateInfo info = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO };
    VkResult result;

    application.pApplicationName = "ngl_vk";
    application.pEngineName = "ngl_vk";
    application.apiVersion = VK_API_VERSION_1_0;
    info.pApplicationInfo = &application;
    info.enabledExtensionCount = extension_count;
    info.ppEnabledExtensionNames = extensions;
    loss_probe_->add_to_instance(&info, &application);
    result = vkCreateInstance(&info, NULL, &instance_);
    if (result != VK_SUCCESS)
        instance_ = VK_NULL_HANDLE;
    return result;
}

bool GpuDevice::has_extension(VkPhysicalDevice gpu, const char *name)
{
    uint32_t count = 0;
    VkExtensionProperties *extensions = NULL;
    VkResult result = VK_ERROR_INITIALIZATION_FAILED;
    bool found = false;

    if (!gpu || !name)
        return false;
    // Asked again when the list grew between the count and the list (VK_INCOMPLETE).
    for (int attempt = 0; attempt < 3; attempt++) {
        free(extensions);
        extensions = NULL;
        result = vkEnumerateDeviceExtensionProperties(gpu, NULL, &count, NULL);
        if (result != VK_SUCCESS || !count)
            return false;
        extensions = (VkExtensionProperties *)calloc(count, sizeof(*extensions));
        if (!extensions)
            return false;
        result = vkEnumerateDeviceExtensionProperties(gpu, NULL, &count, extensions);
        if (result != VK_INCOMPLETE)
            break;
    }
    if (result == VK_SUCCESS || result == VK_INCOMPLETE)
        for (uint32_t i = 0; i < count && !found; i++)
            found = strcmp(extensions[i].extensionName, name) == 0;
    free(extensions);
    return found;
}

int GpuDevice::preference_of(VkPhysicalDeviceType type)
{
    return type == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 3 : type == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 2 : 1;
}

int GpuDevice::choose_gpu(VkSurfaceKHR surface)
{
    VkPhysicalDevice gpus[16];
    uint32_t count = 16;
    int best = -1;
    VkResult result = vkEnumeratePhysicalDevices(instance_, &count, gpus);

    if (result != VK_SUCCESS && result != VK_INCOMPLETE) {
        fprintf(stderr, "[ngl_vk] vkEnumeratePhysicalDevices failed (%d)\n", (int)result);
        return -1;
    }
    for (uint32_t i = 0; i < count; i++) {
        VkPhysicalDeviceProperties properties;
        VkQueueFamilyProperties families[16];
        uint32_t family_count = 16, family;

        vkGetPhysicalDeviceProperties(gpus[i], &properties);
        vkGetPhysicalDeviceQueueFamilyProperties(gpus[i], &family_count, families);
        for (family = 0; family < family_count; family++) {
            VkBool32 shows = VK_TRUE;

            if (surface && vkGetPhysicalDeviceSurfaceSupportKHR(gpus[i], family, surface, &shows) != VK_SUCCESS)
                shows = VK_FALSE;
            if ((families[family].queueFlags & VK_QUEUE_GRAPHICS_BIT) && shows)
                break;
        }
        if (family == family_count || (surface && !has_extension(gpus[i], VK_KHR_SWAPCHAIN_EXTENSION_NAME)))
            continue;
        if (preference_of(properties.deviceType) > best) {
            best = preference_of(properties.deviceType);
            physical_device_ = gpus[i];
            queue_family_ = family;
            snprintf(name_, sizeof name_, "%s", properties.deviceName);
        }
    }
    return best < 0 ? 1 : 0;
}

int GpuDevice::make_device(const Features &asked, bool shows_in_a_window, StartupLog &startup_log)
{
    static const char *const swapchain_extension[] = { VK_KHR_SWAPCHAIN_EXTENSION_NAME };
    VkDeviceQueueCreateInfo queue_info = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO };
    VkDeviceCreateInfo info = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO };
    VkPhysicalDeviceFeatures gpu_has = {}, turned_on = {};
    const float priority = 1.0f;

    queue_info.queueFamilyIndex = queue_family_;
    queue_info.queueCount = 1;
    queue_info.pQueuePriorities = &priority;
    info.queueCreateInfoCount = 1;
    info.pQueueCreateInfos = &queue_info;
    if (shows_in_a_window) {
        info.enabledExtensionCount = 1;
        info.ppEnabledExtensionNames = swapchain_extension;
    }

    // Only what was asked for and the GPU has is turned on; with nothing to turn on the device is made without a
    // list of features, as it was before the renderer used any.
    if (asked.anisotropy || asked.exact_counts || asked.block_textures || asked.fragment_stores)
        vkGetPhysicalDeviceFeatures(physical_device_, &gpu_has);
    features_.anisotropy = asked.anisotropy && gpu_has.samplerAnisotropy;
    features_.exact_counts = asked.exact_counts && gpu_has.occlusionQueryPrecise;
    features_.block_textures = asked.block_textures && gpu_has.textureCompressionBC &&
                               can_sample_blocks(VK_FORMAT_BC7_UNORM_BLOCK);
    features_.fragment_stores = asked.fragment_stores && gpu_has.fragmentStoresAndAtomics;
    turned_on.samplerAnisotropy = features_.anisotropy;
    turned_on.occlusionQueryPrecise = features_.exact_counts;
    turned_on.textureCompressionBC = features_.block_textures;
    turned_on.fragmentStoresAndAtomics = features_.fragment_stores;
    if (features_.anisotropy || features_.exact_counts || features_.block_textures || features_.fragment_stores)
        info.pEnabledFeatures = &turned_on;
    if (features_.fragment_stores)
        enabled_features_.fragmentStoresAndAtomics = VK_TRUE;

    loss_probe_->add_to_device(instance_, physical_device_, &info);
    CHECK(vkCreateDevice(physical_device_, &info, NULL, &device_));
    // [rexglue-native thread2] 2026-12-01 vkstart
    startup_log.step("the device made; its functions, queue and commands");
    if (ngl_vk_load_device(device_)) {      // [rexglue-native] 2026-11-09: its functions, from its driver
        if (vkDestroyDevice)
            vkDestroyDevice(device_, NULL);
        device_ = VK_NULL_HANDLE;
        return -1;
    }
    vkGetDeviceQueue(device_, queue_family_, 0, &queue_);
    loss_probe_->device_made(device_, info);
    return 0;
}

void GpuDevice::borrow(VkInstance instance, VkPhysicalDevice gpu, VkDevice device, uint32_t queue_family,
                       uint32_t queue_index, const QueueOwner &owner, const Features &features)
{
    VkPhysicalDeviceProperties properties;

    is_borrowed_ = true;
    instance_ = instance;
    physical_device_ = gpu;
    device_ = device;
    queue_family_ = queue_family;
    queue_owner_ = owner;
    features_ = features;
    features_.block_textures = features.block_textures && can_sample_blocks(VK_FORMAT_BC7_UNORM_BLOCK);
    vkGetDeviceQueue(device_, queue_family, queue_index, &queue_);
    vkGetPhysicalDeviceProperties(physical_device_, &properties);
    snprintf(name_, sizeof name_, "%s", properties.deviceName);
}

void GpuDevice::destroy_device()
{
    if (!is_borrowed_)
        vkDestroyDevice(device_, NULL);
    device_ = VK_NULL_HANDLE;
}

void GpuDevice::destroy_instance()
{
    // [rexglue-native] 2026-11-09: (vkDestroyInstance isn't there when the instance's functions couldn't be found:
    // the instance is then left)
    if (instance_ && !is_borrowed_ && vkDestroyInstance)
        vkDestroyInstance(instance_, NULL);
    *this = GpuDevice(*loss_probe_);
}

VkResult GpuDevice::submit(const VkSubmitInfo &batch, VkFence fence)
{
    VkQueue queue = queue_;
    VkResult result;

    if (queue_owner_.lock)
        queue = (VkQueue)queue_owner_.lock(queue_owner_.user);
    result = vkQueueSubmit(queue, 1, &batch, fence);
    if (queue_owner_.unlock)
        queue_owner_.unlock(queue_owner_.user);
    report_if_lost(result, "a submit");
    return result;
}

void GpuDevice::report_if_lost(VkResult result, const char *where) const
{
    if (result == VK_ERROR_DEVICE_LOST)
        loss_probe_->report_loss(where, device_, queue_);
}

void GpuDevice::wait_until_idle()
{
    if (!is_borrowed_) {
        vkDeviceWaitIdle(device_);
        return;
    }
    // Only the shared queue, where all of the renderer's work goes: waiting for the whole device would need every
    // one of its queues held.
    vkQueueWaitIdle((VkQueue)queue_owner_.lock(queue_owner_.user));
    queue_owner_.unlock(queue_owner_.user);
}

}  // namespace
