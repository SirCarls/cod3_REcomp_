/* Part of ngl_vk.cpp (included there, in order; lines 2266-2544 of the one-file version): what a game says about its
 * window. The window itself is the class Swapchain (../window/swapchain.h) since step 6. */

void ngl_vk_set_window(const char *const *instance_extensions, uint32_t extension_count,
                       ngl_vk_surface_maker make_surface, void *user, uint32_t width, uint32_t height,
                       int present_mode)
{
    Swapchain::Window window;

    window.extensions = instance_extensions;
    window.extension_count = instance_extensions ? extension_count : 0;
    window.make_surface = make_surface;
    window.user = user;
    window.size = { width, height };
    window.present_mode = present_mode;
    renderer.swapchain.set_window(window);
}

void ngl_vk_set_present_mode(int present_mode) { renderer.swapchain.set_present_mode(present_mode); }
void ngl_vk_window_resized(uint32_t width, uint32_t height) { renderer.swapchain.resized({ width, height }); }
int ngl_vk_showing(void) { return renderer.swapchain.is_showing(); }
