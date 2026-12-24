#include "swapchain.h"

#include <stdio.h>

#include "../ngl_vk_functions.h"
#include "../picture_formats.h"
#include "../vulkan_check.h"

namespace {

// ----- What the game says about its window

// [acct2-fh] 2026-11-14 (ngl_vk.h): a new present mode while the game runs
void Swapchain::set_present_mode(int present_mode)
{
    if (present_mode < IN_STEP_WITH_THE_DISPLAY || present_mode > THE_MOMENT_IT_IS_DONE)
        present_mode = IN_STEP_WITH_THE_DISPLAY;
    if (present_mode != window_.present_mode)
        stale_ = true;
    window_.present_mode = present_mode;
}

void Swapchain::resized(VkExtent2D size)
{
    if (!same_size(size, window_.size))
        stale_ = true;
    window_.size = size;
}

void Swapchain::make_again_at_the_next_frame()
{
    if (swapchain_)
        stale_ = true;
}

// ----- The start

void Swapchain::make_surface()
{
    if (window_.make_surface(gpu_.instance(), &surface_, window_.user) || !surface_) {
        fprintf(stderr, "[ngl_vk] the window gave no surface: drawing offscreen\n");
        surface_ = VK_NULL_HANDLE;
    }
}

// 8-bit color without sRGB conversion (the picture's colors go out as they are, as the host's copy has them), else
// the first format there is.
int Swapchain::choose_format(VkSurfaceFormatKHR *chosen) const
{
    VkSurfaceFormatKHR formats[64];
    uint32_t count = 64;
    const VkResult result = vkGetPhysicalDeviceSurfaceFormatsKHR(gpu_.physical_device(), surface_, &count, formats);

    if ((result != VK_SUCCESS && result != VK_INCOMPLETE) || !count) {
        fprintf(stderr, "[ngl_vk] the window's surface has no formats (%d)\n", (int)result);
        return -1;
    }
    *chosen = formats[0];
    for (uint32_t i = 0; i < count; i++) {
        if ((formats[i].format == VK_FORMAT_B8G8R8A8_UNORM || formats[i].format == VK_FORMAT_R8G8B8A8_UNORM) &&
            formats[i].colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
            *chosen = formats[i];
            break;
        }
    }
    if (chosen->format == VK_FORMAT_UNDEFINED)      // any format: the surface takes what is asked
        chosen->format = VK_FORMAT_B8G8R8A8_UNORM;
    return 0;
}

// Whether the frame's picture can be blitted into pictures of this format.
bool Swapchain::can_be_copied_into(VkFormat format) const
{
    VkFormatProperties from, into;

    vkGetPhysicalDeviceFormatProperties(gpu_.physical_device(), TARGET_FORMAT, &from);
    vkGetPhysicalDeviceFormatProperties(gpu_.physical_device(), format, &into);
    if ((from.optimalTilingFeatures & VK_FORMAT_FEATURE_BLIT_SRC_BIT) &&
        (into.optimalTilingFeatures & VK_FORMAT_FEATURE_BLIT_DST_BIT))
        return true;
    fprintf(stderr, "[ngl_vk] the target can't be blitted into the window's format %d\n", (int)format);
    return false;
}

VkPresentModeKHR Swapchain::choose_present_mode() const
{
    VkPresentModeKHR modes[16];
    uint32_t count = 16;
    const VkResult result =
        vkGetPhysicalDeviceSurfacePresentModesKHR(gpu_.physical_device(), surface_, &count, modes);
    bool has_mailbox = false, has_immediate = false;

    if (result != VK_SUCCESS && result != VK_INCOMPLETE)
        count = 0;
    for (uint32_t i = 0; i < count; i++) {
        has_mailbox = has_mailbox || modes[i] == VK_PRESENT_MODE_MAILBOX_KHR;
        has_immediate = has_immediate || modes[i] == VK_PRESENT_MODE_IMMEDIATE_KHR;
    }
    // side221 (acct2-bro-game's find): without MAILBOX (X11 on NVIDIA offers FIFO, IMMEDIATE and FIFO_RELAXED), the
    // picture is shown at once (it may tear) rather than held to the display's refresh, which capped every window
    if (window_.present_mode == NEWEST_AT_EACH_REFRESH && has_mailbox)
        return VK_PRESENT_MODE_MAILBOX_KHR;
    if (window_.present_mode == NEWEST_AT_EACH_REFRESH && has_immediate)
        return VK_PRESENT_MODE_IMMEDIATE_KHR;
    // [acct2-fh] 2026-11-14 (Big Red One and Call of Duty 3 never ask for this one)
    if (window_.present_mode == THE_MOMENT_IT_IS_DONE && has_immediate)
        return VK_PRESENT_MODE_IMMEDIATE_KHR;
    if (window_.present_mode == THE_MOMENT_IT_IS_DONE && has_mailbox)
        return VK_PRESENT_MODE_MAILBOX_KHR;
    return VK_PRESENT_MODE_FIFO_KHR;                // every surface has it
}

VkExtent2D Swapchain::choose_size(const VkSurfaceCapabilitiesKHR &can) const
{
    VkExtent2D size = can.currentExtent;

    if (can.currentExtent.width == 0xFFFFFFFFu) {   // the surface takes its size from the swapchain
        size = window_.size;
        if (size.width < can.minImageExtent.width)
            size.width = can.minImageExtent.width;
        if (size.width > can.maxImageExtent.width)
            size.width = can.maxImageExtent.width;
        if (size.height < can.minImageExtent.height)
            size.height = can.minImageExtent.height;
        if (size.height > can.maxImageExtent.height)
            size.height = can.maxImageExtent.height;
    }
    return size;
}

VkImageUsageFlags Swapchain::choose_usage(const VkSurfaceCapabilitiesKHR &can)
{
    // copied into, and drawn into by the window overlay (Vulkan requires every surface to support that; if one
    // doesn't, there is no overlay)
    VkImageUsageFlags usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    const bool can_be_drawn_into = can.supportedUsageFlags & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;

    overlay_.expect_pictures(can_be_drawn_into);
    if (can_be_drawn_into)
        usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    // [rexglue-native thread2] 2026-12-01 winfit round 3: and copied out of, only while the read-back is on
    if (readback_.expect_pictures(can.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT))
        usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    return usage;
}

int Swapchain::make()
{
    const VkSwapchainKHR old = swapchain_;
    VkSurfaceCapabilitiesKHR can;
    VkSurfaceFormatKHR format;
    VkSwapchainCreateInfoKHR info = { VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR };
    const VkSemaphoreCreateInfo semaphore_info = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };

