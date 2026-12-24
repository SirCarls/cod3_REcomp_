// The window the finished frames are shown in: its surface and its swapchain, whose pictures are shown in turn.
//
// No other class touches either of them. The others see the window as pictures() and are handed one of those to work
// on, so that another way of showing a frame (a window that another program owns, docs/SEAMLESS-SWAP.md) can be a class
// with the same functions: the pictures' size, format and layout_to_show, acquire(), present() and resized().
//
// A frame that is shown acquires a picture before it is recorded, waits with its copy into it for picture_is_free(),
// signals picture_is_drawn() when the copy is done, and presents it. When the window can't be used the renderer says
// so on stderr and draws offscreen.
#pragma once

#include <stdint.h>

#include "../device/gpu_device.h"
#include "../device/startup_log.h"
#include "../vulkan_types.h"
#include "ngl_vk.h"
#include "window_overlay.h"
#include "window_pictures.h"
#include "window_readback.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

class Swapchain {
public:
    // How frames reach the screen (ngl_vk_set_window's present_mode).
    enum PresentMode {
        IN_STEP_WITH_THE_DISPLAY = 0,   // as the consoles did
        NEWEST_AT_EACH_REFRESH = 1,     // without waiting for it; where the GPU can't, the moment it is done
        THE_MOMENT_IT_IS_DONE = 2,      // it may tear; where the GPU can't, the newest at each refresh
    };

    // What ngl_vk_set_window was given: a setting, which stays across ngl_vk_shutdown.
    struct Window {
        const char *const *extensions = nullptr;        // the instance extensions its window system needs
        uint32_t extension_count = 0;
        ngl_vk_surface_maker make_surface = nullptr;    // nullptr: there is no window
        void *user = nullptr;                           // handed to make_surface
        VkExtent2D size = {};                           // 0 x 0 while it is minimized
        int present_mode = IN_STEP_WITH_THE_DISPLAY;
    };

    constexpr Swapchain(GpuDevice &gpu, StartupLog &startup_log, WindowOverlay &overlay, WindowReadback &readback)
        : gpu_(gpu), startup_log_(startup_log), overlay_(overlay), readback_(readback) {}

    // ----- What the game says about its window. A change is taken when the swapchain is made again, at the next frame.

    void set_window(const Window &window) { window_ = window; }
    const Window &window() const { return window_; }
    void set_present_mode(int present_mode);
    void resized(VkExtent2D size);
    // The read-back was switched: the swapchain's pictures have to be made for it, or without it.
    void make_again_at_the_next_frame();

    // ----- The start

    // The window's surface, once there is an instance.
    void make_surface();
    VkSurfaceKHR surface() const { return surface_; }       // VK_NULL_HANDLE: draws are offscreen
    // The swapchain, for the window's size now. 0, also when the window is minimized: there is none until it is back.
    // -1 when the window can't be used.
    int make();

    // ----- The end

    // The swapchain, with the device still there. (This waits until the GPU is idle.)
    void destroy();
    // The surface, with the instance still there.
    void destroy_surface();
    // The window can't be shown in: draws go on offscreen.
    void give_up_the_window();

    // ----- A frame

    bool is_showing() const { return swapchain_ != VK_NULL_HANDLE; }
    const WindowPictures &pictures() const { return pictures_; }
    // The picture this frame is shown in (the swapchain made again first when the window has changed). false: nothing
    // is shown this time (offscreen, minimized, or the window just changed).
    bool acquire(uint32_t *index);
    VkSemaphore picture_is_free() const { return free_; }       // the acquired one can be written
    VkSemaphore picture_is_drawn(uint32_t index) const { return drawn_[index]; }
    // Shows the picture as soon as picture_is_drawn(index) is signalled.
    void present(uint32_t index);

private:
    int choose_format(VkSurfaceFormatKHR *chosen) const;
    bool can_be_copied_into(VkFormat format) const;
    VkPresentModeKHR choose_present_mode() const;
    VkExtent2D choose_size(const VkSurfaceCapabilitiesKHR &can) const;
    VkImageUsageFlags choose_usage(const VkSurfaceCapabilitiesKHR &can);

    GpuDevice &gpu_;
    StartupLog &startup_log_;
    WindowOverlay &overlay_;            // both work on the pictures: they say what those have to be usable for, and
    WindowReadback &readback_;          // the overlay is told when they go
    Window window_;
    VkSurfaceKHR surface_ = VK_NULL_HANDLE;
    VkSwapchainKHR swapchain_ = VK_NULL_HANDLE;
    WindowPictures pictures_;
    VkSemaphore free_ = VK_NULL_HANDLE;
    VkSemaphore drawn_[WindowPictures::MOST] = {};
    bool stale_ = false;                // the window changed: the swapchain is made again at the next frame
};

}  // namespace
