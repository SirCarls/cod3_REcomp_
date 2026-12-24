// A window that behaves as a real one does while it is resized, minimized or moved to another display: each time the
// renderer asks, its surface answers something else (the formats, sizes, number and uses of its pictures and the ways it
// can show them), and a picture that is asked for or shown may meet "the size has changed" or "the window is gone".
//
// VULKAN_TRACE_WINDOW=N gives the start number of these answers; without it the driver's own answers stand.
#pragma once

#include <vulkan/vulkan.h>

#include <cstdint>
#include <cstdlib>

#include "random_numbers.h"

class MadeUpWindow {
public:
    MadeUpWindow() : asked_for_(getenv("VULKAN_TRACE_WINDOW") != nullptr), random_(start_number()) {}

    // Whether a graphics card can show in the window.
    VkResult support(PFN_vkGetPhysicalDeviceSurfaceSupportKHR real, VkPhysicalDevice gpu, uint32_t queue_family,
                     VkSurfaceKHR surface, VkBool32 *can_show)
    {
        const VkResult result = real(gpu, queue_family, surface, can_show);

        if (happens(10))
            *can_show = VK_FALSE;
        return result;
    }

    VkResult capabilities(PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR real, VkPhysicalDevice gpu,
                          VkSurfaceKHR surface, VkSurfaceCapabilitiesKHR *can)
    {
        const VkResult result = real(gpu, surface, can);

        if (asked_for_ && result == VK_SUCCESS) {
            change_size(can);
            change_pictures(can);
        }
        return result;
    }

    VkResult formats(PFN_vkGetPhysicalDeviceSurfaceFormatsKHR real, VkPhysicalDevice gpu, VkSurfaceKHR surface,
                     uint32_t *count, VkSurfaceFormatKHR *formats)
    {
        // (the last one can't be copied into)
        static const VkFormat OTHERS[] = { VK_FORMAT_UNDEFINED, VK_FORMAT_B8G8R8A8_SRGB, VK_FORMAT_R5G6B5_UNORM_PACK16,
                                           VK_FORMAT_R16G16B16A16_SFLOAT, VK_FORMAT_A2B10G10R10_UNORM_PACK32 };
        static const VkFormat NEVER_COPIED_INTO = VK_FORMAT_E5B9G9R9_UFLOAT_PACK32;

        if (!asked_for_ || !formats)
            return real(gpu, surface, count, formats);
        if (happens(2)) {
            *count = 0;
            return VK_SUCCESS;
        }
        *count = 1;
        formats[0] = { happens(2) ? NEVER_COPIED_INTO : random_.one_of(OTHERS), VK_COLOR_SPACE_SRGB_NONLINEAR_KHR };
        if (happens(50))
            formats[(*count)++] = { VK_FORMAT_R8G8B8A8_UNORM, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR };
        return VK_SUCCESS;
    }

    VkResult present_modes(PFN_vkGetPhysicalDeviceSurfacePresentModesKHR real, VkPhysicalDevice gpu,
                           VkSurfaceKHR surface, uint32_t *count, VkPresentModeKHR *modes)
    {
        if (!asked_for_ || !modes)
            return real(gpu, surface, count, modes);
        if (happens(5))
            return VK_ERROR_SURFACE_LOST_KHR;
        *count = 0;
        modes[(*count)++] = VK_PRESENT_MODE_FIFO_KHR;
        if (happens(50))
            modes[(*count)++] = VK_PRESENT_MODE_IMMEDIATE_KHR;
        if (happens(50))
            modes[(*count)++] = VK_PRESENT_MODE_MAILBOX_KHR;
        return VK_SUCCESS;
    }

    VkResult acquire(PFN_vkAcquireNextImageKHR real, VkDevice device, VkSwapchainKHR swapchain, uint64_t at_most_ns,
                     VkSemaphore free, VkFence fence, uint32_t *index)
    {
        if (happens(10))
            return VK_ERROR_OUT_OF_DATE_KHR;
        if (happens(1))
            return VK_ERROR_SURFACE_LOST_KHR;

        const VkResult result = real(device, swapchain, at_most_ns, free, fence, index);

        return result == VK_SUCCESS && happens(10) ? VK_SUBOPTIMAL_KHR : result;
    }

    VkResult present(PFN_vkQueuePresentKHR real, VkQueue queue, const VkPresentInfoKHR *info)
    {
        const VkResult result = real(queue, info);

        if (happens(10))
            return VK_ERROR_OUT_OF_DATE_KHR;
        if (happens(10))
            return VK_SUBOPTIMAL_KHR;
        return happens(2) ? VK_ERROR_SURFACE_LOST_KHR : result;
    }

private:
    static uint64_t start_number()
    {
        const char *const asked = getenv("VULKAN_TRACE_WINDOW");

        return asked ? strtoull(asked, nullptr, 10) : 0;
    }

    bool happens(uint32_t percent) { return asked_for_ && random_.chance(percent); }

    void change_size(VkSurfaceCapabilitiesKHR *can)
    {
        const VkExtent2D ANY = { 0xFFFFFFFFu, 0xFFFFFFFFu };        // (the surface takes the swapchain's size)

        if (happens(10)) {
            can->currentExtent = { 0, 0 };                          // minimized
        } else if (happens(40)) {
            can->currentExtent = { 200 + random_.below(900), 150 + random_.below(700) };
        } else {
            can->currentExtent = ANY;
            if (happens(30)) {
                can->minImageExtent = { 500, 400 };
                can->maxImageExtent = { 600, 450 };
            }
        }
    }

    void change_pictures(VkSurfaceCapabilitiesKHR *can)
    {
        static const VkCompositeAlphaFlagsKHR SEEN_THROUGH[] = { VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR,
                                                                 VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR,
                                                                 VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR };

        can->minImageCount = 1 + random_.below(10);
        can->maxImageCount = happens(50) ? can->minImageCount : 0;  // (0: no limit)
        if (happens(20))
            can->supportedUsageFlags &= ~(VkImageUsageFlags)VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
        if (happens(20))
            can->supportedUsageFlags &= ~(VkImageUsageFlags)VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        if (happens(2))
            can->supportedUsageFlags &= ~(VkImageUsageFlags)VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        if (happens(30))
            can->supportedCompositeAlpha = random_.one_of(SEEN_THROUGH);
        if (happens(20)) {
            can->supportedTransforms = VK_SURFACE_TRANSFORM_ROTATE_180_BIT_KHR;
            can->currentTransform = VK_SURFACE_TRANSFORM_ROTATE_180_BIT_KHR;
        }
    }

    bool asked_for_;
    RandomNumbers random_;
};