    stale_ = false;
    if (!vkCreateSwapchainKHR)      // [rexglue-native] 2026-11-09: (there when the device was made with the extension)
        return -1;
    CHECK(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(gpu_.physical_device(), surface_, &can));
    if (choose_format(&format))
        return -1;
    info.presentMode = choose_present_mode();
    if (!(can.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT)) {
        fprintf(stderr, "[ngl_vk] the window's images can't be copied into\n");
        return -1;
    }
    if (!can_be_copied_into(format.format))
        return -1;
    info.imageExtent = choose_size(can);
    if (!info.imageExtent.width || !info.imageExtent.height || !window_.size.width || !window_.size.height) {
        destroy();                                  // minimized: nothing to show until it is back
        return 0;
    }

    info.surface = surface_;
    info.minImageCount = can.minImageCount + 1;
    if (can.maxImageCount && info.minImageCount > can.maxImageCount)
        info.minImageCount = can.maxImageCount;
    if (info.minImageCount > WindowPictures::MOST)
        info.minImageCount = WindowPictures::MOST;
    info.imageFormat = format.format;
    info.imageColorSpace = format.colorSpace;
    info.imageArrayLayers = 1;
    info.imageUsage = choose_usage(can);
    info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    info.preTransform = (can.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR)
                            ? VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR : can.currentTransform;
    info.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    if (!(can.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR)) {
        uint32_t first = 1;                         // the first one there is

        while (first && !(can.supportedCompositeAlpha & first))
            first <<= 1;
        info.compositeAlpha = (VkCompositeAlphaFlagBitsKHR)first;
    }
    info.clipped = VK_TRUE;
    info.oldSwapchain = old;

    // [rexglue-native thread2] 2026-12-01 vkstart (no time limit)
    startup_log_.step("the swapchain: the device's idle wait");
    vkDeviceWaitIdle(gpu_.device());
    overlay_.forget_pictures();
    startup_log_.step("the swapchain: vkCreateSwapchainKHR");
    CHECK(vkCreateSwapchainKHR(gpu_.device(), &info, nullptr, &swapchain_));
    startup_log_.step("the swapchain made; its images");
    if (old)
        vkDestroySwapchainKHR(gpu_.device(), old, nullptr);
    pictures_.format = info.imageFormat;
    pictures_.size = info.imageExtent;
    pictures_.count = WindowPictures::MOST;

    const VkResult result = vkGetSwapchainImagesKHR(gpu_.device(), swapchain_, &pictures_.count, pictures_.images);

    if (result != VK_SUCCESS && result != VK_INCOMPLETE) {      // (more than MOST: the first ones serve)
        fprintf(stderr, "[ngl_vk] vkGetSwapchainImagesKHR failed (%d)\n", (int)result);
        return -1;
    }
    if (!free_)
        CHECK(vkCreateSemaphore(gpu_.device(), &semaphore_info, nullptr, &free_));
    for (uint32_t i = 0; i < pictures_.count; i++)
        if (!drawn_[i])
            CHECK(vkCreateSemaphore(gpu_.device(), &semaphore_info, nullptr, &drawn_[i]));
    fprintf(stderr, "[ngl_vk] showing in the window: %u x %u, %u images, format %d, %s\n", pictures_.size.width,
            pictures_.size.height, pictures_.count, (int)pictures_.format,
            info.presentMode == VK_PRESENT_MODE_MAILBOX_KHR     ? "mailbox"
            : info.presentMode == VK_PRESENT_MODE_IMMEDIATE_KHR ? "immediate (may tear)"
                                                                : "in step with the display");
    return 0;
}

// ----- The end

void Swapchain::destroy()
{
    vkDeviceWaitIdle(gpu_.device());
    overlay_.forget_pictures();
    for (VkSemaphore &drawn : drawn_) {
        vkDestroySemaphore(gpu_.device(), drawn, nullptr);
        drawn = VK_NULL_HANDLE;
    }
    vkDestroySemaphore(gpu_.device(), free_, nullptr);
    free_ = VK_NULL_HANDLE;
    if (swapchain_)
        vkDestroySwapchainKHR(gpu_.device(), swapchain_, nullptr);
    swapchain_ = VK_NULL_HANDLE;
    pictures_.count = 0;
}

void Swapchain::destroy_surface()
{
    // [rexglue-native] 2026-11-09: (the function isn't there when the instance's couldn't be found: the surface is
    // then left)
    if (surface_ && vkDestroySurfaceKHR)
        vkDestroySurfaceKHR(gpu_.instance(), surface_, nullptr);
    surface_ = VK_NULL_HANDLE;
}

void Swapchain::give_up_the_window()
{
    destroy();
    destroy_surface();
}

// ----- A frame

bool Swapchain::acquire(uint32_t *index)
{
    if (!surface_)
        return false;
    if ((stale_ || !swapchain_) && make()) {
        fprintf(stderr, "[ngl_vk] the window's swapchain couldn't be made again: drawing offscreen\n");
        give_up_the_window();
        return false;
    }
    if (!swapchain_)
        return false;

    const VkResult result = vkAcquireNextImageKHR(gpu_.device(), swapchain_, GpuDevice::LONGEST_WAIT_NS, free_,
                                                  VK_NULL_HANDLE, index);

    if (result == VK_SUBOPTIMAL_KHR) {
        stale_ = true;                              // shown this time, made again for the next
    } else if (result == VK_ERROR_OUT_OF_DATE_KHR) {
        stale_ = true;
        return false;
    } else if (result != VK_SUCCESS) {
        fprintf(stderr, "[ngl_vk] vkAcquireNextImageKHR failed (%d): drawing offscreen\n", (int)result);
        give_up_the_window();
        return false;
    }
    return *index < pictures_.count;
}

void Swapchain::present(uint32_t index)
{
    VkPresentInfoKHR info = { VK_STRUCTURE_TYPE_PRESENT_INFO_KHR };

    info.waitSemaphoreCount = 1;
    info.pWaitSemaphores = &drawn_[index];
    info.swapchainCount = 1;
    info.pSwapchains = &swapchain_;
    info.pImageIndices = &index;
    const VkResult result = vkQueuePresentKHR(gpu_.queue(), &info);

    if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR)
        stale_ = true;
    else if (result != VK_SUCCESS)
        fprintf(stderr, "[ngl_vk] vkQueuePresentKHR failed (%d)\n", (int)result);
}

}  // namespace
